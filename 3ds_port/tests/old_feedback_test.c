/* Host-only test. The Python launcher extracts real StoreImage/ClearImage/
 * MoveImage bodies verbatim. Mock GX copies preserve Morton order, the
 * reference always decodes the complete display before a flare operation. */
#include <assert.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "psx_vram.h"
#include "texture_layout.h"
#include "psx_readback_region.h"
#include "old_feedback.h"
/* Independent clock costs for wait, color, mask, cache and reference. */
static uint64_t clock_ticks;
#ifdef TEST_OLD_TIMERS
#define SH_PLAYTEST 1
#define SH_3DS_GAME 1
static int game_prof_enabled=1;
static unsigned resolve_ticks;
enum {AB_FEEDBACK=3};
static uint64_t game_prof_clock(void) {return ++clock_ticks;}
static uint64_t game_prof_begin(void) {return game_prof_enabled?game_prof_clock():0;}
static void ab_add(unsigned id,uint64_t start)
{
    assert(id==AB_FEEDBACK);
    if(start)resolve_ticks+=game_prof_clock()-start;
}
#endif
typedef struct {short x,y,w,h;} RECT16;
typedef unsigned char u_char;
typedef struct { struct {void *depthBuf;} frameBuf; } MockTarget;
static uint32_t src[512*512],stencil[512*512],linear[512*512],copy[512*512],mask[512*512];
static MockTarget target={{stencil}};
static struct {
    struct {void *data;unsigned size,width;} native_color;
    MockTarget *native_target;
    struct {unsigned readback_bytes,readback_copies;uint64_t idle_ticks;} stats;
    bool in_frame,readback_valid;
    unsigned native_width,native_height;
    uint32_t *readback_color,*readback_mask;
} renderer={{src,sizeof(src),512},&target,{2*sizeof(src),0,0},0,0,400,240,copy,mask};
static unsigned vram_selected,corrupt,fail;
static int mock_cache(unsigned *a,unsigned b)
{
    clock_ticks+=3;
    assert(a && b==512*240*4);
    return fail && !--fail?-1:0;
}
#define GSPGPU_FlushDataCache mock_cache
#define GSPGPU_InvalidateDataCache mock_cache
#define R_FAILED(x) ((x)<0)
#define GX_BUFFER_DIM(w,h) (((h)<<16)|(w))
#define GX_TRANSFER_FLIP_VERT(x) (x)
#define GX_TRANSFER_OUT_TILED(x) (x)
#define GX_TRANSFER_RAW_COPY(x) (x)
#define GX_TRANSFER_IN_FORMAT(x) (x)
#define GX_TRANSFER_OUT_FORMAT(x) (x)
#define GX_TRANSFER_SCALING(x) (x)
#define GX_TRANSFER_FMT_RGBA8 0
#define GX_TRANSFER_SCALE_NO 0
static void C3D_SyncDisplayTransfer(uint32_t *s,unsigned dim,uint32_t *d,unsigned dim2,unsigned flags)
{
    clock_ticks+=11;
    assert(!flags && dim==GX_BUFFER_DIM(512,240) && dim2==dim);
    for(unsigned y=0;y<240;y++)for(unsigned x=0;x<512;x++)
        d[y*512+x]=s[texture3ds_offset(512,240,x,y)/4];
    if(corrupt==1)d[13]^=0x80000000;
}
static void C3D_SyncTextureCopy(uint32_t *s,unsigned a,uint32_t *d,unsigned b,unsigned n,unsigned flags)
{
    clock_ticks+=13;
    assert(!a && !b && n==512*240*4 && flags==8);
    memcpy(d,s,n);
    if(corrupt==2)d[3]^=0x80000000;
}
static void wait_idle(void) {renderer.stats.idle_ticks+=17;clock_ticks+=17;}
static bool readback_surface(void)
{
    old_feedback_flush();
    clock_ticks+=23;
    memcpy(copy,linear,sizeof(linear));memcpy(mask,stencil,sizeof(stencil));
    renderer.readback_valid=true;
    return true;
}
#include "old_feedback_pages.inc"

static PsxVram actual,ref;
static PsxVram *game3ds_canonical=&actual;
static unsigned frame_valid=1,frame_captured,old_page_publish;
static struct {unsigned display,width,height;} last_plan={0,400,240};
static RECT16 last_frame={0,32,320,224};
unsigned old_room_feedback=1;
static unsigned offscreen_active;
int game3ds_flare_write(unsigned x){(void)x;return 0;}
static void game3ds_gpu_sync(void) {}
static void game3ds_halt(int why,const char *op,unsigned code)
{ fprintf(stderr,"unexpected halt %d %s %u\n",why,op,code);abort(); }
static void game3ds_gpu_dirty_rect(unsigned x,unsigned y,unsigned w,unsigned h)
{
    if(!old_page_publish)old_feedback_touch(x,y,w,h);
}
static void resolve(PsxVram *v)
{
    PsxResolveRegion r={0,0,400,240,320,224,0,0,320,224};
    psx_resolve_region(linear,stencil,512,&r,v->words+1024*last_frame.y,1024);
    ++v->generation;
}
static void capture_frame(void)
{
    if(frame_captured)return;
    readback_surface();resolve(&actual);frame_captured=1;
    old_full_count++;
}
#include "old_feedback_ops.inc"
#include "old_gpu_bodies.inc"

