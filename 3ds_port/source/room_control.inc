#include "room_native.h"
#include "old_feedback.h"
unsigned room_fog;
unsigned room_flags,old_room_feedback,room_depth=1;
static unsigned room_audio_choice=3;
// New: 0 reference, 1 exact block mixer, 2 adaptive reduced-rate.
// Old keeps its measured mixer and optional budgeted system-core helper.
static unsigned mix_profile;
static unsigned room_mixer(unsigned flags)
{
    if(game3ds_is_new && mix_profile!=2)return mix_profile?2:0;
    return (flags&4)?8+(room_audio_choice&1):2;
}
static unsigned room_benchmark,room_config=10,room_active,room_idle,room_done;
static unsigned room_default(void){return room_config>=8?7:room_config;}
static unsigned room_index_count;
extern void old_spu_mixer(unsigned mode);
static void room_configure(void)
{
    FILE *f=fopen("sdmc:/3ds/silenthill/room_bench.txt","r");
    if(f) {
        unsigned n;
        if(fscanf(f,"%u",&n)==1 && n<=10) {room_benchmark=1;room_config=n;room_depth=n!=9;}
        fclose(f);
    }
}
static void room_set(unsigned flags)
{
    unsigned changed=room_flags^flags;
    if(changed&2) {
        if(old_room_feedback)old_feedback_flush();
        old_room_feedback=(flags>>1)&1;
    }
    if(changed&4)old_spu_mixer(room_mixer(flags));
    room_flags=flags;
}
// A placement can remain visible on both sides of an exterior cell
// boundary. Only retire resident data when leaving the overlay, on IPD
// material writes or when an allocation actually needs the space.
static unsigned room_valid,room_map,room_number,room_inventory;
static unsigned room_scope_flags(void)
{
    // MoveImage and StoreImage validate the exact PSX flare rectangles.
    // The fallback drains retained pages on other reads or aliasing writes.
    return room_valid?room_default():0;
}
static void room_scope(unsigned map,unsigned number)
{
    unsigned next=game_state==11 && room_supported(map,number);
    // Keep the Old mixer and helper during inventory draws. No world
    // geometry or framebuffer feedback may survive the display change.
    unsigned inventory=!game3ds_is_new && game_state==14 && room_config==10;
    if(inventory==room_inventory && next==room_valid && (!next || (map==room_map && number==room_number)))return;
    if(room_valid && (!next || map!=room_map)) {
        game3ds_gpu_sync();
        if(old_room_feedback && next)old_feedback_flush();
        room_release();
    }
    room_inventory=inventory;
    room_valid=next;room_map=map;room_number=number;
    room_active=next && map==24 && number==4;room_idle=0;
    room_set(inventory?4:room_scope_flags());
    game_audio_share(!game3ds_is_new && (room_flags&4)?(room_audio_choice>>1):0);
}
// No state sorting across a non-native draw, clip change or mask change.
// For each uninterrupted run, link the faces of one material in OT order.
// The depth key is the ordinal BEFORE grouping. It is not view-space Z.
uint8_t room_skip[ROOM_FACES];
static uint16_t room_rank[ROOM_FACES];
static struct { uint16_t base,next; } room_list[DRAW_LIMIT];
static unsigned room_run;
static struct { unsigned run,draw; } room_slots[128];
void room_stage(unsigned base,unsigned page,unsigned clut)
{
    if(base+4>room_vbo_end || primitive_count>=DRAW_LIMIT || room_index_count>VERTEX_LIMIT-6)
        game3ds_halt(463,"room index budget",base);
    int clip[4];game3ds_gpu_clip(&clip[0],&clip[1],&clip[2],&clip[3]);
    unsigned blend=room_fog?1+((page>>5)&3):0;
    unsigned priority=room_skip[base/4]&ROOM_PRIORITY;
    if(priority)blend|=ROOM_OVERLAY;
    page&=0x19f;
    if((page>>7)==2)clut=0;
    unsigned mask=game3ds_gpu_mask_bits;
    struct GameDraw *prev=draw_count?draws+draw_count-1:NULL,*d=NULL;
    if(priority) {
        // The two SetPriority packets surrounding the G4 set 3 then 0.
        game3ds_gpu_mask_bits=0;
        game3ds_gpu_mask_updates+=2;
    }
    if(priority || !prev || (prev->blend&ROOM_OVERLAY) || prev->textured!=2 || prev->mask!=mask || memcmp(prev->clip,clip,sizeof(clip))) {
        if(++room_run==0){memset(room_slots,0,sizeof(room_slots));room_run=1;}
    } else if(prev->page==page && prev->clut==clut && prev->blend==blend)d=prev;
    if(!d && !priority && room_depth && !(mask&2)) {
        unsigned hash=(page*31+clut*13+(clut>>5))&127;
        for(unsigned n=0;n<128;n++,hash=(hash+1)&127) {
            if(room_slots[hash].run!=room_run) {
                room_slots[hash].run=room_run;room_slots[hash].draw=draw_count;
                break;
            }
            struct GameDraw *prior=draws+room_slots[hash].draw;
            if(prior->page==page && prior->clut==clut && prior->blend==blend){d=prior;break;}
        }
    }
    unsigned node=room_index_count/6;
    if(!d) {
        d=&draws[draw_count++];
        *d=(struct GameDraw){.page=page,.clut=clut,.textured=2,.blend=blend,.first=node,.mask=mask};
        memcpy(d->clip,clip,sizeof(clip));
    } else room_list[d->first_primitive].next=node;
    room_rank[base/4]=primitive_count+1;
    room_list[node].base=base;
    room_list[node].next=0;
    d->first_primitive=node; // tail until the list is flattened
    d->count+=6;d->primitives++;primitive_sizes[primitive_count++]=6;
    room_index_count+=6;
    room_stats.packets++;
}
#include "psx_batch.h"
// A fog pair is an opaque G4 followed by an identically covered GT4.
// Both layers get the same OT rank. The G4 supplies the background
// even where the texture has transparent texels.
static int room_pair(unsigned i)
{
    const struct GameDraw *top=draws+i,*base=top-1;
    if(base->textured || base->blend || top->textured!=1 ||
       top->primitives!=1 || base->primitives!=1 || base->count!=top->count)return 0;
    const Render3dsVertex *p=staging_vertices+base->first,*q=staging_vertices+top->first;
    for(unsigned k=0;k<top->count;k++)if(p[k].x!=q[k].x || p[k].y!=q[k].y)return 0;
    return top->count==3 || !psx_triangles_overlap(p,p+3);
}
// Opaque pixels keep the last covering OT rank. A later opaque
// fragment erases all earlier blends at that pixel, so replay the
// remaining blends in OT order against that rank. The admitted
// mask reader is the untextured fog overlay (native or screen). Replay it in OT order:
// earlier visible blends have already written their mask, and a later
// opaque pixel rejects the overlay by depth with KEEP on stencil fail.
// A matched opaque base + textured top is independent of that replay.
// Both halves use the base rank, including where the top has holes.
#define ROOM_REPLAY (~1u)
// Each native priority quad can occur twice, with the same indices and
// depth. Its texture writes STP. At a hole it writes nothing, leaving
// earlier visible blends to supply the stencil for the masked fog pass.
enum { ROOM_INDEX=0x3fff, ROOM_BASE_PASS=0x4000, ROOM_MASK_PASS=0x8000 };
_Static_assert(DRAW_LIMIT<=ROOM_INDEX+1,"room order index");
static uint16_t room_order[DRAW_LIMIT+ROOM_FACES];
static uint16_t room_next[DRAW_LIMIT];
static uint8_t room_pair_top[DRAW_LIMIT];
static unsigned room_partition(void)
{
    unsigned out=0;
    for(unsigned i=0;i<draw_count;) {
        const struct GameDraw *head=draws+i;
        unsigned stop=i,world=0,screen=0,pairs=0,polygons=0,replay=0;
        while(stop<draw_count) {
            struct GameDraw *d=draws+stop;
            unsigned overlay=!room_inventory && room_fog && !head->mask && d->mask==3 && !d->textured && d->blend;
            if((!overlay && ((d->mask&2) || d->mask!=head->mask)) ||
               memcmp(d->clip,head->clip,sizeof(d->clip)))break;
            if(d->textured==2) {
                if(d->blend&ROOM_OVERLAY) {
                    if(d->mask || d->count!=6)break;
                    replay=1;
                }
                world++;
            } else {
                // ABE has no effect on a page without STP texels.
                // This is the same proof used by render3ds_draw_triangles.
                if(d->blend && d->textured && !room_has_stp(d->texture))
                    d->blend=0;
                if(d->blend) {
                    room_pair_top[stop]=stop!=i && room_pair(stop);
                    if(room_pair_top[stop])pairs++;
                    // An unpaired blend or masked G4 must retain its OT
                    // position relative to all other such draws.
                    else replay=1;
                }
                screen++;polygons+=d->primitives;
            }
            stop++;
        }
        // Long actor-only spans also benefit from ranking. A single
        // draw can contain many overlapping mixed-STP polygons.
        if(!screen || (!pairs && world<3 && polygons<4)) {
            if(stop==i)stop++;
            while(i<stop)room_order[out++]=i++;
            continue;
        }
        unsigned tail=DRAW_LIMIT;
        for(unsigned pass=0;pass<2+(pairs!=0)+replay;pass++) {
            if(++room_run==0){memset(room_slots,0,sizeof(room_slots));room_run=1;}
            for(unsigned j=i;j<stop;j++) {
                struct GameDraw *d=draws+j;
                if(d->textured==2 && (d->blend&ROOM_OVERLAY)) {
                    if(pass==0)room_order[out++]=j|ROOM_BASE_PASS;
                    if(pass==2+(pairs!=0)) {
                        room_order[out++]=j|ROOM_MASK_PASS;
                        tail=DRAW_LIMIT; // never chain through a mask read
                    }
                    continue;
                }
                unsigned ordered=d->textured!=2 && d->blend && !room_pair_top[j];
                if(pass!=(d->textured==2?0u:!d->blend?1u:ordered?2u+(pairs!=0):2u))continue;
                if(pass) {
                    // Reuse the texture lookup slot only after pinning.
                    room_next[j]=DRAW_LIMIT;
                    d->texture_source=~0u;
                    unsigned v=d->first;
                    for(unsigned k=0;k<d->primitives;k++) {
                        unsigned p=d->first_primitive+k;
                        for(unsigned t=0;t<primitive_sizes[p];t+=3) {
                            float z=-(float)(2*(p-(pass==2 && !ordered))+2+(t!=0))*(1.f/8192);
                            staging_vertices[v].z=staging_vertices[v+1].z=staging_vertices[v+2].z=z;
                            v+=3;
                        }
                    }
                }
                if(ordered) {
                    // Preserve per-triangle split STP handling and
                    // primitive order even for self-overlapping quads.
                    d->texture_source=ROOM_REPLAY;
                    struct GameDraw *prev=tail==DRAW_LIMIT?NULL:draws+tail;
                    if(prev && prev->mask==d->mask && prev->textured==d->textured && prev->blend==d->blend &&
                       prev->texture==d->texture && prev->page==d->page && prev->clut==d->clut)
                        room_next[tail]=j;
                    else room_order[out++]=j;
                    tail=j;
                    continue;
                }
                unsigned h=(d->page*31+d->clut*13+(d->clut>>5))&127;
                for(unsigned n=0;n<128;n++,h=(h+1)&127) {
                    if(room_slots[h].run!=room_run) {
                        room_slots[h].run=room_run;room_slots[h].draw=j;
                        break;
                    }
                    unsigned prior=room_slots[h].draw;
                    struct GameDraw *p=draws+prior;
                    if(p->page==d->page && p->clut==d->clut && p->blend==d->blend &&
                       p->textured==d->textured && p->texture==d->texture) {
                        if(pass) {
                            room_next[j]=room_next[prior];
                            room_next[prior]=j;
                            d->texture_source=0;
                        } else {
                            room_list[p->first_primitive].next=d->first;
                            p->first_primitive=d->first_primitive;
                            p->count+=d->count;p->primitives+=d->primitives;
                            d->primitives=d->count=0;
                        }
                        break;
                    }
                }
                if(pass?d->texture_source==~0u:d->count!=0)room_order[out++]=j;
            }
        }
        i=stop;
    }
    return out;
}
static void room_flatten(void)
{
    // Geometry is immutable. Write only keys referenced in this submission,
    // keeping CPU copies of neither the full key stream nor the index stream.
    unsigned count=0,lo=ROOM_FACES*4,hi=0;
    for(unsigned i=0;i<draw_count;i++)if(draws[i].textured==2) {
        struct GameDraw *d=&draws[i];
        unsigned n=d->first;
        d->first=count;
        for(unsigned j=0;j<d->primitives;j++,count+=6) {
            unsigned base=room_list[n].base;
            uint16_t *idx=room_indices_gpu+count;
            if(base<lo)lo=base;
            if(base+4>hi)hi=base+4;
            int16_t rank=room_rank[base/4];
            for(unsigned k=base;k<base+4;k++)
                room_keys_gpu[k]=(RoomKey){rank,room_fog?room_ramp[k]:0};
            idx[0]=base;idx[1]=idx[3]=base+1;idx[2]=idx[5]=base+2;idx[4]=base+3;
            unsigned skip=room_skip[base/4];
            if(skip&1)idx[0]=idx[1];
            if(skip&2)idx[4]=idx[3];
            n=room_list[n].next;
        }
    }
    if(count!=room_index_count)game3ds_halt(465,"room references",count);
    if(count)room_render_begin(count,lo,hi);
}
