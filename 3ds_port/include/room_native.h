#ifndef SH_ROOM_NATIVE_H
#define SH_ROOM_NATIVE_H
#include <stdint.h>
#include "render_3ds.h"
/* The only shared ABI between the engine and SDK is plain numeric data. */
enum { ROOM_FACES=2304, ROOM_MODELS=192, ROOM_REGS=9 };
typedef struct {
    unsigned models,hits,accepted,vertices,faces,queued,submitted,batches;
    unsigned special,material,indices,capacity,env,builds,planes,packets;
    unsigned build_ticks,issue_ticks;
    unsigned cap_alloc,cap_empty,cap_frame,cap_models,cap_faces,evicted,recycled;
    unsigned view_hits,view_faces;
} RoomStats;
/* Savegame map and room IDs are signed bytes. Playable overlays end at
 * MAP7_S03. Reject negative sentinels, empty test maps and transition IDs. */
static inline unsigned room_supported(unsigned map,unsigned number)
{
    return map<=42 && number<=127;
}
/* An IPD placement is culled only if the entire local AABB is outside
 * a single conservative plane. Match the per-vertex Q12 shift and the
 * near-camera projection clamp exactly. This is independent of lighting. */
typedef struct { int16_t lo[3],hi[3]; } RoomBounds;
static inline void room_extend(RoomBounds *b,int x,int y,int z)
{
    const int v[]={x,y,z};
    for(int k=0;k<3;k++) {
        if(v[k]<b->lo[k])b->lo[k]=v[k];
        if(v[k]>b->hi[k])b->hi[k]=v[k];
    }
}
static inline int room_bound_axis(const RoomBounds *b,const short *m,int upper)
{
    int sum=0;
    for(int k=0;k<3;k++)sum+=m[k]*(((m[k]>=0)==upper)?b->hi[k]:b->lo[k]);
    return sum>>12;
}
static inline int room_bounds_outside(const RoomBounds *b,const short m[3][3],
                                      int tx,int ty,int tz,int screen,int half,unsigned farZ)
{
    int z=tz+room_bound_axis(b,m[2],1);
    if(z<=0 || tz+room_bound_axis(b,m[2],0)>(int)farZ)return 1;
    if(z<screen/2)z=screen/2;
    int side=half*z+screen*3,top=124*z+screen*3;
    return (tx+room_bound_axis(b,m[0],0))*screen>side ||
           (tx+room_bound_axis(b,m[0],1))*screen<-side ||
           (ty+room_bound_axis(b,m[1],0))*screen>top ||
           (ty+room_bound_axis(b,m[1],1))*screen<-top;
}
extern RoomStats room_stats;
extern unsigned room_flags,room_depth,room_fog;
// Exact OT ordinal (1..3072) and Q12 fog (0..4096), GPU_SHORT x 2.
// Only room_flatten may write these streams, after FrameBegin.
typedef struct { int16_t rank,fog; } RoomKey;
extern RoomKey *room_keys_gpu;
extern uint16_t *room_indices_gpu;
extern int16_t room_ramp[ROOM_FACES*4];
// Low two bits suppress triangles. Priority faces draw the texture
// before masked fog. The two passes may share one index range.
enum { ROOM_PRIORITY=4, ROOM_OVERLAY=8, ROOM_FOG_ONLY=16 };
extern uint8_t room_skip[ROOM_FACES];
extern float room_params[ROOM_REGS][4];
extern Render3dsVertex *room_vbo;
extern unsigned room_vbo_end,room_vbo_clean;
void room_ipd_begin(void);
void room_cache_reset(void);
int room_reserve(void);
void room_release(void);
Render3dsVertex *old_polygon_span(unsigned count,unsigned page,unsigned clut,unsigned textured,
                                   unsigned blend,const int clip[4]);
void room_stage(unsigned base,unsigned page,unsigned clut);
void room_render_begin(unsigned count,unsigned lo,unsigned hi);
void room_render_end(void);
void room_render_legacy(void);
void room_render_replay(unsigned enable);
unsigned room_has_stp(const Render3dsTexture *texture);
Render3dsVertex *room_screen_span(unsigned count);
int room_render_screen(unsigned count,Render3dsTexture *texture,unsigned blend);
int room_render_draw(unsigned start,unsigned count,Render3dsTexture *texture,unsigned blend,unsigned underlay);
#endif