static unsigned rng=123;
static unsigned next(void) {return rng=rng*1664525u+1013904223u;}
static void prepare(unsigned y0)
{
    for(unsigned y=272;y<512;y++)for(unsigned x=0;x<512;x++) {
        unsigned i=texture3ds_offset(512,512,x,y)/4;
        src[i]=linear[y*512+x]=(x%29)?next():0;
        stencil[i]=(x%5)?0:1u<<(next()%32);
    }
    last_frame.y=y0;frame_captured=0;resolve(&ref);
}
static void identical(void)
{
    old_feedback_flush();
    assert(!memcmp(&actual,&ref,sizeof(ref)));
}
static void flare(unsigned x,unsigned y,unsigned dx)
{
    RECT16 r={(short)x,(short)y,8,8};
    assert(MoveImage(&r,dx,112)==0);
    assert(psx_vram_move(&ref,(PsxRect){x,y,8,8},dx,112)==0);
    for(unsigned j=112;j<120;j++)
        assert(!memcmp(actual.words+j*1024+dx,ref.words+j*1024+dx,16));
    assert(actual.generation==ref.generation);
}
static void seed(unsigned x)
{
    RECT16 r={(short)x,112,2,1};
    u_long buf=0;
    assert(StoreImage2(&r,&buf)==0);
    assert(!memcmp(&buf,ref.words+112*1024+x,4));
}
#include "game_texture_cache.h"
#include "game_texture_decode.h"
static GameTextureCache cache;
static uint32_t pixels[65536],expected[65536],*textures[]={pixels};
typedef struct {float u,v;} Render3dsVertex;
static Render3dsVertex staging_vertices[6],room_vbo[8];
static struct GameDraw {unsigned page,clut,textured,first,count,primitives;} draws[]={
    {.textured=1,.count=6},{.textured=2,.primitives=2,.first=1},{.textured=1,.page=5}};
