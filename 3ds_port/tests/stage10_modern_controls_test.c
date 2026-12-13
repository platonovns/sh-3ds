#include "game_modern_controls.h"
#include "game_pad.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    for(unsigned mode=0;mode<3;mode++)for(unsigned c=0;c<16;c++) {
        unsigned keys=c<<24;int x,z;
        assert(!game_control_vector(mode,keys,0,0,&x,&z));
        assert(!game_pad_buttons(keys));
        int active=game_control_vector(mode,keys,83,119,&x,&z);
        assert(active==(mode!=GAME_CONTROL_TANK));
        if(active)assert(x==83 && z==119);
        active=game_control_vector(mode,keys|(1u<<1),83,119,&x,&z);
        assert(active==(mode!=GAME_CONTROL_TANK));
        if(active)assert(x==83 && z==119);
        active=game_control_vector(mode,keys|(1u<<5),83,119,&x,&z);
        assert(active==(mode==GAME_CONTROL_MODERN));
        if(active)assert(x==-1 && z==0);
        assert(game_pad_buttons(keys|(1u<<5)|(1u<<30))==(1u<<7));
    }
    assert(!game_run_analog(0,104,0,0));
    assert(game_run_analog(0,105,0,0));
    assert(game_run_analog(1,85,0,0));
    assert(!game_run_analog(1,84,0,0));
    assert(game_run_analog(0,0,0,1));
    unsigned toggled=0,analog=0;
    assert(!game_run_select(GAME_RUN_CLASSIC,0,1,1,0,0,0,&toggled,&analog));
    assert(game_run_select(GAME_RUN_CLASSIC,1,0,0,0,0,0,&toggled,&analog));
    assert(game_run_select(GAME_RUN_ALWAYS,0,0,0,0,0,0,&toggled,&analog));
    assert(!game_run_select(GAME_RUN_ALWAYS,1,1,0,0,0,0,&toggled,&analog));
    assert(game_run_select(GAME_RUN_TOGGLE,0,0,1,0,0,0,&toggled,&analog));
    assert(game_run_select(GAME_RUN_TOGGLE,0,0,0,0,0,0,&toggled,&analog));
    assert(!game_run_select(GAME_RUN_TOGGLE,0,0,1,0,0,0,&toggled,&analog));
    assert(game_run_select(GAME_RUN_ANALOG,0,0,0,110,0,0,&toggled,&analog));
    assert(game_run_select(GAME_RUN_ANALOG,0,0,0,90,0,0,&toggled,&analog));
    assert(!game_run_select(GAME_RUN_ANALOG,0,0,0,80,0,0,&toggled,&analog));
    for(int a=-4096;a<=4096;a+=512) {
        int64_t one=game_camera_step(a,40,136,200);
        int64_t two=2*game_camera_step(a,40,68,200);
        assert(one-two>=-1 && one-two<=1);
    }
    assert(game_camera_step(4096,40,136,450)>game_camera_step(4096,40,136,75));
    assert(game_diagonal_speed(4096,0)==4096);
    assert(game_diagonal_speed(4096,1)<4096);
    assert(game_diagonal_speed(-4096,1)>-4096);
    assert(game_camera_head_valid(0,-6836,4096));
    assert(!game_camera_head_valid(5*4096,0,0));
    assert(!game_camera_head_valid(INT64_MAX,0,0));
    for(int cam=0;cam<4096;cam+=1024) {
        assert(game_relative_world_heading(cam,0)==cam);
        assert(game_relative_world_heading(cam,1024)==((cam+1024)&4095));
        assert(game_relative_world_heading(cam,2048)==((cam+2048)&4095));
        assert(game_relative_world_heading(cam,-1024)==((cam+3072)&4095));
        assert(game_relative_world_heading(cam,512)==((cam+512)&4095));
    }
    assert(!game_camera_reseed(1,3,3,7,7,4,4));
    assert(!game_camera_reseed(1,1,1,7,7,700,-920));
    assert(game_camera_reseed(1,1,1,7,7,0,-8200));
    assert(game_camera_reseed(1,1,1,7,8,0,0));
    assert(game_eye_clearance(919,1200)==0 && game_eye_clearance(919,2320)==400);
    assert(game_eye_clearance(919,3500)==919);
    for(int aim=0;aim<2;aim++) {
        assert(game_reticle_visible(0,aim)==aim && game_reticle_visible(1,aim));
        assert(!game_reticle_visible(2,aim));
    }
    assert(game_camera_reseed(1,3,2,7,7,4,4));
    int close=game_focus_score(1400,0,16384,0,0,4096);
    assert(close>0 && close<game_focus_score(2200,0,16384,0,0,4096));
    assert(game_focus_score(0,0,-4096,0,0,4096)<0);
    assert(game_focus_score(0,4800,16384,0,0,4096)<0);
    assert(game_focus_score(65537,0,0,4096,0,0)<0);
    assert(game_focus_score(16384,0,1400,4096,0,0)==close);
    int pitch=0;int64_t fraction=0;
    for(int i=0;i<30;i++)pitch=game_camera_pitch_update(pitch,&fraction,-4096,136,200,-900,900);
    int held=pitch;
    for(int i=0;i<1200;i++)pitch=game_camera_pitch_update(pitch,&fraction,0,68,200,-900,900);
    assert(pitch==held);
    puts("PASS: three-mode vector contract; C-stick isolation; D-pad priority.");
}
