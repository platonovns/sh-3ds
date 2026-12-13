/* Persistent retail options; game saves and unlock/progress fields stay separate. */
#include "game.h"
#include "game3ds.h"
#include "bodyprog/bodyprog.h"
#include "bodyprog/savegame.h"
#include "psx_disc.h"
#include <stdio.h>
#include <string.h>

typedef struct { char magic[8]; s_OptionsConfig config; uint32_t crc; } OptionsFile;
static const char path[] = "sdmc:/3ds/silenthill/game_options.dat";
static const char temp[] = "sdmc:/3ds/silenthill/game_options.tmp";
static const char backup[] = "sdmc:/3ds/silenthill/game_options.bak";

static int valid_buttons(const s_ControllerConfig *buttons)
{
    u16 b[14]; memcpy(b,buttons,sizeof(b));
    for(unsigned i=0;i<14;i++) if(b[i]&0x00f6u) return 0;
    if(!b[0] || !b[1] || (b[0]&b[1]) || !b[3] || !b[4] || !b[11]) return 0;
    return 1;
}
#include "camera_profiles.inc"
static int valid(const s_OptionsConfig *c)
{
    return valid_buttons(&c->controllerConfig) && c->screenPositionX>=-11 && c->screenPositionX<=11 &&
        c->screenPositionY>=-8 && c->screenPositionY<=8 && c->soundType<=1 &&
        c->volumeBgm<=128 && c->volumeSe<=128 && c->brightness<=7 &&
        (c->vibrationEnabled==0 || c->vibrationEnabled==128) &&
        c->extraWeaponCtrl<=1 && (c->extraBloodColor==0 || c->extraBloodColor==2 ||
        c->extraBloodColor==5 || c->extraBloodColor==11) &&
        c->autoLoad>=0 && c->autoLoad<=1 && c->extraViewCtrl>=0 && c->extraViewCtrl<=1 &&
        c->extraViewMode>=0 && c->extraViewMode<=1 && c->extraRetreatTurn>=0 && c->extraRetreatTurn<=1 &&
        c->extraWalkRunCtrl>=0 && c->extraWalkRunCtrl<=1 && c->extraAutoAiming>=0 && c->extraAutoAiming<=1 &&
        c->extraBulletAdjust>=0 && c->extraBulletAdjust<=5;
}
static void apply(s_OptionsConfig *dst,const s_OptionsConfig *src)
{
    dst->controllerConfig=src->controllerConfig;
    dst->screenPositionX=src->screenPositionX; dst->screenPositionY=src->screenPositionY;
    dst->soundType=src->soundType; dst->volumeBgm=src->volumeBgm; dst->volumeSe=src->volumeSe;
    dst->vibrationEnabled=src->vibrationEnabled; dst->brightness=src->brightness;
    dst->extraWeaponCtrl=src->extraWeaponCtrl; dst->extraBloodColor=src->extraBloodColor;
    dst->autoLoad=src->autoLoad; dst->extraViewCtrl=src->extraViewCtrl;
    dst->extraViewMode=src->extraViewMode; dst->extraRetreatTurn=src->extraRetreatTurn;
    dst->extraWalkRunCtrl=src->extraWalkRunCtrl; dst->extraAutoAiming=src->extraAutoAiming;
    dst->extraBulletAdjust=src->extraBulletAdjust;
}
static int read_one(const char *name)
{
    OptionsFile file; FILE *f=fopen(name,"rb"); if(!f)return 0;
    size_t n=fread(&file,1,sizeof(file),f); int end=fgetc(f); fclose(f);
    if(n!=sizeof(file) || end!=EOF || memcmp(file.magic,"SHOPT01",8) ||
       file.crc!=PsxDisc_Crc32(0,&file.config,sizeof(file.config)) || !valid(&file.config)) return 0;
    apply(&g_GameWork.config,&file.config); Settings_ScreenAndVolUpdate(); return 1;
}
void Game3ds_OriginalOptionsLoad(void)
{
    if(!read_one(path))read_one(backup);
    load_controls();
}
void Game3ds_OriginalOptionsSave(void)
{
    OptionsFile file={0}; memcpy(file.magic,"SHOPT01",8); file.config=g_GameWork.config;
    if(!valid(&file.config)) {game3ds_recoverable("game options invalid",0);return;}
    if(!Game3ds_ProfileCommit(camera_mode))return;
    file.crc=PsxDisc_Crc32(0,&file.config,sizeof(file.config));
    FILE *f=fopen(temp,"wb"); if(!f){game3ds_recoverable("game options write",1);return;}
    int ok=fwrite(&file,1,sizeof(file),f)==sizeof(file); if(fclose(f))ok=0;
    if(!ok){game3ds_recoverable("game options write",2);return;}
    f=fopen(path,"rb");
    if(f) {
        fclose(f);
        FILE *old=fopen(backup,"rb"); if(old){fclose(old);if(remove(backup)){game3ds_recoverable("game options backup",1);return;}}
        if(rename(path,backup)){game3ds_recoverable("game options backup",2);return;}
    }
    if(rename(temp,path)){rename(backup,path);game3ds_recoverable("game options rename",1);}
}
