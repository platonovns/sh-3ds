"""Run the production backlight and option code with mock libctru services."""
from pathlib import Path
import subprocess
import tempfile

port = Path(__file__).resolve().parents[1]
src = (port / "source/main_game.c").read_text()


def section(start, end):
    i = src.index(start)
    return src[i:src.index(end, i)]


mock = r"""
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include "game_lower_policy.h"
typedef int Result, aptHookCookie, APT_HookType;
typedef uint8_t u8;
typedef uint32_t u32;
enum { CFG_MODEL_3DS, CFG_MODEL_3DSXL, CFG_MODEL_N3DS, CFG_MODEL_2DS,
       CFG_MODEL_N3DSXL, CFG_MODEL_N2DSXL };
enum { APTHOOK_ONSUSPEND, APTHOOK_ONSLEEP, APTHOOK_ONEXIT,
       APTHOOK_ONWAKEUP, APTHOOK_ONRESTORE };
#define R_FAILED(rc) ((rc)<0)
#define R_SUCCEEDED(rc) ((rc)>=0)
#define SYSCLOCK_ARM11 32000
#define GSPLCD_SCREEN_BOTTOM 2
int model, closed, calls, off, on, hardware_suspended, hp_led_resume, hp_led_bucket;
int game3ds_is_new, game_map_enabled=1, game_ammo_display=2;
int cfguInit(void){return model==-1?-1:0;}
int CFGU_GetSystemModel(u8 *value){*value=model<0?0:model;return model==-2?-1:0;}
void cfguExit(void){closed++;}
int hardware_foreground(void){return !hardware_suspended;}
int gspLcdInit(void){calls++;return 0;}
void gspLcdExit(void){}
int GSPLCD_GetBrightness(int screen,u32 *value){*value=96;return 0;}
int GSPLCD_SetBrightnessRaw(int screen,u32 value){return 0;}
int GSPLCD_PowerOnBacklight(int screen){on++;return 0;}
int GSPLCD_PowerOffBacklight(int screen){off++;return 0;}
void hp_led_set(int bucket){hp_led_resume=0;}
void game3ds_recoverable(const char *msg,int code){abort();}
uint64_t svcGetSystemTick(void){static uint64_t t;return t+=2000;}
int Game3ds_IsPal(void){return 0;}
"""
code = mock + section("static unsigned lower_auto=", "#if defined(SH_3DS_FMV)")
code += section("unsigned game3ds_option_list(", "void game3ds_native_option_format(")
code += """
int main(int argc,char **argv){
    model=atoi(argv[1]);
    game3ds_is_new=model==2 || model==4 || model==5;
    int independent=model>=0 && model<=5 && model!=3;
"""
code += section("lower_lcd_ready=lower_lcd_independent();", "aptHook(")
code += """
    assert(closed==(model!=-1));
    assert(lower_lcd_ready==independent);
    unsigned items[19], count=game3ds_option_list(items), found=0;
    for(unsigned i=0;i<count;i++)found+=items[i]==9;
    assert(found==independent);
    for(int i=0;i<32;i++)game3ds_lower_backlight_observe(7,0,0,0,0);
    assert(off==independent);
    lower_apt_hook(APTHOOK_ONSUSPEND,NULL);
    assert(on==independent);
    lower_apt_hook(APTHOOK_ONRESTORE,NULL);
    game3ds_lower_backlight_tick();
    assert(off==2*independent);
    lower_backlight(1);
    lower_auto=0;game_map_enabled=0;
    for(int i=0;i<32;i++)game3ds_lower_backlight_observe(11,0,0,0,0);
    assert(off==3*independent);
    lower_apt_hook(APTHOOK_ONSLEEP,NULL);
    lower_apt_hook(APTHOOK_ONWAKEUP,NULL);
    game3ds_lower_backlight_tick();
    assert(!hp_led_resume);
    assert((calls>0)==independent);
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "lower_model"
    subprocess.run(["cc", "-std=c11", "-I", port / "include", "-x", "c", "-",
                    "-o", exe], input=code, text=True, check=True)
    for model in (-2, -1, 0, 1, 2, 3, 4, 5, 255):
        subprocess.run([exe, str(model)], check=True)
print("PASS: six models, unknown model, CFG failures, HOME, sleep and Map/HUD off")
