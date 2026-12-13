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
    assert(!(map_shortcuts(KEY_SELECT|KEY_DLEFT)&(KEY_SELECT|KEY_DLEFT)));
    assert(!game_map_enabled && saves==1);
    assert(!(map_shortcuts(0)&KEY_SELECT));
    assert(!(map_shortcuts(KEY_SELECT)&KEY_SELECT));
    assert(map_shortcuts(0)&KEY_SELECT); /* original map remains available with Map Off */
    assert(!(map_shortcuts(KEY_SELECT|KEY_DLEFT)&KEY_DLEFT));
    assert(game_map_enabled && saves==2);
    assert(!(map_shortcuts(0)&KEY_SELECT));
    game3ds_is_new=0;
    assert(!map_shortcuts(KEY_START));
    assert(map_shortcuts(0)==KEY_START);
    assert(!map_shortcuts(KEY_SELECT));
    assert(map_shortcuts(0)==KEY_SELECT);
    assert(map_shortcuts(KEY_SELECT|KEY_DLEFT)==KEY_DLEFT && game_map_enabled);
    assert(map_shortcuts(0)==KEY_SELECT);
    assert(!map_shortcuts(KEY_START));
    assert(!map_shortcuts(KEY_START|KEY_DLEFT) && !game_map_enabled);
    assert(!map_shortcuts(KEY_DLEFT) && !map_shortcuts(0));
    assert(!map_shortcuts(KEY_START|KEY_DLEFT) && game_map_enabled);
    assert(!map_shortcuts(KEY_START) && !map_shortcuts(0));
    assert(!map_shortcuts(KEY_START));
    assert(map_shortcuts(KEY_START|KEY_SELECT)==(KEY_START|KEY_SELECT));
    map_shortcuts(0);
    assert(!map_shortcuts(KEY_SELECT));
    assert(!map_shortcuts(KEY_START));
    assert(map_shortcuts(0)==KEY_START);
    assert(!map_shortcuts(KEY_START));
    gameplay=0;
    assert(!map_shortcuts(KEY_START) && !map_shortcuts(0));
    assert(map_shortcuts(KEY_START)==KEY_START);
    gameplay=1;
    assert(map_shortcuts(KEY_START)==KEY_START && !map_shortcuts(0));
    game3ds_is_new=1;
    assert(map_shortcuts(KEY_START)==KEY_START && !map_shortcuts(0));
    puts("PASS: plain SELECT opens manual map with Map Off; shortcut is consumed");
}
"""
with tempfile.TemporaryDirectory(prefix='sh-manual-map-') as name:
    root=Path(name);(root/'test.c').write_text(driver)
    subprocess.run(['gcc','-I',str(port/'include'),'-std=c11','-Wall','-Wextra','-Werror',str(root/'test.c'),
                    '-o',str(root/'test')],check=True)
    subprocess.run([str(root/'test')],check=True)
