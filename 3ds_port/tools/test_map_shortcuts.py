"""Exercise the production shortcut handler with mock HID input."""
from pathlib import Path
import tempfile,subprocess
port=Path(__file__).resolve().parents[1]
source=(port/'source/main_game.c').read_text()
block=source[source.index('static unsigned map_shortcuts('):source.index('uint32_t game3ds_read_pad(void)\n{')]
driver=r"""#include <assert.h>
#include <stdio.h>
#define KEY_SELECT 1u
#define KEY_START 2u
#define KEY_DUP 4u
#define KEY_DDOWN 8u
#define KEY_DRIGHT 16u
#define KEY_DLEFT 32u
static unsigned game_lower_brightness=10,game_map_invert,game_map_enabled=1,saves;
static unsigned game3ds_is_new=1,gameplay=1;
static int Game3ds_CanPause(void){return gameplay;}
static int Game3ds_CanOpenPause(void){return gameplay;}
static void settings_save(void){saves++;}
#include "game_pad.h"
"""+block+r"""int main(void) {
    for(unsigned is_new=0;is_new<2;is_new++) {
    game3ds_is_new=is_new;
    unsigned mod=is_new?KEY_SELECT:KEY_START;
    game_lower_brightness=10;game_map_invert=0;game_map_enabled=1;saves=0;
    assert(!(map_shortcuts(mod|KEY_DRIGHT)&KEY_DRIGHT));assert(game_map_invert==1 && saves==1);
    map_shortcuts(mod|KEY_DRIGHT);assert(game_map_invert==1 && saves==1);
    map_shortcuts(mod);map_shortcuts(mod|KEY_DRIGHT);assert(game_map_invert==0 && saves==2);
    map_shortcuts(0);map_shortcuts(mod|KEY_DUP);assert(game_lower_brightness==10 && saves==2);
    for(int i=0;i<12;i++){map_shortcuts(0);map_shortcuts(mod|KEY_DDOWN);}
    assert(game_lower_brightness==1 && saves==11);
    map_shortcuts(0);map_shortcuts(mod|KEY_DUP);assert(game_lower_brightness==2 && saves==12);
    map_shortcuts(0);assert(!(map_shortcuts(mod|KEY_DLEFT)&KEY_DLEFT));assert(saves==13 && !game_map_enabled);
    map_shortcuts(mod|KEY_DLEFT);assert(saves==13 && !game_map_enabled);
    map_shortcuts(mod);map_shortcuts(mod|KEY_DLEFT);assert(saves==14 && game_map_enabled);
    assert(!map_shortcuts(0));
    }
    const unsigned r=1u<<8,zr=1u<<15,y=1u<<11;
    assert(game_pad_buttons(game_pad_profile(r,0,1))==(1u<<9));
    assert(game_pad_profile(r|y,0,1)==(zr|y));
    assert(game_pad_profile(r,1,1)==r && game_pad_profile(r,0,0)==r);
    puts("PASS: R aim, model-specific map modifier + LEFT map, RIGHT invert, UP/DOWN brightness and held-key debouncing");
}
"""
with tempfile.TemporaryDirectory(prefix='sh-map-chord-') as name:
    root=Path(name); c=root/'chord.c'; binary=root/'chord';c.write_text(driver)
    subprocess.run(['gcc','-I',str(port/'include'),'-std=c11','-Wall','-Wextra','-Werror',str(c),'-o',str(binary)],check=True)
    subprocess.run([str(binary)],check=True)
