#ifndef SH_GAME_MODERN_CONTROLS_H
#define SH_GAME_MODERN_CONTROLS_H
#include <stdint.h>
/* Movement intent consumed by the native player-state hook. C-stick bits
 * never enter this vector. A physical D-pad direction owns the whole vector. */
enum GameControlMode {GAME_CONTROL_TANK,GAME_CONTROL_MODERN,GAME_CONTROL_HYBRID};
enum GameRunMode {GAME_RUN_CLASSIC,GAME_RUN_ALWAYS,GAME_RUN_TOGGLE,GAME_RUN_ANALOG};
/* One native scalar speed is applied along the camera-relative bearing. */
static inline int game_relative_world_heading(int camera_yaw,int stick_yaw)
{return (camera_yaw+stick_yaw)&4095;}
static inline int game_diagonal_speed(int speed,int diagonal)
{return diagonal?(int)((int64_t)speed*98/100):speed;}
static inline int game_camera_reseed(int seeded,unsigned old_mode,unsigned mode,
                                     int old_map,int map,int dx,int dz)
{
    /* Room IDs also mark seamless changes of music along a single street.
     * Only a discontinuous relocation or a new map/mode needs a new orbit. */
    return !seeded || old_mode!=mode || old_map!=map ||
           dx < -8192 || dx > 8192 || dz < -8192 || dz > 8192;
}
static inline int game_reticle_visible(unsigned mode,int aiming)
{return mode==1 || (mode==0 && aiming);}
static inline int game_eye_clearance(int distance,int hit)
{
    /* Q12, keep the eye on the player's side of the saturated GTE divide. */
    int safe=hit-1920;
    return safe<=0?0:safe<distance?safe:distance;
}
/* Q12 camera-space offset, squared angular miss for ranking. Keep a
 * small close-range allowance, cap assistance in the distance. */
static inline int game_focus_score(int x,int y,int z,int fx,int fy,int fz)
{
    const int limit=16*4096;
    if(x < -limit || x>limit || y < -limit || y>limit || z < -limit || z>limit)return -1;
    int along=(x*fx+y*fy+z*fz)>>12;
    if(along<1024 || along>limit)return -1;
    int dx=(x-((along*fx)>>12))>>4;
    int dy=(y-((along*fy)>>12))>>4;
    int dz=(z-((along*fz)>>12))>>4;
    int miss=dx*dx+dy*dy+dz*dz;
    int depth=along>>4;
    int radius=72+depth/14;
    if(radius>224)radius=224;
    if(radius>depth/3)radius=depth/3;
    if(miss>radius*radius)return -1;
    return (int)(((int64_t)miss<<16)/(depth*depth));
}
/* Separate thresholds prevent jitter when the pad rests near the boundary. */
static inline int game_run_analog(int running,int x,int y,int digital)
{
    int magnitude=x*x+y*y;
    if(digital)return 1;
    if(running)return magnitude>=85*85;
    return magnitude>=105*105;
}
static inline int game_run_select(unsigned mode,int classic,int held,int clicked,int x,int y,int digital,
                                  unsigned *toggle,unsigned *analog)
{
    if(mode==GAME_RUN_ALWAYS)return !held;
    if(mode==GAME_RUN_TOGGLE) {if(clicked)*toggle=!*toggle;return *toggle!=0;}
    if(mode==GAME_RUN_ANALOG) {*analog=game_run_analog(*analog,x,y,digital);return *analog!=0;}
    return classic;
}
static inline int64_t game_camera_step(int axis_q12,int speed,int dt,unsigned percent)
{
    return (int64_t)axis_q12*speed*dt*percent*65536/(4096LL*136*100);
}
static inline int game_camera_pitch_update(int pitch,int64_t *fraction,int axis_q12,int dt,unsigned percent,int low,int high)
{
    *fraction+=game_camera_step(axis_q12,28,dt,percent);
    int step=(int)(*fraction/65536);*fraction-=(int64_t)step*65536;
    pitch+=step;
    if(pitch<low)pitch=low;
    if(pitch>high)pitch=high;
    return pitch;
}
static inline int game_camera_head_valid(int64_t x,int64_t y,int64_t z)
{
    const int64_t limit=4*4096;
    return x>=-limit && x<=limit && y>=-limit && y<=limit && z>=-limit && z<=limit;
}
static inline int game_control_vector(unsigned mode,uint32_t keys,int circle_x,int circle_y,int *x,int *z)
{
    *x=*z=0;
    if(mode==GAME_CONTROL_TANK || mode>GAME_CONTROL_HYBRID)return 0;
    if(keys&0xf0) {
        if(mode==GAME_CONTROL_HYBRID)return 0;
        *x=(int)((keys>>4)&1)-(int)((keys>>5)&1);
        *z=(int)((keys>>6)&1)-(int)((keys>>7)&1);
    } else if(circle_x*circle_x+circle_y*circle_y>=30*30) {
        *x=circle_x;*z=circle_y;
    }
    return *x || *z;
}
#endif
