/* Native input intent. The original lower/upper-body, speed, animation and
 * swept collision machines retain ownership of locomotion and combat. */
#include "game.h"
#include "game3ds.h"
#include "game_controls.h"
#include "bodyprog/bodyprog.h"
#include "bodyprog/player.h"
#include "bodyprog/math/math.h"
#include "bodyprog/view/vw_main.h"
#include "bodyprog/view/vw_system.h"
#include "bodyprog/collision/ray.h"
#include "bodyprog/screen/cutscene_border.h"
#include "bodyprog/screen/screen_data.h"
#include <string.h>
extern s32 D_800C454C;
extern q19_12 D_800C4550;
extern q19_12 g_Player_HeadingAngle;
static uint32_t keys;
static unsigned tank_chord,tank_pending;
static unsigned run_toggle,run_analog,last_run_mode=99;
static int circle_x,circle_y,look_x,look_y;
static int modern,have_camera,have_travel,locked,last_mode=-1;
static int strafe_active,strafe_moving,strafe_x,strafe_z;
static int modern_diagonal;
static int previous_yaw,travel_yaw,lock_yaw,lock_stick,map=-1,room=-1;
static VECTOR3 previous_camera;
static uint32_t last_move_clock;
/* Q12 sub-angle precision prevents a low analog deflection being rounded to
 * zero at 60 Hz. The view is an offset on a fresh authored matrix each update. */
