/* Only input preferences follow the camera. Never copy progression or display
 * settings when the active camera changes. */
typedef struct {
    s_ControllerConfig buttons;
    uint8_t movement, sensitivity, run, invert;
    uint8_t weapon, view, view_mode, retreat, walk_run, auto_aim;
} CameraProfile;
typedef struct {
    uint32_t selected;
    CameraProfile profiles[4];
} CameraBank;
typedef struct { char magic[8]; CameraBank bank; uint32_t crc; } CameraFile;
static CameraBank cameras;
static int profiles_ready, recovered;
#define CAMERA_DIR "sdmc:/3ds/silenthill/controls."
extern _Bool game3ds_is_new;
extern unsigned control_mode, camera_mode, camera_sensitivity, run_mode, camera_invert;
void Game3ds_ControlsReset(void);

static void capture_controls(CameraProfile *p)
{
    const s_OptionsConfig *c=&g_GameWork.config;
    *p=(CameraProfile){c->controllerConfig,control_mode,camera_sensitivity,run_mode,camera_invert,
        c->extraWeaponCtrl,c->extraViewCtrl,c->extraViewMode,c->extraRetreatTurn,
        c->extraWalkRunCtrl,c->extraAutoAiming};
}
static void restore_controls(void)
{
    const CameraProfile *p=&cameras.profiles[camera_mode];
    s_OptionsConfig *c=&g_GameWork.config;
    c->controllerConfig=p->buttons;
    control_mode=p->movement;
    camera_sensitivity=p->sensitivity;
    run_mode=p->run;
    camera_invert=p->invert;
    c->extraWeaponCtrl=p->weapon;
    c->extraViewCtrl=p->view;
    c->extraViewMode=p->view_mode;
    c->extraRetreatTurn=p->retreat;
    c->extraWalkRunCtrl=p->walk_run;
    c->extraAutoAiming=p->auto_aim;
    Game3ds_ControlsReset();
}
static int profile_valid(const CameraProfile *p)
{
    return valid_buttons(&p->buttons) && p->movement<3 && p->sensitivity<5 &&
        p->run<4 && p->invert<4 && p->weapon<2 && p->view<2 && p->view_mode<2 &&
        p->retreat<2 && p->walk_run<2 && p->auto_aim<2;
}
static int read_profiles(const char *name)
{
    CameraFile file;
    FILE *f=fopen(name,"rb");
    if(!f)return 0;
    int ok=fread(&file,sizeof(file),1,f)==1 && fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if(!ok || memcmp(file.magic,"SHCAM03",8) || file.bank.selected>3 ||
       PsxDisc_Crc32(0,&file.bank,sizeof(file.bank))!=file.crc)return 0;
    for(unsigned i=0;i<4;i++)if(!profile_valid(&file.bank.profiles[i]))return 0;
    cameras=file.bank;
    return 1;
}
static void load_controls(void)
{
    if(!profiles_ready) {
        if(!read_profiles(CAMERA_DIR "dat")) {
            recovered=read_profiles(CAMERA_DIR "bak");
            if(!recovered) {
                cameras.selected=camera_mode;
                for(unsigned i=0;i<4;i++)capture_controls(&cameras.profiles[i]);
            }
        }
        profiles_ready=1;
    }
    camera_mode=game3ds_is_new?cameras.selected:0;
    restore_controls();
}
static int write_profiles(const CameraBank *bank)
{
    CameraFile file={"SHCAM03",*bank,0};
    file.crc=PsxDisc_Crc32(0,bank,sizeof(*bank));
    FILE *f=fopen(CAMERA_DIR "tmp","wb");
    if(!f)return 0;
    int ok=fwrite(&file,sizeof(file),1,f)==1;
    if(fclose(f) || !ok)return 0;
    f=fopen(CAMERA_DIR "dat","rb");
    if(f) {
        fclose(f);
        if(recovered) {
            if(remove(CAMERA_DIR "dat"))return 0;
        } else {
            remove(CAMERA_DIR "bak");
            if(rename(CAMERA_DIR "dat",CAMERA_DIR "bak"))return 0;
        }
    }
    if(rename(CAMERA_DIR "tmp",CAMERA_DIR "dat"))return 0;
    recovered=0;
    return 1;
}
int Game3ds_ProfileCommit(unsigned next)
{
    if(!profiles_ready || next>=4 || (next && !game3ds_is_new))return 0;
    CameraBank updated=cameras;
    capture_controls(&updated.profiles[camera_mode]);
    if(game3ds_is_new)updated.selected=next;
    if(!profile_valid(&updated.profiles[camera_mode]) || !write_profiles(&updated)) {
        game3ds_recoverable("control profile",next);
        return 0;
    }
    cameras=updated;
    if(camera_mode!=next) {
        camera_mode=next;
        restore_controls();
    }
    return 1;
}
