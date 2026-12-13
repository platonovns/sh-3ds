"""Exercise the actual producer decision code with deterministic fake completions."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / "source/game_audio_ndsp.c").read_text()
producer = src[src.index("static void render_block("):src.index("static void audio_thread(")]
mock = r"""
#include <stdint.h>
#include <assert.h>
#include <stdio.h>
#define SYSCLOCK_ARM11 268111856u
#define BLOCK_FRAMES 512u
enum {IDLE,OFFER,CLAIMED,DONE};
static unsigned assistant=1, share=1, drawing=1, disabled, contention, starved;
static unsigned portion,job,remote,remote_frames,full_blocks,stretch,expired,slow,rendered;
static int16_t *target,pcm[1024];
static unsigned request,complete,delay,cursor,timeout,stale;
static uint64_t ticks;
static uint64_t svcGetSystemTick(void){return ticks;}
static void game_spu_render(int16_t *out,unsigned n) {
    assert(out==pcm+2*cursor && cursor+n<=512);
    cursor+=n; ticks+=100000;
}
static void LightEvent_Signal(unsigned *event) {
    assert(event==&request && job==OFFER);
    if(timeout || stale)return;
    game_spu_render(target,portion);
    ticks+=delay;job=DONE;
}
static int LightEvent_WaitTimeout(unsigned *event,unsigned ns) {
    assert(event==&complete && ns==2000000);
    if(stale==2){stale=1;return 0;} // last completion, new job still OFFER
    if(stale==1){stale=0;LightEvent_Signal(&request);}
    return timeout;
}
static void LightEvent_Wait(unsigned *event){assert(0);}
"""
checks = r"""
static void step(unsigned depth) {
    cursor=0;render_block(pcm,depth);assert(cursor==512);rendered+=512;
}
int main(void) {
    step(1); assert(!remote);
    for(unsigned i=1;i<=5;i++){
        delay=SYSCLOCK_ARM11/40;step(3);
        assert(disabled && slow==i);
        delay=0;unsigned n=remote;
        for(unsigned j=0;j<800;j++)step(2);
        assert(!disabled && remote==n);
        step(3);assert(remote==n+1 && portion==128);
    }
    for(unsigned j=0;j<31;j++)step(3);
    step(3);assert(portion>=256);
    unsigned accepted=remote;
    stale=2;step(3);assert(!stale && remote==accepted+1 && !expired);
    timeout=1;step(3);assert(disabled && expired==1);
    timeout=0;
    for(unsigned j=0;j<43;j++)step(3);
    assert(!disabled && portion==128);
    unsigned n=remote;
    share=0;step(3);assert(remote==n);
    puts("PASS repeated slow jobs, shallow queue, timeout recovery and contiguous stereo blocks");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "producer"
    subprocess.run(["cc", "-std=c11", "-Wall", "-Werror", "-O2", "-x", "c", "-", "-o", exe],
                   input=mock+producer+checks, text=True, check=True)
    subprocess.run([exe], check=True)