static int look_yaw,look_pitch;
static uint32_t look_clock;
static int look_started;
static int alt_active,alt_seed,alt_yaw,alt_pitch,alt_map=-1,alt_prev_x,alt_prev_z;
static unsigned alt_last_mode;
static int alt_previous_body_yaw;
static int fps_ref_valid;
static VECTOR3 fps_head_ref;
static s32 fps_swing_pull;
static s64 yaw_fraction,pitch_fraction;
static int norm(int a) {return ((a+2048)&4095)-2048;}
void Game3ds_ControlsReset(void)
{
    alt_active=alt_seed=strafe_active=strafe_moving=0;
    run_toggle=run_analog=0;
    modern=have_camera=have_travel=locked=0;
    look_yaw=look_pitch=look_started=0;
    tank_chord=tank_pending=0;
}
void Game3ds_TankActions(void)
{
    if(game3ds_control_mode()!=GAME_CONTROL_TANK) {tank_chord=tank_pending=0;return;}
    unsigned held=g_Controller0->heldBtnFlags;
    unsigned left=(held & g_GameWork.config.controllerConfig.stepLeft)!=0;
    unsigned right=(held & g_GameWork.config.controllerConfig.stepRight)!=0;
    unsigned lr=left && right;
    unsigned quick=(keys&(1u<<7)) && (held & g_GameWork.config.controllerConfig.run);
    unsigned chord=lr?1:quick?2:0;
    int active=Game3ds_CanPause() && !g_Player_DisableControl && !g_Player_IsAiming && !g_SysWork.playerCombat.isAiming;
    if(!active || !chord)tank_pending=0;
    else if(chord!=tank_chord)tank_pending=chord;
    if((tank_pending==1 && g_SysWork.playerWork.extra.lowerBodyState==PlayerLowerBodyState_JumpBackward) ||
       (tank_pending==2 && (g_SysWork.playerWork.extra.lowerBodyState==PlayerLowerBodyState_QuickTurnRight ||
                            g_SysWork.playerWork.extra.lowerBodyState==PlayerLowerBodyState_QuickTurnLeft)))tank_pending=0;
    g_Player_IsSteppingLeftTap=g_Player_IsSteppingRightTap=0;
    if(active) {
        g_Player_IsSteppingLeftHold=left && !lr;
        g_Player_IsSteppingRightHold=right && !lr;
    }
    if(active && chord) {
        g_Player_IsSteppingLeftHold=g_Player_IsSteppingRightHold=0;
        g_Player_IsMovingBackward=0;g_Player_IsMovingForward=0;
        if(tank_pending==chord) {
            if(chord==2)g_Player_IsSteppingLeftTap=g_Player_IsSteppingRightTap=1;
            else {
                g_Player_IsMovingBackward=1;
                g_Player_IsRunning=!g_GameWork.config.extraWalkRunCtrl;
            }
        }
    }
    tank_chord=chord;
}
void Game3ds_InputSample(uint32_t value,int cx,int cy,int rx,int ry)
{
    keys=value;circle_x=cx;circle_y=cy;look_x=rx;look_y=ry;
}
void Game3ds_RunModeApply(void)
{
    unsigned mode=game3ds_run_mode(),button=g_GameWork.config.controllerConfig.run;
    if(mode!=last_run_mode) {run_toggle=run_analog=0;last_run_mode=mode;}
    if(mode==GAME_RUN_CLASSIC || g_GameWork.gameState!=GameState_InGame ||
       g_SysWork.sysState!=SysState_Gameplay || g_Player_DisableControl ||
       (g_SysWork.sysFlags&(SysFlag_CutsceneActive|SysFlag_DemoActive)))return;
    g_Player_IsRunning=game_run_select(mode,g_Player_IsRunning,
        (g_Controller0->heldBtnFlags&button)!=0,(g_Controller0->clickedBtnFlags&button)!=0,
        circle_x,circle_y,(keys&0xf0)!=0,&run_toggle,&run_analog);
}
static int free_locomotion(void)
{
    /* Gameplay can resume while the cinematic border is still retracting.
     * Pause/camera ownership includes that border, movement ownership does
     * not: falling back to tank here would reverse the first held direction. */
    return g_GameWork.gameState==GameState_InGame && g_SysWork.sysState==SysState_Gameplay &&
        !(g_SysWork.sysFlags&SysFlag_CutsceneActive) && !g_Player_DisableControl &&
        !g_SysWork.playerCombat.isAiming && !g_Player_IsAiming &&
        !(g_Controller0->heldBtnFlags & g_GameWork.config.controllerConfig.aim) &&
        !(game3ds_control_mode()==GAME_CONTROL_TANK &&
          (g_Controller0->heldBtnFlags & g_GameWork.config.controllerConfig.action)) &&
        (g_SysWork.playerWork.extra.state==PlayerState_None ||
         g_SysWork.playerWork.extra.state==PlayerState_Combat) &&
        g_SysWork.playerWork.extra.lowerBodyState<=PlayerLowerBodyState_RunLeft &&
        !(g_SysWork.sysFlags&SysFlag_DemoActive);
}
void Game3ds_MovementInput(void)
{
    int mode=game3ds_control_mode(),x,z;
    modern=strafe_active=strafe_moving=modern_diagonal=0;
    if(mode!=last_mode) {Game3ds_ControlsReset();last_mode=mode;}
    if(alt_active && mode!=GAME_CONTROL_TANK && !(mode==GAME_CONTROL_HYBRID && (keys&0xf0)) &&
       g_GameWork.gameState==GameState_InGame && g_SysWork.sysState==SysState_Gameplay &&
       !(g_SysWork.sysFlags&(SysFlag_CutsceneActive|SysFlag_DemoActive)) && !g_Player_DisableControl &&
       (game3ds_camera_mode()==3 || g_Player_IsAiming || g_SysWork.playerCombat.isAiming ||
        (g_Controller0->heldBtnFlags&g_GameWork.config.controllerConfig.aim))) {
        int moving=game_control_vector(mode,keys,circle_x,circle_y,&x,&z);
        strafe_active=1;strafe_moving=moving;strafe_x=x;strafe_z=z;
        modern_diagonal=moving && x!=0 && z!=0;
        g_Player_IsMovingForward=(g_Player_IsMovingForward&2)|(moving && z>0);
        g_Player_IsMovingBackward=moving && z<0;
        g_Player_IsSteppingLeftHold=moving && x<0;
        g_Player_IsSteppingRightHold=moving && x>0;
        g_Player_IsSteppingLeftTap=g_Player_IsSteppingRightTap=0;
        g_Player_IsTurningLeft=g_Player_IsTurningRight=0;
        g_Player_HasMoveInput=moving;
        /* Native aiming has walk/sidestep, not an aim-run animation. Backward
         * is a walk too: do not turn ordinary back input into a back-hop. */
        if(z<0 || g_Player_IsAiming || g_SysWork.playerCombat.isAiming ||
           (g_Controller0->heldBtnFlags&g_GameWork.config.controllerConfig.aim))g_Player_IsRunning=0;
        have_camera=have_travel=locked=0;return;
    }
    /* Combat and aim-stop animations can outlive the released aim input.
     * While they finish, do not feed their temporary tank fallback a held
     * modern direction: down+run would otherwise start a backward jump. */
    if(mode!=GAME_CONTROL_TANK && !(mode==GAME_CONTROL_HYBRID && (keys&0xf0)) &&
       g_GameWork.gameState==GameState_InGame && g_SysWork.sysState==SysState_Gameplay &&
       !(g_SysWork.sysFlags&(SysFlag_CutsceneActive|SysFlag_DemoActive)) &&
       (g_SysWork.playerWork.extra.state==PlayerState_None ||
        g_SysWork.playerWork.extra.state==PlayerState_Combat) &&
       !g_Player_DisableControl && !g_Player_IsAiming &&
       !(g_Controller0->heldBtnFlags & g_GameWork.config.controllerConfig.aim) &&
       (!g_SysWork.playerCombat.isAiming || g_GameWork.config.extraWeaponCtrl) &&
       !free_locomotion()) {
        g_Player_IsMovingForward=g_Player_IsMovingBackward=0;
        g_Player_IsTurningLeft=g_Player_IsTurningRight=0;
        g_Player_IsSteppingLeftHold=g_Player_IsSteppingRightHold=0;
        g_Player_IsSteppingLeftTap=g_Player_IsSteppingRightTap=0;
        g_Player_HasMoveInput=0;
    }
    if(!free_locomotion() || mode==GAME_CONTROL_TANK ||
       (mode==GAME_CONTROL_HYBRID && (keys&0xf0))) {
        have_camera=have_travel=locked=0;return;
    }
    modern=1;
    int moving=game_control_vector(mode,keys,circle_x,circle_y,&x,&z);
    modern_diagonal=moving && x!=0 && z!=0;
    uint32_t now=game3ds_q12_clock();
    if(now-last_move_clock>1229 || map!=g_SavegamePtr->mapIdx || room!=g_SavegamePtr->mapRoomIdx)
        have_camera=have_travel=locked=0;
    last_move_clock=now;map=g_SavegamePtr->mapIdx;room=g_SavegamePtr->mapRoomIdx;
    SVECTOR angle;VECTOR3 position;
    vwGetViewAngle(&angle);vwGetViewPosition(&position);
    int yaw=angle.vy&4095,snap=0;
    if(have_camera) {
        int64_t dx=position.vx-previous_camera.vx,dz=position.vz-previous_camera.vz;
        int threshold=(284*(g_DeltaTime>0?g_DeltaTime:136))/136;
        snap=dx*dx+dz*dz>12288LL*12288 || ABS(norm(yaw-previous_yaw))>threshold;
    }
    previous_camera=position;previous_yaw=yaw;have_camera=1;
    if(moving) {
        int stick=ratan2(x,z);
        if(snap && have_travel && !locked) {locked=1;lock_yaw=travel_yaw;lock_stick=stick;}
        int steer=norm(stick-lock_stick);
        if(locked && ABS(steer)>512)locked=0;
        travel_yaw=locked?game_relative_world_heading(lock_yaw,steer):game_relative_world_heading(yaw,stick);
        have_travel=1;
    } else locked=0;
    /* Semantic locomotion intent, not synthetic tank pad presses. Forward
     * history remains a two-bit register aged by Player_Controller itself. */
    g_Player_IsMovingForward=(g_Player_IsMovingForward&2)|(moving!=0);
    g_Player_IsMovingBackward=g_Player_IsTurningLeft=g_Player_IsTurningRight=0;
    g_Player_IsSteppingLeftHold=g_Player_IsSteppingRightHold=0;
    g_Player_IsSteppingLeftTap=g_Player_IsSteppingRightTap=0;
    g_Player_HasMoveInput=moving;
}
int Game3ds_ModernStrafeActive(void) {return strafe_active;}
void Game3ds_MovementApply(void)
{
    if(strafe_active && alt_active && !g_Player_DisableControl) {
        s_SubCharacter *p=&g_SysWork.playerWork.player;
        int state=g_SysWork.playerWork.extra.lowerBodyState;
        /* Do not take heading from a jump, hit, melee attack or reload. */
        if(state<=PlayerLowerBodyState_RunLeft ||
           (state>=PlayerLowerBodyState_Aim && state<=PlayerLowerBodyState_AimRunLeft)) {
            p->rotation.vy=alt_yaw;D_800C454C=0;
            if(strafe_moving) {
                /* Fixed-point position integration rounds both components;
                 * leave a small guard so diagonals cannot outrun a straight. */
                D_800C4550=game_diagonal_speed(D_800C4550,modern_diagonal);
                g_Player_HeadingAngle=norm(ratan2(strafe_x,strafe_z));
                p->properties.player.headingAngle=g_Player_HeadingAngle;
            }
            return;
        }
    }
    if(alt_active && !g_Player_DisableControl &&
       (g_Player_IsAiming || g_SysWork.playerCombat.isAiming ||
        (game3ds_camera_mode()==3 && game3ds_control_mode()!=GAME_CONTROL_TANK &&
         !(game3ds_control_mode()==GAME_CONTROL_HYBRID && (keys&0xf0)) &&
         (g_Player_IsMovingForward || g_Player_IsMovingBackward)))) {
        s_SubCharacter *p=&g_SysWork.playerWork.player;
        p->rotation.vy=alt_yaw;D_800C454C=0;
        return;
    }
    if(!modern || !free_locomotion() || !have_travel)return;
    s_SubCharacter *p=&g_SysWork.playerWork.player;
    int difference=norm(travel_yaw-p->rotation.vy);
    if(alt_active)D_800C4550=game_diagonal_speed(D_800C4550,modern_diagonal);
    int max_step=341*g_DeltaTime/136; /* ~900 degrees/s, PC's cosmetic slew. */
    int step=CLAMP(difference,-max_step,max_step);
    D_800C454C=step*16;
    g_Player_HeadingAngle=norm(travel_yaw-(p->rotation.vy+step));
    p->properties.player.headingAngle=g_Player_HeadingAngle;
}
static int axis(int value)
{
    /* C-stick service range is +/-156. Keep proportional input outside 15%. */
    int magnitude=ABS(value);if(magnitude<=24)return 0;
    if(magnitude>156)magnitude=156;
    return (value<0?-1:1)*(magnitude-24)*4096/132;
}
static int ease(int current,int target,unsigned dt)
{
    /* 70 ms first-order response, bounded to 150 deg/s. */
    int delta=(int)((int64_t)(target-current)*dt/(287+dt));
    int limit=(int)(1707LL*4096*dt/4096);
    return current+CLAMP(delta,-limit,limit);
}
void Game3ds_CameraLook(void *matrix)
{
    uint32_t now=game3ds_q12_clock(),dt=look_started?now-look_clock:136;
    look_clock=now;look_started=1;if(dt>273)dt=273;
    if(game3ds_camera_mode() || !Game3ds_CanPause() || !free_locomotion() ||
       g_SysWork.playerWork.extra.upperBodyState>PlayerUpperBodyState_WalkBackward) {look_yaw=look_pitch=0;return;}
    int scale=(const int[]){75,125,200,300,450}[game3ds_camera_sensitivity()];
    look_yaw=ease(look_yaw,axis(look_x)*228*scale/200,dt);
    look_pitch=ease(look_pitch,axis(look_y)*136*scale/200,dt);
    if(!look_yaw && !look_pitch)return;
    MATRIX rotation,result,*camera=matrix;
    SVECTOR offset={look_pitch/4096,look_yaw/4096,0,0};
    RotMatrix(&offset,&rotation);MulMatrix0(camera,&rotation,&result);
    memcpy(camera->m,result.m,sizeof(camera->m));
}

