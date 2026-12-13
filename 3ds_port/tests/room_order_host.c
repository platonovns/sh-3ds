/* CPU oracle for the production room_stage/room_flatten code. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>
#include "game_render_budget.h"
#include "room_native.h"
#define DRAW_LIMIT GAME_DRAW_LIMIT
#define VERTEX_LIMIT GAME_VERTEX_LIMIT
static struct GameDraw {
    uint32_t page,clut,textured,blend,count,first,mask;
    Render3dsTexture *texture;
    uint32_t first_primitive,primitives,texture_source;
    int clip[4];
} draws[DRAW_LIMIT];
static unsigned draw_count,primitive_count,game3ds_gpu_mask_bits,game3ds_gpu_mask_updates;
static Render3dsVertex staging_vertices[VERTEX_LIMIT];
static uint16_t primitive_sizes[DRAW_LIMIT];
static unsigned game_state=11,game3ds_is_new,mixer,flushed,freed;
static int left;
unsigned room_vbo_end=4*ROOM_FACES;
RoomStats room_stats;
void game3ds_gpu_clip(int *l,int *t,int *r,int *b){*l=left;*r=400;*t=0;*b=240;}
void game3ds_gpu_sync(void){}
void old_spu_mixer(unsigned mode){mixer=mode;}
void old_feedback_flush(void){flushed++;}
void room_release(void){freed++;}
void game3ds_halt(int c,const char *op,unsigned d){fprintf(stderr,"%d %s %u\n",c,op,d);abort();}
unsigned room_has_stp(const Render3dsTexture *t){return (uintptr_t)t!=4;}
void game_audio_share(unsigned on){(void)on;}
#include "../source/room_control.inc"

typedef struct { int id; } s_ModelHeader,s_IpdModelInstance,MATRIX;
#define ROOM_CACHE_HOST
static Render3dsVertex verts[ROOM_FACES*4];
Render3dsVertex *room_vbo=verts;
unsigned room_vbo_clean;
static unsigned waits;
void render3ds_wait_idle(void){waits++;}
#include "../include/room_ipd.inc"
static void cache_test(void)
{
    s_IpdModelInstance instances[ROOM_MODELS];
    for(unsigned seed=0;seed<100;seed++) {
        room_cache_reset();room_stats=(RoomStats){0};
        unsigned expected=0,live=0;
        room_frame=10;
        for(unsigned i=0;i<ROOM_MODELS;i++) {
            RoomEntry *e=room_models+i;
            e->first=room_vbo_end/4;e->count=1+(i+seed)%18;e->instance=instances+i;
            e->seen=seed==0 || (seed>1 && rand()%4)?9:7;
            for(unsigned k=0;k<e->count;k++){
                room_faces[e->first+k].page=i;
                for(int v=0;v<4;v++)verts[(e->first+k)*4+v].x=i;
            }
            unsigned slot=room_slot(e->instance);
            while(room_keys[slot])slot=(slot+1)&511;
            room_keys[slot]=++room_count;
            room_vbo_end+=e->count*4;
            if(e->seen==9){live++;expected+=e->count;}
        }
        unsigned previous=room_vbo_end/4,before=waits;
        assert(!room_has_space(2) && room_pressure && room_stats.cap_models==1);
        room_repeat=1;
        room_trim();
        assert(room_repeat==(live==ROOM_MODELS));
        assert(!room_pressure && waits==before+(live!=ROOM_MODELS));
        assert(room_count==live && room_vbo_end==expected*4);
        assert(room_stats.evicted==ROOM_MODELS-live && room_stats.recycled==previous-expected);
        unsigned cursor=0;
        for(unsigned i=0;i<live;i++) {
            RoomEntry *e=room_models+i;
            unsigned id=e->instance-instances;
            assert(e->first==cursor && e->seen==9);
            unsigned slot=room_slot(e->instance);
            while(room_keys[slot] && room_keys[slot]!=i+1)slot=(slot+1)&511;
            assert(room_keys[slot]==i+1);
            for(unsigned k=0;k<e->count;k++,cursor++){
                assert(room_faces[cursor].page==id);
                for(int v=0;v<4;v++)assert(verts[cursor*4+v].x==id);
            }
        }
        assert(cursor==expected);
    }
    room_cache_reset();room_stats=(RoomStats){0};
    room_vbo_end=4*ROOM_FACES;
    assert(!room_has_space(1) && room_stats.cap_faces==1);
    assert(!room_has_space(0) && room_stats.cap_empty==1);
    assert(!room_has_space(ROOM_FACES+1) && room_stats.cap_frame==1);
    assert(room_stats.capacity==3);
}

enum { PIXELS=43 };
typedef struct { unsigned color,mask,key; } Pixel;
static Pixel control[PIXELS],actual[PIXELS];
static unsigned issued[ROOM_FACES],seen[ROOM_FACES];
static unsigned material[ROOM_FACES],palette[ROOM_FACES],masks[ROOM_FACES],clips[ROOM_FACES];
static void paint(Pixel *p,unsigned id,unsigned rank,unsigned test)
{
    for(unsigned i=clips[id];i<PIXELS;i++) {
        unsigned sample=((id*17+13*i)^(id>>3))%5;
        if(!sample || (test && rank<p[i].key) || (p[i].mask && (masks[id]&2)))continue;
        p[i]=(Pixel){id+1,(masks[id]&1) || sample==1,rank};
    }
}
static unsigned testing_mix;
static uint16_t host_indices[VERTEX_LIMIT];
uint16_t *room_indices_gpu=host_indices;
static RoomKey host_keys[ROOM_FACES*4];
RoomKey *room_keys_gpu=host_keys;
int16_t room_ramp[ROOM_FACES*4];
void room_render_begin(unsigned count,unsigned lo,unsigned hi)
{
    const uint16_t *idx=room_indices_gpu,*rank=room_rank;
    unsigned first=ROOM_FACES*4,last=0;
    assert(count && count==room_index_count);
    for(unsigned j=0;j<count;j+=6) {
        unsigned base=(idx[j+1]/4)*4;
        if(base<first)first=base;
        if(base+4>last)last=base+4;
        for(unsigned v=base;v<base+4;v++) {
            assert(room_keys_gpu[v].rank==rank[base/4]);
            assert(room_keys_gpu[v].fog==(room_fog?room_ramp[v]:0));
        }
    }
    assert(first==lo && last==hi);
    if(testing_mix)return;
    for(unsigned i=0;i<draw_count;i++) {
        struct GameDraw *d=&draws[i];
        if(d->textured!=2) {
            for(unsigned x=0;x<PIXELS;x+=3)actual[x]=(Pixel){~0u,0,0};
            continue;
        }
        for(unsigned j=d->first;j<d->first+d->count;j+=6) {
            unsigned id=idx[j+1]/4,base=id*4;
            assert(id<ROOM_FACES);
            assert(idx[j]==base+(room_skip[id]&1));
            unsigned priority=room_skip[id]&ROOM_PRIORITY;
            assert(d->blend==((room_fog?1+(id%4):0)|(priority?ROOM_OVERLAY:0)));
            if(priority)assert(d->count==6);
            assert(!(base%4) && id<ROOM_FACES && !seen[id]++);
            assert(idx[j+1]==base+1 && idx[j+2]==base+2 && idx[j+3]==base+1 &&
                   idx[j+4]==base+((room_skip[id]&2)?1:3) && idx[j+5]==base+2);
            assert(rank[id]==issued[id] && material[id]==d->page && palette[id]==d->clut);
            assert(d->mask==masks[id] && (unsigned)d->clip[0]==clips[id]);
            paint(actual,id,rank[id],room_depth);
        }
    }
}
// Screen triangles may cross each other and the native meshes. A
// rejected depth test must leave both the old mask and color alone.
static void sample(Pixel *p,unsigned k,unsigned z,unsigned mask,unsigned blend,unsigned pass)
{
    for(unsigned x=0;x<PIXELS;x++) {
        unsigned texel=(k*29+x*17+(k^x))%7;
        if(!texel || ((mask&2) && p[x].mask) || (z && z<p[x].key))continue;
        if(pass<2 && pass!=(texel<=2))continue;
        p[x].color=blend?p[x].color*3+k:k;
        p[x].mask=(mask&1) || texel<=2;
        if(z)p[x].key=z;
    }
}
static void mixed_test(void)
{
    testing_mix=1;room_depth=1;room_fog=0;
    for(unsigned seed=0;seed<64;seed++) {
        srand(100+seed);room_index_count=draw_count=primitive_count=0;
        game3ds_gpu_mask_bits=0;left=0;
        memset(control,0,sizeof(control));memset(actual,0,sizeof(actual));
        unsigned v=0,id=0;
        for(unsigned n=0;n<DRAW_LIMIT;n++) {
            if(n%97==0)game3ds_gpu_mask_bits=rand()%4;
            if(n%113==0)left=rand()%4;
            unsigned key=2*n+2;
            if(rand()%2 && id<ROOM_FACES) {
                room_skip[id]=0;
                room_stage(4*id++,rand()%8,rand()%3);
                sample(control,key,0,game3ds_gpu_mask_bits,0,2);
            } else {
                unsigned size=(1+rand()%2)*3,blend=rand()%11==0;
                struct GameDraw *d=&draws[draw_count++];
                *d=(struct GameDraw){.page=1,.textured=1,.first=v,.count=size,
                    .mask=game3ds_gpu_mask_bits,.primitives=1,.first_primitive=primitive_count,
                    .blend=blend,.texture=(Render3dsTexture*)(uintptr_t)(1+rand()%3)};
                game3ds_gpu_clip(&d->clip[0],&d->clip[1],&d->clip[2],&d->clip[3]);
                primitive_sizes[primitive_count++]=size;
                for(unsigned t=0;t<size;t+=3) {
                    sample(control,key+t/3,0,d->mask,blend,2);
                    for(unsigned j=0;j<3;j++)staging_vertices[v++]=(Render3dsVertex){.x=key+t/3};
                }
            }
        }
        unsigned total=room_partition();
        room_flatten();
        for(unsigned n=0;n<total;n++) {
            struct GameDraw *d=draws+room_order[n];
            if(d->textured==2) {
                for(unsigned j=0;j<d->count;j+=6) {
                    unsigned key=2*room_rank[room_indices_gpu[d->first+j]/4];
                    sample(actual,key,key,d->mask,0,2);
                }
            } else for(unsigned q=room_order[n];q<DRAW_LIMIT;) {
                d=draws+q;
                unsigned ranked=draws[room_order[n]].texture_source==~0u;
                unsigned replay=d->texture_source==ROOM_REPLAY;
                q=(ranked || replay)?room_next[q]:DRAW_LIMIT;
                assert(!replay || (d->blend && !(d->mask&2)));
                assert(!ranked || (!d->blend && !(d->mask&2)));
                for(unsigned pass=ranked?0:2;pass<(ranked?2:3);pass++)
                    for(unsigned j=0;j<d->count;j+=3) {
                        Render3dsVertex *p=staging_vertices+d->first+j;
                        unsigned z=(unsigned)(-8192*p->z);
                        assert(p->z==p[1].z && p->z==p[2].z);
                        assert(z==((ranked || replay)?(unsigned)p->x:0));
                        sample(actual,p->x,z,d->mask,d->blend,pass);
                    }
            }
        }
        for(unsigned x=0;x<PIXELS;x++) {
            assert(actual[x].color==control[x].color);
            assert(actual[x].mask==control[x].mask);
        }
    }
    puts("PASS 196608 mixed primitives, rank, split STP, masks and blend fences");
}
static void replay_test(unsigned fog)
{
    // One long ABR run interleaved with later occluders, an opaque
    // ABE texture and a final read-mask barrier. Alternate triangle
    // and quad widths, including multiple primitives in a single draw.
    draw_count=primitive_count=room_index_count=0;
    game3ds_gpu_mask_bits=0;
    room_depth=1;
    room_fog=fog;
    left=0;
    unsigned cursor=0;
    for(unsigned i=0;i<512;i++) {
        unsigned n=1+i%3;
        struct GameDraw *d=&draws[draw_count++];
        *d=(struct GameDraw){.page=1,.textured=1,.first=cursor,.blend=2,
             .primitives=n,.first_primitive=primitive_count,
             .texture=(Render3dsTexture*)(uintptr_t)(i==123?4:1),
             .mask=(i==511?2:0)};
        game3ds_gpu_clip(&d->clip[0],&d->clip[1],&d->clip[2],&d->clip[3]);
        for(unsigned j=0;j<n;j++) {
            unsigned size=((i+j)&1)?3:6;
            primitive_sizes[primitive_count++]=size;
            for(unsigned k=0;k<size;k++)staging_vertices[cursor++]=(Render3dsVertex){.x=i};
            d->count+=size;
        }
        if(i<511) {
            room_skip[i]=0;
            room_stage(i*4,2,3);
        }
    }
    unsigned total=room_partition();
    assert(total==4);
    assert(draws[room_order[0]].textured==2 && draws[room_order[0]].primitives==511);
    assert(room_order[1]==246 && !draws[246].blend);
    assert(room_order[3]==1022 && draws[1022].mask==2 && draws[1022].texture_source!=ROOM_REPLAY);
    unsigned expected=0;
    for(unsigned j=room_order[2];j<DRAW_LIMIT;j=room_next[j]) {
        if(expected==123)++expected;
        assert(j==2*expected && expected<511);
        const struct GameDraw *d=draws+j;
        assert(d->texture_source==ROOM_REPLAY);
        unsigned v=d->first;
        for(unsigned k=0;k<d->primitives;k++) {
            unsigned p=d->first_primitive+k;
            for(unsigned t=0;t<primitive_sizes[p];t++) {
                const Render3dsVertex *q=staging_vertices+v++;
                assert(q->x==expected && -8192*q->z==2*p+2+(t>=3));
            }
        }
        assert(v==d->first+d->count);
        ++expected;
    }
    assert(expected==511);
    assert(draws[room_order[0]].blend==(fog?1:0));
    if(fog) {
        // Opaque draws may cross the priority quad. The two replay
        // chains must stay on opposite sides of its masked fog layer.
        draw_count=primitive_count=room_index_count=0;
        game3ds_gpu_mask_bits=0;
        for(unsigned i=0;i<11;i++) {
            struct GameDraw *d=&draws[draw_count++];
            *d=(struct GameDraw){.page=1,.textured=1,.first=i*3,.count=3,
                .blend=1,.texture=(Render3dsTexture*)(uintptr_t)1,
                .primitives=1,.first_primitive=primitive_count};
            game3ds_gpu_clip(&d->clip[0],&d->clip[1],&d->clip[2],&d->clip[3]);
            primitive_sizes[primitive_count++]=3;
            room_skip[i]=i==5?ROOM_PRIORITY:0;
            room_stage(i*4,2,3);
        }
        assert(room_partition()==5);
        assert(room_order[1]==(11|ROOM_BASE_PASS) && room_order[3]==(11|ROOM_MASK_PASS));
        assert(draws[room_order[0]].primitives==10);
        assert(room_order[2]==0 && room_order[4]==12);
        assert(room_next[10]==DRAW_LIMIT && room_next[20]==DRAW_LIMIT);
        room_skip[5]=0;
        room_fog=0;
        puts("PASS ordered ABR through fog with priority underlay fence");
    }
    puts("PASS ordered ABR chain, multi-primitive runs, opaque ABE and mask barrier");
}
// Model the two layers of the PS1 fog pair with holes in the top
// texture. Underlay coverage must match both halves of the GT4 exactly.
static void fog_paint(Pixel *dst,unsigned id,unsigned top,unsigned key)
{
    for(unsigned x=0;x<PIXELS;x++) {
        unsigned texel=(13*id+x*7)%11;
        if((x+id)%4==0 || (top && texel<3) || key<dst[x].key)continue;
        dst[x]=(Pixel){top?dst[x].color*5+1:id+1,top && texel>7,key};
    }
}
static void fog_pairs(void)
{
    draw_count=primitive_count=room_index_count=0;
    memset(actual,0,sizeof(actual));memset(control,0,sizeof(control));
    static const int xy[6][2]={{0,0},{1,0},{0,1},{1,0},{1,1},{0,1}};
    for(unsigned i=0;i<DRAW_LIMIT;i++) {
        unsigned top=i&1,id=i/2;
        struct GameDraw *d=&draws[draw_count++];
        *d=(struct GameDraw){.page=top*(id%7),.textured=top,.first=i*6,.count=6,
            .primitives=1,.first_primitive=i,.blend=top*(1+id%4),
            .texture=(Render3dsTexture*)(uintptr_t)top};
        primitive_sizes[primitive_count++]=6;
        for(unsigned j=0;j<6;j++)
            staging_vertices[i*6+j]=(Render3dsVertex){.x=xy[j][0],.y=xy[j][1]};
        fog_paint(control,id,top,0);
    }
    assert(room_pair(1));
    staging_vertices[6].x=0.5f;assert(!room_pair(1));staging_vertices[6].x=0;
    staging_vertices[4].x=staging_vertices[10].x=-1;assert(!room_pair(1));
    staging_vertices[4].x=staging_vertices[10].x=1;
    unsigned total=room_partition(),visited=0;
    assert(total==29);
    for(unsigned n=0;n<total;n++) {
        const struct GameDraw *head=draws+room_order[n];
        for(unsigned j=room_order[n];j<DRAW_LIMIT;j=room_next[j]) {
            assert(++visited<=DRAW_LIMIT);
            const struct GameDraw *d=draws+j;
            assert(head->blend==d->blend && head->page==d->page);
            Render3dsVertex *p=staging_vertices+d->first;
            unsigned key=(unsigned)(-8192*p->z);
            assert(key==4*(j/2)+2);
            for(unsigned k=0;k<6;k++)assert(-8192*p[k].z==key+(k>=3));
            fog_paint(actual,j/2,j&1,key);
        }
    }
    assert(visited==DRAW_LIMIT);
    for(unsigned x=0;x<PIXELS;x++) {
        assert(actual[x].color==control[x].color);
        assert(actual[x].mask==control[x].mask);
    }
    puts("PASS 1536 fog pairs, holes, folded quads, matching ranks, 29 batches");
}
// Compare PS1 painter order with the actual rank/chain/index streams.
// Test a layer at many pixels with and without STP, coverage and holes.
enum { MAT_BOTTOM, MAT_TEXTURE, MAT_FOG, MAT_GLASS };
static void layer(Pixel *p,unsigned id,unsigned kind,unsigned rank)
{
    for(unsigned x=0;x<PIXELS;x++) {
        unsigned sample=((x+17)*(id+3)^(x*37+id*131))%11;
        Pixel *v=p+x;
        if(sample<3 || (kind==MAT_TEXTURE && sample<6) ||
           (rank && rank<v->key) || (kind==MAT_FOG && v->mask))continue;
        v->color=kind==MAT_TEXTURE?id+1000:kind==MAT_BOTTOM?id:
                 v->color*7+id+(kind==MAT_GLASS?1:2);
        v->mask=kind==MAT_FOG || (kind==MAT_TEXTURE && sample>=9);
        if(rank)v->key=rank;
    }
}
static void screen_layer(unsigned id,unsigned kind,unsigned *cursor)
{
    struct GameDraw *d=&draws[draw_count++];
    unsigned tex=kind==MAT_TEXTURE;
    *d=(struct GameDraw){.page=tex,.textured=tex,.first=*cursor,.count=3,
         .mask=kind==MAT_FOG?3:0,.blend=kind!=MAT_BOTTOM?2:0,
         .texture=(Render3dsTexture*)(uintptr_t)tex,.primitives=1,.first_primitive=primitive_count};
    game3ds_gpu_clip(&d->clip[0],&d->clip[1],&d->clip[2],&d->clip[3]);
    primitive_sizes[primitive_count++]=3;
    for(unsigned j=0;j<3;j++)
        staging_vertices[(*cursor)++]=(Render3dsVertex){.x=id,.y=j};
    layer(control,id,kind,0);
}
static void priority_test(void)
{
    unsigned split=0,masked=0;
    testing_mix=1;left=game3ds_gpu_mask_bits=0;room_fog=room_depth=1;
    for(unsigned iter=0;iter<128;iter++) {
        unsigned v=0;
        srand(23+iter);
        draw_count=primitive_count=room_index_count=0;
        memset(control,0,sizeof(control));memset(actual,0,sizeof(actual));
        for(unsigned id=0;id<1100;id++) {
            unsigned type=id?rand()%6:0;
            if(type<2) {
                room_skip[id]=type?ROOM_PRIORITY:0;
                room_stage(4*id,2,7);
                if(!type)layer(control,id,MAT_BOTTOM,0);
                layer(control,id,MAT_TEXTURE,0);
                if(type)layer(control,id,MAT_FOG,0);
            } else if(type==2) {
                screen_layer(id,MAT_BOTTOM,&v);
                screen_layer(id,MAT_TEXTURE,&v);
            } else screen_layer(id,type==3?MAT_FOG:type==4?MAT_GLASS:MAT_BOTTOM,&v);
        }
        unsigned total=room_partition();
        room_flatten();
        for(unsigned i=0;i<total;i++) {
            unsigned item=room_order[i],j=item&ROOM_INDEX;
            const struct GameDraw *d=draws+j;
            if(d->textured==2) {
                for(unsigned pos=d->first;pos<d->first+d->count;pos+=6) {
                    unsigned id=room_indices_gpu[pos+1]/4,rank=2*room_rank[id];
                    if(item&ROOM_BASE_PASS) {
                        split++;layer(actual,id,MAT_TEXTURE,rank);
                    } else if(item&ROOM_MASK_PASS)layer(actual,id,MAT_FOG,rank);
                    else {
                        assert(!(d->blend&ROOM_OVERLAY));
                        layer(actual,id,MAT_BOTTOM,rank);
                        layer(actual,id,MAT_TEXTURE,rank);
                    }
                }
            } else {
                const unsigned mask=d->mask;
                for(;j<DRAW_LIMIT;j=room_next[j]) {
                    d=draws+j;
                    assert(mask==d->mask);
                    const Render3dsVertex *p=staging_vertices+d->first;
                    if(mask==3) {
                        assert(d->texture_source==ROOM_REPLAY);masked++;
                    }
                    unsigned kind=mask?MAT_FOG:d->textured?MAT_TEXTURE:d->blend?MAT_GLASS:MAT_BOTTOM;
                    layer(actual,p->x,kind,(unsigned)(-8192*p->z));
                }
            }
        }
        for(unsigned x=0;x<PIXELS;x++) {
            assert(actual[x].color==control[x].color);
            assert(actual[x].mask==control[x].mask);
        }
    }
    assert(split>20000 && masked>20000);
    printf("PASS %u priority quads and %u masked screen layers with fog, STP and holes\n",split,masked);
}
static void view_test(void)
{
    RoomView v={.classic=1,.far_z=100};
    assert(!room_same_view(&v) && room_same_view(&v));
    for(unsigned k=0;k<sizeof(v);k++) {
        ((unsigned char*)&v)[k]^=1;
        assert(!room_same_view(&v) && room_same_view(&v));
    }
    assert(sizeof(room_visible)/sizeof(room_visible[0])==ROOM_FACES);
    puts("PASS view invalidation for camera, projection, width, distance and fog ramp");
}
int main(void)
{
    // A coarse rejection may never discard a quad admitted by the old loop.
    unsigned rejects=0;
    srand(31415);
    for(int n=0;n<20000;n++) {
        RoomBounds box={{32767,32767,32767},{-32768,-32768,-32768}};
        short m[3][3];int t[3],v[4][3];
        int screen=100+rand()%300,half=(n&1)?166:206;
        for(int i=0;i<3;i++) {
            for(int j=0;j<3;j++)m[i][j]=rand()%8193-4096;
            t[i]=rand()%8000-4000;
        }
        for(int j=0;j<4;j++) {
            for(int k=0;k<3;k++)v[j][k]=rand()%1800-900;
            room_extend(&box,v[j][0],v[j][1],v[j][2]);
        }
        if(!room_bounds_outside(&box,m,t[0],t[1],t[2],screen,half,3000))continue;
        rejects++;
        int outside=15,maxz=-99999;
        for(int j=0;j<4;j++) {
            int p[3];
            for(int k=0;k<3;k++)p[k]=t[k]+((m[k][0]*v[j][0]+m[k][1]*v[j][1]+m[k][2]*v[j][2])>>12);
            if(p[2]>maxz)maxz=p[2];
            int z=p[2]>screen/2?p[2]:screen/2,side=half*z+screen*3,top=124*z+screen*3;
            outside&=(p[0]*screen>side?1:p[0]*screen<-side?2:0)|
                     (p[1]*screen>top?4:p[1]*screen<-top?8:0);
        }
        assert(outside || maxz<=0 || maxz>3000);
    }
    assert(rejects>5000);
    for(unsigned i=0;i<ROOM_FACES*4;i++)room_ramp[i]=(i*17)%4097;
    cache_test();
    room_configure();assert(!room_done && room_config==10 && room_audio_choice==3);
    room_audio_choice=2;
    game3ds_is_new=1;room_scope(24,4);assert(room_flags==7 && mixer==0);
    room_scope(24,6);room_scope(24,15);assert(room_flags==7 && old_room_feedback);
    mix_profile=1;assert(room_mixer(7)==2 && room_mixer(0)==2);
    mix_profile=2;assert(room_mixer(7)==8 && room_mixer(0)==2);
    mix_profile=0;room_scope(43,0);assert(!room_flags && mixer==0);
    freed=flushed=0;
    game3ds_is_new=0;room_scope(0,0);
    assert(room_flags==7 && mixer==8 && !room_active && old_room_feedback);
    room_scope(0,1);assert(!freed && !flushed);
    room_scope(23,4);assert(room_flags==7 && old_room_feedback && !room_active && freed==1 && flushed==1);
    room_scope(24,4);assert(room_active && room_flags==7 && mixer==8 && old_room_feedback && freed==2 && flushed==2);
    room_audio_choice=3;
    room_set(0);room_scope(24,4);assert(!room_flags);
    room_scope(24,6);assert(!room_active && room_flags==7 && freed==2);
    room_scope(24,6);assert(room_flags==7 && freed==2);
    room_scope(24,4);assert(room_active && room_flags==7 && freed==2 && flushed==3);
    room_scope(24,15);assert(!room_active && room_flags==7 && mixer==9 && freed==2);
    game_state=14;room_scope(24,15);
    assert(room_flags==4 && mixer==9 && !old_room_feedback && flushed==4 && freed==3);
    game_state=19;room_scope(24,15);
    assert(!room_flags && mixer==2 && flushed==4 && freed==3);
    game_state=11;room_config=0;room_scope(24,6);assert(!room_flags);
    room_config=7;room_scope(24,15);room_scope(24,5);
    assert(room_flags==7 && !room_active);
    unsigned nf=flushed;
    room_scope(29,4);assert(room_flags==7 && old_room_feedback && flushed==nf+1);
    room_scope(29,5);assert(flushed==nf+1);
    room_scope(24,1);assert(flushed==nf+2);
    room_scope(42,0);assert(room_flags==7 && !room_active && flushed==nf+3);
    room_scope(43,0);assert(!room_flags && flushed==nf+4);
    // The full-map experiment must respect manual feature masks.
    for(unsigned flags=0;flags<=7;flags++){
        room_config=flags;
        nf=flushed;
        for(unsigned map=0;map<=42;map++){
            room_scope(map,3);
            assert(room_flags==flags && old_room_feedback==((flags>>1)&1));
            assert(flushed==nf+((flags&2)?map:0));
        }
        room_scope(43,0);
        assert(!room_flags && !old_room_feedback && flushed==nf+((flags&2)?43:0));
    }
    room_scope(0,~0u);assert(!room_flags);
    room_scope(~0u,0);assert(!room_flags);
    puts("PASS 100 cache compactions, capacity counters, map/room transitions");
    for(unsigned depth=0;depth<2;depth++)for(unsigned seed=0;seed<32;seed++) {
        srand(41+seed);
        room_fog=depth && (seed&2);room_depth=depth;room_index_count=draw_count=primitive_count=0;
        memset(control,0,sizeof(control));memset(actual,0,sizeof(actual));
        memset(seen,0,sizeof(seen));
        game3ds_gpu_mask_bits=0;left=0;
        for(unsigned n=0;n<ROOM_FACES;n++) {
            if(n && n%193==0) {
                draws[draw_count++]=(struct GameDraw){0};
                for(unsigned x=0;x<PIXELS;x+=3)control[x]=(Pixel){~0u,0,0};
            }
            if(n%317==0)game3ds_gpu_mask_bits=rand()%4;
            if(n%239==0)left=rand()%16;
            unsigned id=(n*31+seed)%ROOM_FACES;
            issued[id]=n+1;material[id]=5+rand()%5;palette[id]=rand()%(seed%2?7:127);
            masks[id]=game3ds_gpu_mask_bits;clips[id]=left;
            paint(control,id,n+1,0);
            unsigned priority=room_fog && n%37==17;
            room_skip[id]=id%3|(priority?ROOM_PRIORITY:0);
            unsigned updates=game3ds_gpu_mask_updates;
            room_stage(id*4,material[id]|((id%4)<<5),palette[id]);
            assert(game3ds_gpu_mask_updates==updates+priority*2);
            if(priority)assert(!game3ds_gpu_mask_bits);
        }
        room_flatten();
        for(unsigned i=0;i<ROOM_FACES;i++)assert(seen[i]==1);
        assert(!memcmp(control,actual,sizeof(control)));
    }
    mixed_test();replay_test(0);replay_test(1);fog_pairs();priority_test();view_test();
    puts("PASS 147456 quads incl. half skips, fog blend keys, mask, alpha holes, actor barriers, scissor and full hash tables");
    return 0;
}