static unsigned draw_count=3;
static struct {unsigned base,next;} room_list[]={{0,0},{4,0}};
static bool render3ds_texture_update_tiles(uint32_t *p,GameTextureDecode *d,unsigned l,unsigned t,unsigned r,unsigned b)
{return game_texture_decode_tiles(d,p,l,t,r,b);}
#define render3ds_texture_linear(p,f) ((void)0)
#define render3ds_texture_psx_coverage(p,c) ((void)0)
#define vram actual
#include "old_window.inc"
#undef vram
static void windows(void)
{
    for(unsigned n=0;n<256;n++) {
        unsigned page=n&1?0x10d:0;
        draws[0].page=draws[1].page=page;
        prepare(32);seed(784);
        unsigned x=next()%256,y=next()%256;
        unsigned l=255,t=255,r=0,b=0;
        for(unsigned j=0;j<14;j++) {
            unsigned u=(x+next()%20)%256,v=(y+next()%20)%256;
            if(u<l)l=u;
            if(u>r)r=u;
            if(v<t)t=v;
            if(v>b)b=v;
            Render3dsVertex *p=j<6?staging_vertices+j:room_vbo+j-6;
            p->u=(u+.5f)/256;p->v=1-(v+.5f)/256;
        }
        cache.entries[0]=(GameTextureEntry){.dirty=true,.tx1=32,.ty1=32};
        memset(pixels,0xaa,sizeof(pixels));
        assert(update_page_window(0,page));
        GameTextureDecode d;
        assert(game_texture_decode_init(&d,&ref,page,0));
        assert(game_texture_decode_tiled(&d,expected));
        for(unsigned v=t/8;v<=b/8;v++)for(unsigned u=l/8;u<=r/8;u++) {
            unsigned off=(v*32+u)*64;
            assert(!memcmp(pixels+off,expected+off,256));
        }
        // A later dirty rectangle completely outside the sampled tile
        // must survive for a future camera, without any upload today.
        for(unsigned j=0;j<6;j++)staging_vertices[j]=(Render3dsVertex){0,1};
        for(unsigned j=0;j<8;j++)room_vbo[j]=(Render3dsVertex){0,1};
        cache.entries[0]=(GameTextureEntry){.dirty=true,.ty0=4,.tx1=32,.ty1=32};
        unsigned before=cache.uploads;
        assert(update_page_window(0,page) && cache.entries[0].dirty && cache.uploads==before);
        for(unsigned j=0;j<8;j++)room_vbo[j]=(Render3dsVertex){1,0};
        assert(update_page_window(0,page) && !cache.entries[0].dirty && cache.uploads==before+1);
        assert(!memcmp(pixels+4*32*64,expected+4*32*64,(32-4)*32*256));
        identical();
    }
    puts("PASS 256 indexed/wrapped mixed native and legacy UV windows against full RGB5 and texture decoding");
}
int main(void)
{
    for(unsigned i=0;i<512*1024;i++)actual.words[i]=ref.words[i]=(uint16_t)(next()>>16);
    for(unsigned i=0;i<128;i++) {
        unsigned origin=i%2?32:256;
        prepare(origin);
        if(i%3==0)seed(i%2?784:792);
        unsigned x=next()%320,y=origin+next()%224;
        if(i%4==0){x=319;y=252;} // both pages and ordinary VRAM
        if(i%7==0){x=784;y=113;} // fallback seed, overlapping move
        flare(x,y,i%2?792:784);
        seed(i%2?784:792);
        old_feedback_texture(8,31);
        OldFeedbackTiming sample;
        old_feedback_drain(&sample);
#ifdef TEST_OLD_TIMERS
        assert(sample.wait==17 && sample.gx==26 && sample.cache==15);
        assert(sample.check==(i==0?25u:0u));
        if(i%7==0)assert(sample.crop_pixels==0 && resolve_ticks==0);
        else if(i%4==0)assert(sample.crop_pixels==8 && resolve_ticks==2);
        else assert(sample.crop_pixels>0 && sample.crop_pixels<=64 && resolve_ticks>0);
        resolve_ticks=0;
#else
        assert(!(sample.wait|sample.gx|sample.cache|sample.check|sample.crop_pixels));
#endif
        old_feedback_drain(&sample);
        assert(!(sample.wait|sample.gx|sample.cache|sample.check|sample.crop_pixels));
        assert(old_partial_count==i+1 && !old_full_count && !old_fallback_count);
    }
    assert(old_page[0].dst && old_page[1].dst);
    old_feedback_texture(15|128,(70<<6)|63); // wrapped palette/image
    assert(old_full_count==1);
    old_feedback_texture(16|256|14,0); // wrapped direct image
    assert(old_full_count==2);
    identical();
    prepare(32);seed(784);
    old_feedback_texture(8,(45<<6)|1); // CLUT inside page
    assert(old_full_count==3);identical();
    prepare(32);seed(784);
    RECT16 clear={160,48,8,8};
    ClearImage(&clear,248,0,0);
    for(unsigned y=48;y<56;y++)for(unsigned x=160;x<168;x++)ref.words[y*1024+x]=31;
    ++ref.generation;identical();
    prepare(256);seed(792);
    RECT16 read={27,337,9,10};
    u_long data[90];
    assert(StoreImage(&read,data)==0);
    for(unsigned j=0;j<10;j++)
        assert(!memcmp((unsigned char*)data+j*18,ref.words+1024*(337+j)+27,18));
    identical();
    prepare(32);seed(792);
    RECT16 moving={200,100,24,17};
    assert(MoveImage(&moving,207,104)==0);
    assert(psx_vram_move(&ref,(PsxRect){200,100,24,17},207,104)==0);
    identical();
    prepare(32);seed(784);
    prepare(256);seed(792);
    readback_surface();identical();
    OldFeedbackTiming metrics;
    old_feedback_drain(&metrics);
    for(unsigned e=1;e<=4;e++) {
        old_crop_failed=0;
        prepare(256);seed(792);
        prepare(32);seed(784);
        old_feedback_drain(&metrics);
        prepare(256);fail=e;flare(27,292,784);
        old_feedback_drain(&metrics);
#ifdef TEST_OLD_TIMERS
        assert(metrics.wait==17 && metrics.check==0);
        assert(metrics.gx==(e<3?0u:e==3?12u:26u));
        assert(metrics.cache==(e==1?4u:e==2?7u:e==3?11u:15u));
#endif
        assert(old_crop_failed);identical();
    }
    for(unsigned e=1;e<=2;e++) {
        old_crop_verified=old_crop_failed=0;
        prepare(32);corrupt=e;flare(123,44,792);
        assert(old_crop_failed);identical();
        corrupt=0;
    }
    old_crop_verified=old_crop_failed=0;
    prepare(32);vram_selected=1;seed(784);identical();vram_selected=0;
    old_feedback_drain(&metrics);
#ifdef TEST_OLD_TIMERS
    game_prof_enabled=0;
#endif
    prepare(256);seed(792);old_room_feedback=0;
    old_feedback_drain(&metrics);
    assert(!(metrics.wait|metrics.gx|metrics.cache|metrics.check|metrics.crop_pixels));
    prepare(32);flare(80,280,784);identical();
    unsigned partial,full,fallback;
    old_feedback_counts(&partial,&full,&fallback);
    assert(fallback==7);old_room_feedback=1;windows();
    printf("PASS dual page history, 128 alternating cuts, STP, CLUT, overlapping writes and transfer failures. partial=%u full=%u fallback=%u\n",partial,full,fallback);
}
