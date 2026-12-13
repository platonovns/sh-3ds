// Linux fixture. Run from a temporary directory with sdmc:/3ds/silenthill/.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <assert.h>
#include <string.h>
#define SH_3DS_GAME
#define SH_PLAYTEST
#include "../include/game_profile.h"
#include "../include/room_native.h"
#include "../include/old_feedback.h"
void old_feedback_drain(OldFeedbackTiming *p){*p=(OldFeedbackTiming){0};}
unsigned old_spu_room_blocks(void){return 0;}
RoomStats room_stats;
unsigned old_bone_counts[3];
unsigned room_flags,room_active,room_depth=1;
static unsigned shared,room_audio_choice,spu_test_mode,mix_profile;
int game_spu_affinity(void){return -2;}
int game_xa_affinity(void){return -2;}
static int player_health=409600;
unsigned old_spu_group_frames(void){return 0;}
unsigned old_spu_octet_frames(void){return 0;}
unsigned old_spu_eighth_voices(void){return 0;}
unsigned old_spu_changing_voices(void){return 0;}
unsigned old_spu_quarter_voices(void){return 0;}
void game_audio_share(unsigned n){shared=n;}
void game_audio_share_stats(unsigned a[8]){static unsigned n;a[0]=n+=shared;}
void game_audio_share_report(FILE *f){fputs("syscore_created=1\n",f);}
static unsigned room_scope_flags(void){return 0;}
static void room_set(unsigned flags){room_flags=flags;}
void old_spu_lite_counts(unsigned *blocks,unsigned *voices) {
    static unsigned n;
    *blocks=n+=!!(room_flags&4);*voices=n*3;
}
void old_feedback_counts(unsigned *partial,unsigned *full,unsigned *fallback) {
    static unsigned n;
    *partial=n+=!!(room_flags&2);*full=*fallback=0;
}
#define LT_AUDIO_WORDS 16
#define SYSCLOCK_ARM11 1000000
#define SH_BUILD_ID "fixture"
static int old_geometry=1,old_light=1,game3ds_is_new,model_result,player_x,player_z,player_yaw;
static unsigned fps_limit=60,player_state,pad_held,__ctru_heap_size=12345;
static struct { unsigned misses,uploads; } cache;
typedef struct { unsigned ticks,sim,raw,wait,texture,commands,lower,primitives,draws,
    linear,heap,state,file,reads,cmdpermille,vertices,lights; } OldFrame;