/* PC Pc_TpsCamera_Apply: same orbit, aim dolly, chest target and head-to-eye
 * collision trace. C-stick replaces the PC controller's right stick. */
VECTOR3 g_TpsCamPos, g_TpsCamFwd;
static s32 alt_distance=Q12(2.5f),alt_shoulder;
int Game3ds_AltCameraActive(void) {return alt_active;}
int Game3ds_FirstPersonHeadHidden(void)
{
    return alt_active && game3ds_camera_mode()==3 && g_GameWork.gameState==GameState_InGame;
}
void Game3ds_CameraReticle(void)
{
    static TILE dot[2][3];
    static DR_MODE blend[2];
    if(!alt_active || g_GameWork.gameState!=GameState_InGame ||
       g_SysWork.sysState!=SysState_Gameplay ||
       (g_SysWork.sysFlags&(SysFlag_CutsceneActive|SysFlag_DemoActive)) ||
       g_SysWork.cutsceneBorderState!=CutsceneBorderState_None ||
       !game_reticle_visible(game_reticle,g_SysWork.playerCombat.isAiming || g_Player_IsAiming))return;
    TILE *p=dot[g_ActiveBufferIdx];DR_MODE *mode=&blend[g_ActiveBufferIdx];
    for(unsigned i=0;i<3;i++) {setTile(&p[i]);setSemiTrans(&p[i],1);setRGB0(&p[i],255,255,255);}
    setXY0(&p[0],-1,-2);setWH(&p[0],2,1);
    setXY0(&p[1],-2,-1);setWH(&p[1],4,2);
    setXY0(&p[2],-1,1);setWH(&p[2],2,1);
    setcode(mode,0xe1);setlen(mode,1);mode->code[0]=0xe1000200;
    for(unsigned i=0;i<3;i++)AddPrim(&g_OtTags0[g_ActiveBufferIdx][4],&p[i]);
    AddPrim(&g_OtTags0[g_ActiveBufferIdx][4],mode);
}
void Game3ds_AltCameraApply(void)
{
    unsigned mode=game3ds_camera_mode();
    s_SubCharacter *p=&g_SysWork.playerWork.player;
    int scene=(g_SysWork.sysFlags&(SysFlag_CutsceneActive|SysFlag_DemoActive)) ||
        g_SysWork.cutsceneBorderState!=CutsceneBorderState_None ||
        ((vcWork.flags&(VC_USER_CAM_F|VC_USER_WATCH_F)) && g_Player_DisableControl &&
         g_SysWork.sysState!=SysState_ReadMessage);
    alt_active=0;
    if(!mode) {
        alt_seed=fps_ref_valid=0;fps_swing_pull=0;return;
    }
    /* A temporary script, dialogue, fade or menu owns the camera but is not
     * a new orbit. Preserve the player's pitch/yaw across ordinary room boundaries. */
    if(g_GameWork.gameState!=GameState_InGame || scene) {fps_ref_valid=0;fps_swing_pull=0;return;}
    if(game_camera_reseed(alt_seed,alt_last_mode,mode,alt_map,g_SavegamePtr->mapIdx,p->position.vx-alt_prev_x,p->position.vz-alt_prev_z)) {
        /* A cutscene can move the player while it owns the view. Follow
         * the new facing on return, but retain the chosen elevation. */
        if(!alt_seed || alt_last_mode!=mode || alt_map!=g_SavegamePtr->mapIdx)alt_pitch=0;
        alt_yaw=p->rotation.vy;alt_distance=Q12(2.5f);alt_shoulder=0;
        alt_previous_body_yaw=p->rotation.vy;
        alt_map=g_SavegamePtr->mapIdx;alt_last_mode=mode;alt_seed=1;
        fps_ref_valid=0;fps_swing_pull=0;yaw_fraction=pitch_fraction=0;
    }
    alt_prev_x=p->position.vx;alt_prev_z=p->position.vz;
    if(g_SysWork.sysState==SysState_Gameplay && !g_Player_DisableControl) {
        if(mode==3 && (game3ds_control_mode()==GAME_CONTROL_TANK ||
           (game3ds_control_mode()==GAME_CONTROL_HYBRID && (keys&0xf0))))
            alt_yaw=(alt_yaw+norm(p->rotation.vy-alt_previous_body_yaw))&4095;
        alt_previous_body_yaw=p->rotation.vy;
        unsigned sensitivity=(const unsigned[]){75,125,200,300,450}[game3ds_camera_sensitivity()];
        /* Keep sub-angle remainder so small deflections do not vanish at 60 FPS. */
        yaw_fraction+=game_camera_step(axis(look_x),40,g_DeltaTime,sensitivity);
        s32 yaw_step=(s32)(yaw_fraction/65536);
        yaw_fraction-=(s64)yaw_step*65536;
        alt_yaw=(alt_yaw+yaw_step)&4095;
        alt_pitch=game_camera_pitch_update(alt_pitch,&pitch_fraction,axis(look_y),g_DeltaTime,sensitivity,
                     mode==3?-Q12_ANGLE(82.0f):-Q12_ANGLE(40.0f),
                     mode==3? Q12_ANGLE(82.0f): Q12_ANGLE(50.0f));
        if(mode==3 && (game3ds_control_mode()==GAME_CONTROL_TANK ||
                       (game3ds_control_mode()==GAME_CONTROL_HYBRID && (keys&0xf0)))) {
            int relative=CLAMP(norm(alt_yaw-p->rotation.vy),-Q12_ANGLE(90.0f),Q12_ANGLE(90.0f));
            alt_yaw=(p->rotation.vy+relative)&4095;
        }
    }
    int aiming=g_SysWork.playerCombat.isAiming || g_Player_IsAiming;
    s32 target=aiming?Q12(1.3f):Q12(2.5f);
    alt_distance+=(target-alt_distance)>>3;
    /* PC default TPS moves over the right shoulder while aiming. */
    target=aiming?Q12(0.9f):(mode==2?Q12(0.55f):0);
    alt_shoulder+=(target-alt_shoulder)>>3;
    s32 sy=Math_Sin(alt_yaw),cy=Math_Cos(alt_yaw),sp=Math_Sin(alt_pitch),cp=Math_Cos(alt_pitch);
    s32 fx=(s32)((s64)sy*cp>>12),fy=-sp,fz=(s32)((s64)cy*cp>>12);
    VECTOR3 eye={p->position.vx-(s32)((s64)alt_distance*fx>>12),
                 p->position.vy-(s32)((s64)alt_distance*fy>>12)+Q12(-1.4f),
                 p->position.vz-(s32)((s64)alt_distance*fz>>12)};
    VECTOR3 at={eye.vx+(s32)((s64)Q12(25.0f)*fx>>12),
                p->position.vy+Q12(-0.85f)+(s32)((s64)Q12(25.0f)*fy>>12),
                eye.vz+(s32)((s64)Q12(25.0f)*fz>>12)};
    s32 ox=(s32)((s64)alt_shoulder*cy>>12),oz=(s32)((s64)alt_shoulder*-sy>>12);
    eye.vx+=ox;eye.vz+=oz;at.vx+=ox;at.vz+=oz;
    VECTOR3 pivot={p->position.vx,p->position.vy+Q12(-1.55f),p->position.vz};
    s_RayTrace trace;
    if(mode!=3 && Ray_TraceQuery(&trace,&pivot,&eye) && trace.hasHit) {
        s32 dx=eye.vx-pivot.vx,dy=eye.vy-pivot.vy,dz=eye.vz-pivot.vz;
        s32 ax=dx>>6,ay=dy>>6,az=dz>>6;
        s32 full=SquareRoot0(SQUARE(ax)+SQUARE(ay)+SQUARE(az))<<6;
        if(full>0 && trace.hitDistance<full) {
            s32 safe=MAX(trace.hitDistance-Q12(0.25f),Q12(0.35f));
            s32 frac=(s32)(((s64)safe<<12)/full);
            eye.vx=pivot.vx+(s32)((s64)dx*frac>>12);
            eye.vy=pivot.vy+(s32)((s64)dy*frac>>12);
            eye.vz=pivot.vz+(s32)((s64)dz*frac>>12);
            at.vy+=(s32)((s64)(pivot.vy-(p->position.vy+Q12(-0.85f)))*(4096-frac)>>12);
        }
    }
    if(mode==3) {
        /* PC eye baseline in body coordinates plus animated head sway. */
        s32 body_s=Math_Sin(p->rotation.vy),body_c=Math_Cos(p->rotation.vy);
        const MATRIX *head=&g_SysWork.playerBoneCoords[HarryBone_Head].workm;
        s64 hx=(s64)head->t[0]*16-p->position.vx;
        s64 hy=(s64)head->t[1]*16-p->position.vy;
        s64 hz=(s64)head->t[2]*16-p->position.vz;
        /* During room loads this matrix may still describe the previous room.
         * Never seed the running sway reference from that stale world position. */
        int valid=game_camera_head_valid(hx,hy,hz);
        VECTOR3 local={0,0,0};
        if(valid) {
            local.vx=(s32)((hx*body_c-hz*body_s)>>12);local.vy=(s32)hy;
            local.vz=(s32)((hx*body_s+hz*body_c)>>12);
        }
        if(!valid)fps_ref_valid=0;
        else if(!fps_ref_valid || ABS(local.vx-fps_head_ref.vx)>Q12(1.5f) ||
                ABS(local.vy-fps_head_ref.vy)>Q12(1.5f) || ABS(local.vz-fps_head_ref.vz)>Q12(1.5f)) {
            fps_head_ref=local;fps_ref_valid=1;
        } else {
            fps_head_ref.vx+=(local.vx-fps_head_ref.vx)>>8;
            fps_head_ref.vy+=(local.vy-fps_head_ref.vy)>>8;
            fps_head_ref.vz+=(local.vz-fps_head_ref.vz)>>8;
        }
        s32 lx=-29+(valid?CLAMP(local.vx-fps_head_ref.vx,-320,320):0);
        s32 ly=-6836+(valid?local.vy-fps_head_ref.vy:0);
        s32 lz=919+(valid?CLAMP(local.vz-fps_head_ref.vz,-400,400):0);
        eye.vx=p->position.vx+(s32)(((s64)lz*body_s+(s64)lx*body_c)>>12);
        eye.vy=p->position.vy+ly;
        eye.vz=p->position.vz+(s32)(((s64)lz*body_c-(s64)lx*body_s)>>12);

        /* PC melee clearance: ease backward when a hand or forearm nears the
         * eye and constrain that dolly against walls. */
        s32 pull_target=0;
        if(g_SysWork.playerCombat.weaponAttack!=NO_VALUE &&
           g_SysWork.playerCombat.weaponAttack<WEAPON_ATTACK(EquippedWeaponId_Handgun,AttackInputType_Tap)) {
            static const u8 arms[]={HarryBone_LeftForearm,HarryBone_LeftHand,HarryBone_RightForearm,HarryBone_RightHand};
            s32 nearest=0x7fffffff;
            for(unsigned i=0;i<4;i++) {
                const MATRIX *bone=&g_SysWork.playerBoneCoords[arms[i]].workm;
                s32 x=(Q8_TO_Q12(bone->t[0])-eye.vx)>>6;
                s32 y=(Q8_TO_Q12(bone->t[1])-eye.vy)>>6;
                s32 z=(Q8_TO_Q12(bone->t[2])-eye.vz)>>6;
                s32 distance=SquareRoot0(SQUARE(x)+SQUARE(y)+SQUARE(z))<<6;
                if(distance<nearest)nearest=distance;
            }
            if(nearest<Q12(0.55f)) {
                pull_target=Q12(0.55f)-nearest;
                pull_target=MIN(pull_target+(pull_target>>1),Q12(0.5f));
            }
        }
        s32 difference=pull_target-fps_swing_pull;
        fps_swing_pull+=TIMESTEP_SCALE_30_FPS(g_DeltaTime,difference>0?(difference>>1):(difference>>2));
        if(ABS(pull_target-fps_swing_pull)<24)fps_swing_pull=pull_target;

        if(fps_swing_pull>0) {
            s32 pull=fps_swing_pull,wall=Q12(0.15f);
            VECTOR3 back={eye.vx-(s32)((s64)(pull+wall)*fx>>12),
                          eye.vy-(s32)((s64)(pull+wall)*fy>>12),
                          eye.vz-(s32)((s64)(pull+wall)*fz>>12)};
            if(Ray_TraceQuery(&trace,&eye,&back) && trace.hasHit)pull=MIN(pull,MAX(0,trace.hitDistance-wall));
            eye.vx-=(s32)((s64)pull*fx>>12);eye.vy-=(s32)((s64)pull*fy>>12);eye.vz-=(s32)((s64)pull*fz>>12);
        }
        /* Trace from the body, even when the animated eye already went
         * through a wall. Extend by the near-plane margin before damping
         * the offset. This includes lateral sway and the melee pullback. */
        VECTOR3 center={p->position.vx,eye.vy,p->position.vz};
        s32 ex=eye.vx-center.vx,ez=eye.vz-center.vz;
        s32 span=Math_Vector2MagCalc(ex,ez);
        if(span>16) {
            VECTOR3 probe={eye.vx+ex*1920/span,eye.vy,eye.vz+ez*1920/span};
            if(Ray_TraceQuery(&trace,&center,&probe)) {
                s32 safe=game_eye_clearance(span,trace.hitDistance);
                eye.vx=center.vx+ex*safe/span;eye.vz=center.vz+ez*safe/span;
            }
        }
        at.vx=eye.vx+(s32)((s64)Q12(25.0f)*fx>>12);
        at.vy=eye.vy+(s32)((s64)Q12(25.0f)*fy>>12);
        at.vz=eye.vz+(s32)((s64)Q12(25.0f)*fz>>12);
    }
    g_TpsCamPos=eye;
    s32 dx=(at.vx-eye.vx)>>6,dy=(at.vy-eye.vy)>>6,dz=(at.vz-eye.vz)>>6;
    s32 mag=SquareRoot0(SQUARE(dx)+SQUARE(dy)+SQUARE(dz));
    if(mag) {g_TpsCamFwd.vx=(s32)(((s64)dx*4096)/mag);g_TpsCamFwd.vy=(s32)(((s64)dy*4096)/mag);g_TpsCamFwd.vz=(s32)(((s64)dz*4096)/mag);}
    Vw_SetLookAtMatrix(&eye,&at);vwSetViewInfo();alt_active=1;
}
