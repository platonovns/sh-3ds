"""Exercise the production settings parser and migration in a temporary directory."""
import subprocess
import tempfile
from pathlib import Path

port = Path(__file__).resolve().parents[1]
source = (port / 'source/main_game.c').read_text()
settings = source[source.index('static unsigned fps_limit='):source.index('void Game3ds_FpsLimit(')]
opts = (port / 'source/game_original_options.c').read_text()
buttons = opts[opts.index('static int valid_buttons'):opts.index('#include "camera_profiles.inc"')]
driver = r'''
#include <stdio.h>
#include <stdint.h>
#include <errno.h>
#include <string.h>
#include <assert.h>
#include "game_modern_controls.h"
_Bool game3ds_is_new=1;
typedef uint16_t u16;
typedef struct { u16 key[14]; } s_ControllerConfig;
typedef struct {
    s_ControllerConfig controllerConfig;
    unsigned extraWeaponCtrl,extraViewCtrl,extraViewMode,extraRetreatTurn,
             extraWalkRunCtrl,extraAutoAiming,brightness;
} s_OptionsConfig;
static struct { s_OptionsConfig config; } g_GameWork;
void Game3ds_ControlsReset(void) {}
uint32_t PsxDisc_Crc32(uint32_t,const void *,uint32_t);
unsigned game_hp_indicator=1,game_ammo_display=1,game_map_enabled=1;
static unsigned lower_auto=1;
static unsigned initial_card;
static void game_card_set_initial(unsigned card) {initial_card=card;}
static void game3ds_recoverable(const char *op,int detail) {(void)op;(void)detail;}
''' + settings + buttons + r'''
#include "camera_profiles.inc"
int main(void) {
    const char *p="sdmc:/3ds/silenthill/native_settings.cfg";
    const char *cp="sdmc:/3ds/silenthill/camera.cfg";
    FILE *legacy=fopen(cp,"wb");assert(legacy);fputs("SHCAM1\nmode=2\n",legacy);fclose(legacy);
    camera_mode=0;camera_sensitivity=2;run_mode=0;camera_settings_load();
    assert(camera_mode==2 && camera_sensitivity==2 && run_mode==0);
    legacy=fopen(cp,"wb");assert(legacy);
    fputs("SHCAM2\nmode=3\nsensitivity=4\nrun=2\n",legacy);fclose(legacy);
    camera_settings_load();
    assert(camera_mode==3 && camera_sensitivity==4 && run_mode==2);
    s_OptionsConfig *config=&g_GameWork.config;
    config->controllerConfig=(s_ControllerConfig){{8,256,0,512,1024,0,0,0,0,0,0,2048}};
    load_controls();
    for(unsigned i=0;i<4;i++){
        assert(Game3ds_ProfileCommit(i));
        assert(camera_mode==i && camera_sensitivity==4 && run_mode==2);
        config->controllerConfig.key[3]=256u<<i;
        config->extraViewCtrl=i&1;
        config->extraAutoAiming=i>>1;
        camera_sensitivity=i;run_mode=3-i;control_mode=i%3;camera_invert=i;
        assert(Game3ds_ProfileCommit(i));
    }
    config->brightness=7;
    profiles_ready=0;camera_mode=0;load_controls();
    assert(camera_mode==3);
    for(unsigned i=0;i<4;i++){
        assert(Game3ds_ProfileCommit(i));
        assert(config->controllerConfig.key[3]==(256u<<i));
        assert(camera_sensitivity==i && run_mode==3-i && control_mode==i%3);
        assert(camera_invert==i && config->brightness==7);
        assert(config->extraViewCtrl==(i&1) && config->extraAutoAiming==(i>>1));
    }
    game3ds_is_new=0;profiles_ready=0;load_controls();
    assert(camera_mode==0 && !Game3ds_ProfileCommit(1));
    assert(Game3ds_ProfileCommit(0));
    game3ds_is_new=1;profiles_ready=0;load_controls();
    assert(camera_mode==3);
    FILE *bad=fopen(CAMERA_DIR "dat","r+b");assert(bad);
    fseek(bad,30,SEEK_SET);int ch=fgetc(bad);fseek(bad,30,SEEK_SET);fputc(ch^1,bad);fclose(bad);
    profiles_ready=0;load_controls();assert(recovered && camera_mode==3);
    assert(Game3ds_ProfileCommit(2));
    profiles_ready=0;load_controls();assert(!recovered && camera_mode==2);
    puts("PASS: SHCAM1/2 migration, four profiles, Old lock, backup after corruption");
    settings_save();assert(!settings_error);
    FILE *first=fopen(p,"rb");assert(first);fclose(first);
    FILE *f=fopen(p,"wb");assert(f);
    fputs("SH3DS4\nmode=2\nfps=60\noverlay=3\nstyle=2\ncursor=1\nbrightness=3\nlower=1\ncard=8\nhp=2\nammo=3\ninvert=1\nhud_invert=1\n",f);fclose(f);
    settings_load();
    assert(control_mode==2 && fps_limit==60 && game_lower_brightness==6 && initial_card==8);
    assert(game_hp_indicator==2 && game_ammo_display==2 && game_map_enabled==1);
    for(unsigned old=0;old<4;old++) {
        f=fopen(p,"wb");assert(f);
        fprintf(f,"SH3DS8\nmode=0\nfps=30\noverlay=0\nstyle=0\nbrightness=10\ncard=1\nhp=2\nammo=%u\nauto_lcd=1\nmap_invert=1\n",old);fclose(f);
        game_map_enabled=0;settings_load();
        assert(game_map_enabled==1 && game_map_invert==1);
        assert(game_ammo_display==(old==3?2:old==2?0:old));
    }
    for(unsigned old=0;old<3;old++) {
        f=fopen(p,"wb");assert(f);
        fprintf(f,"SH3DS10\nmode=2\nfps=60\noverlay=1\nstyle=2\nbrightness=7\ncard=3\nhp=2\nammo=1\nauto_lcd=0\nmap_invert=1\nmap_enabled=0\nculling=%u\n",old);fclose(f);
        settings_load();
        assert(control_mode==2 && fps_limit==60 && game_overlay_mode==1 && game_text_style==2);
        assert(game_lower_brightness==7 && game_card_number==3 && game_hp_indicator==2 && game_ammo_display==1);
        assert(lower_auto==0 && game_map_invert==1 && game_map_enabled==0);
    }
    f=fopen(p,"wb");assert(f);
    fputs("SH3DS11\nmode=2\nfps=30\noverlay=1\nstyle=2\nbrightness=7\ncard=3\nhp=2\nammo=1\nauto_lcd=0\nmap_invert=1\nmap_enabled=0\nsubtitles=0\n",f);fclose(f);
    settings_load();
    assert(!game_subtitles && game_text[0].depth==TEXT_SCREEN && !game_text[1].outline && !game_text[0].frame);
    f=fopen(p,"wb");assert(f);
    fputs("SH3DS12\nmode=2\nfps=30\noverlay=1\nstyle=2\nbrightness=7\ncard=3\nhp=2\nammo=1\nauto_lcd=0\nmap_invert=1\nmap_enabled=0\nsubtitles=0\ntext=2,1,0\ntext=3,0,1\n",f);fclose(f);
    game_reticle=2;settings_load();assert(!game_reticle && game_text[1].depth==3);
    game_text[0]=(TextOptions){0,1,2};
    game_text[1]=(TextOptions){8,2,1};
    game_reticle=1;game_subtitles=0;game_lower_brightness=1;game_map_invert=1;game_map_enabled=0;game_ammo_display=2;settings_save();assert(!settings_error);
    memset(game_text,0,sizeof(game_text));
    game_reticle=0;game_subtitles=1;game_lower_brightness=10;game_map_invert=0;game_map_enabled=1;game_ammo_display=0;
    settings_load();assert(game_reticle==1 && !game_subtitles && game_lower_brightness==1 && game_map_invert==1 && game_map_enabled==0 && game_ammo_display==2);
    f=fopen(p,"rb");assert(f);char b[512];size_t n=fread(b,1,sizeof(b)-1,f);fclose(f);b[n]=0;
    assert(game_text[0].depth==0 && game_text[0].outline==1 && game_text[0].frame==2);
    assert(game_text[1].depth==8 && game_text[1].outline==2 && game_text[1].frame==1);
    assert(text_shift(3,1)==0 && text_shift(0,1)==-3 && text_shift(8,1)==5);
    assert(text_shift(8,.5f)-text_shift(8,-.5f)==5);
    assert(strstr(b,"reticle=1\n") && strstr(b,"SH3DS13\n") && !strstr(b,"cursor=") && !strstr(b,"lower=") && strstr(b,"map_invert=1\n") && strstr(b,"map_enabled=0\n"));
    puts("PASS: legacy settings migration and 10% brightness persistence");
}
'''
with tempfile.TemporaryDirectory(prefix='sh-polish-settings-') as name:
    root = Path(name)
    (root / 'sdmc:/3ds/silenthill').mkdir(parents=True)
    c = root / 'settings.c'
    c.write_text(driver)
    binary = root / 'settings'
    subprocess.run(['gcc', '-std=gnu11', '-Wall', '-Wextra', '-I' + str(port / 'include'),
                    '-I' + str(port / 'source'), str(c), str(port / 'source/psx_disc.c'), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], cwd=root, check=True)