unsigned game3ds_classic_view,game_state=11,suspended;
void Game3ds_CpuRecorderView(int32_t out[7]) {out[0]=1;}
void Game3ds_ClassicView(unsigned v){game3ds_classic_view=v;}
void ab_audio_suspend(unsigned v){suspended=v;}
void game3ds_gpu_extent(uint32_t *w,uint32_t *h){*w=game3ds_classic_view?320:400;*h=240;}
static void stage11a_lifetime_audio(uint32_t *p) {p[5]=1;p[3]=suspended?4:0;}
static int active;
static void game_prof_lifetime_toggle(unsigned on) {active=on;}
static unsigned svcGetSystemTick(void) {return 1;}
static void stage4_fs_game_report(FILE *f) {(void)f;}
static void game_cpu_audit_report(FILE *f) {fputs("fixture=1\n",f);}
unsigned ab_audio_wait(void) {return 120;}
void ab_drain(unsigned *gp,unsigned *extra,unsigned *scene) {
    gp[GP_UPDATE]=60000;gp[GP_WORLD]=40000;gp[GP_SPU]=suspended?0:12000;
    extra[AB_XFORM]=old_geometry?4000:10000;extra[AB_TIMERS]=65000;
    scene[0]=room_active?24:0;scene[1]=room_active?4:0;
}
static unsigned mixer=2,used,spans;
void old_spu_span_counts(unsigned *d,unsigned *s){*d=spans+=(mixer==2);*s=spans;}
void old_spu_mixer(unsigned enabled){mixer=enabled;}
void old_spu_counts(unsigned *d,unsigned *s){*d=used+=(mixer!=0);*s=0;}
#include "../include/psx_readback_region.h"
OldResolveStats old_rb;
unsigned old_scaled=1,old_check;
static unsigned old_fast_resolve=1,old_native_pixels,old_page_pixels;
#include "../source/old_ab.inc"
int main(void) {
    unsigned trial=getenv("READBACK")?3:getenv("SPU_MIX")?2:getenv("WIDTH_AUDIO")!=NULL;
    if(getenv("ROOM")){trial=4;room_active=1;}
    if(getenv("SHARE")){trial=5;room_active=1;room_flags=7;}
    if(trial==5) {
        ab=calloc(AB_TOTAL,sizeof(*ab));assert(ab);
        for(unsigned i=0;i<AB_TOTAL;i++) {
            AbRow *r=ab+i;r->mode="01322310"[i/36]-'0';
            r->scene[0]=24;r->scene[1]=4;r->flags=7;r->frame.state=11;
            r->frame.ticks=1000-60*r->mode;r->sys[0]=i;
        }
        assert(ab_audio_choice()==3);
        ab[287].sys[3]=1;assert(ab_audio_choice()==1);
        ab[287].sys[3]=0;ab[91].drops=1;assert(ab_audio_choice()==2);
        ab[111].pad=1;assert(ab_audio_choice()==0);
        free(ab);ab=NULL;
    }
    if(getenv("ROUTE")) {
        ab_start(AB_ROUTE);
        for(unsigned i=0;i<ROUTE_RING*2+37;i++) {
            player_x=i;player_state=i%53?0:13;
            OldFrame f={.ticks=50000,.state=11};
            ab_collect(&f);
            assert(ab && active && !suspended && mixer==2);
        }
        assert(ab_n==ROUTE_RING && ab[route_head].x==ROUTE_RING+37);
        ab_finish_run();assert(ab_status==1 && !ab && !active);
        puts("PASS route wrap and game over");return 0;
    }
    ab_start(trial);
    for(unsigned i=0;i<AB_TOTAL;i++) {
        assert(ab && active && old_geometry==(trial || (i>=72 && i<216)));
        if(trial==5) {
            unsigned m="01322310"[i/36]-'0';
            assert(room_flags==7 && shared==m/2 && mixer==8+(m&1) && !suspended);
        }
        if(trial==4) {
            assert(room_flags==(unsigned)("0132645775462310"[i/18]-'0') && !suspended);
            if(room_flags&1)room_stats=(RoomStats){.models=5,.accepted=4,.hits=4,.vertices=90,.queued=30,.submitted=30,.packets=30};
        }
        if(trial==3) {
            assert(!old_fast_resolve && old_scaled==(i>=72 && i<216) && mixer==2 && !suspended);
            old_rb=(OldResolveStats){400,240,320,224,1,71680,71680*old_scaled,71680*old_check,0};
            old_check=0;
            old_native_pixels+=96000*old_fast_resolve;
            old_page_pixels+=71680*old_fast_resolve;
        }
        if(trial==2)assert(mixer==1+(i>=72 && i<216) && !suspended);
        if(trial==1) {
            unsigned mode="01322310"[i/36]-'0';
            assert(suspended==mode/2 && game3ds_classic_view==mode%2);
        }
        OldFrame frame={.ticks=old_geometry?80000:100000,.state=11,
                        .vertices=old_geometry?125:0,.sim=350,.raw=350};
        ab_gpu_sample(1.25,2.5,true);
        ab_collect(&frame);
    }
    assert(!room_flags && old_fast_resolve && mixer==2 && !suspended && !game3ds_classic_view);
    assert(!ab && !active && ab_status==1 && old_geometry==1 && old_light==1);
    printf("ABBA completed, %zu bytes per row\n",sizeof(AbRow));
}
