"""Host test of the actual 3DS gameplay gate, including legacy branches."""
from pathlib import Path
import subprocess
import tempfile

port = Path(__file__).resolve().parents[1]
src = (port.parent / "src/bodyprog/sys/game_main.c").read_text()
sdk = (port / "source/main_game.c").read_text()
start = src.index("const s32 effectiveMin=g_GameWork.gameState==GameState_InGame")
gate = src[start:src.index("\n#else", start)]
start = sdk.index("int game3ds_old_30_active(")
enabled = sdk[start:sdk.index("}", start)+1]

test = r"""
#include "game_timing.h"
#include <assert.h>
#include <stdio.h>
typedef uint32_t u32;
typedef int32_t s32;
enum { SyncMode_Count=-1, SyncMode_Wait=0, GameState_InGame=11, SysFlag_CutsceneActive=4 };
static struct { int gameState; } g_GameWork;
static struct { int sysFlags; } g_SysWork;
static int g_VBlanks,g_PrevVBlanks,g_IntervalVBlanks=3;
static int game3ds_is_new,room_config=10,fps_limit=30,fade;
static unsigned waits,reads,now,delay;
static int ScreenFade_IsNone(void) {return !fade;}
static unsigned game3ds_q12_clock(void){reads++;return now;}
static int game3ds_fps_limit(void){return fps_limit;}
static int VSync(int mode) {
    if(mode==SyncMode_Wait) {waits++;now+=delay;}
    return (int)((uint64_t)now*60/4096);
}
""" + enabled + "\nstatic void step(void) {\n" + gate + r"""
}
static void reset(int n) {
    waits=reads=0;g_VBlanks=n;g_PrevVBlanks=123;
}
int main(void) {
    for(int bits=1;bits<64;bits++) {
        game3ds_is_new=!!(bits&1);room_config=(bits&2)?8:10;
        fps_limit=(bits&4)?60:30;fade=!!(bits&8);
        g_GameWork.gameState=(bits&16)?12:11;g_SysWork.sysFlags=(bits&32)?4:0;
        int target=(bits&16)?3:60/fps_limit;
        for(int n=0;n<6;n++) {
            reset(n);step();
            int want=target>n?target-n:0;
            assert(!reads && (int)waits==want && g_VBlanks==n+want && g_PrevVBlanks==123+want);
        }
    }
    game3ds_is_new=0;room_config=10;fps_limit=30;fade=0;
    g_GameWork.gameState=11;g_SysWork.sysFlags=0;
    game3ds_is_new=1;fps_limit=0;
    for(int n=0;n<6;n++) {
        reset(n);step();assert(!reads && !waits && g_VBlanks==n && g_PrevVBlanks==123);
    }
    game3ds_is_new=0;fps_limit=30;
    now=0xffffffc0u;delay=0;
    reset(2);step();assert(!waits); // acquire first anchor
    now+=62;delay=68;reset(0);step(); // crossed Q12 wrap, one wake suffices
    assert(waits==1 && g_VBlanks==2 && g_PrevVBlanks==VSync(SyncMode_Count));
    now+=220;reset(3);step();assert(!waits && g_VBlanks==3);
    now+=12;delay=60;reset(0);step();assert(waits==2 && g_VBlanks==2);
    now+=1;delay=0;reset(0);step();assert(waits==3 && g_VBlanks==2);
    fade=1;reset(1);step();assert(waits==1 && !reads);
    fade=0;reset(0);step();assert(waits==2 && reads==1);
    puts("PASS Old 30 Hz, 378 legacy states, reset, overrun, frozen clock and wrap");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "pace"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2",
                    "-Iinclude", "-fsanitize=undefined", "-fno-sanitize-recover=all",
                    "-x", "c", "-", "-o", str(path)], cwd=port, input=test, text=True, check=True)
    subprocess.run([path], check=True)
