"""Host checks for flare write dependencies and GPU queue waits."""
from pathlib import Path
import tempfile,subprocess
root=Path(__file__).resolve().parents[1]
game=(root/'source/main_game.c').read_text()
render=(root/'source/render_3ds.c').read_text()
def body(src,start):
    a=src.index(start)
    return src[a:src.index('\n}',a)+2]+'\n'
program=r"""
#include <stdint.h>
#include <stdlib.h>
#include <stdbool.h>
#include <stdio.h>
#include <assert.h>
#include <string.h>
#include "render_3ds.h"
#include "texture_layout.h"
#include "game_texture_cache.h"

static unsigned draw_count=1,game_state=11,defer_present=1,old_room_feedback=1,vram_target_active;
static GameTextureCache cache;
static struct GameDraw {unsigned page,clut,textured,first,primitives,first_primitive;} draws[2];
static unsigned primitive_sizes[]={3,3};
static Render3dsVertex staging_vertices[6],room_vbo[8];
static struct {unsigned base,next;} room_list[]={{4,1},{0,0}};
static unsigned notices;
static void Game3ds_FeedbackInvalidate(unsigned x,unsigned y,unsigned w,unsigned h) {
    assert((x==784 || x==792) && y==112 && w==8 && h==8); ++notices;
}
static void old_feedback_barrier(unsigned v){assert(v==2);}
static void game_texture_invalidate_stub(GameTextureCache *c,PsxRect r){assert(c==&cache && r.y==112);}
#define game_texture_invalidate game_texture_invalidate_stub
"""
program+=body(game,"static void include_uv(")+body(game,"int game3ds_flare_write(")
program+=r"""
#define SH_3DS_GAME 1
#define GX_CMDLIST_FLUSH 1
#define game_prof_enabled 0
#define game_prof_add(a,b) ((void)0)
static unsigned queue_outstanding=1,queue_fences,queue_avoided,fail,attempts;
static struct {
    bool active,in_frame,pending_draw;
    struct {unsigned idle_calls,idle_ticks,gpu_queue_ms;bool timing_valid;} stats;
} renderer;
static unsigned svcGetSystemTick(void){static unsigned t;return ++t;}
static bool C3D_FrameBegin(int unused){++attempts;return !fail;}
static unsigned C3D_GetDrawingTime(void){return 3;}
static void C3D_FrameEnd(int flags){assert(flags==GX_CMDLIST_FLUSH);}
"""
program+=body(render,"static void wait_idle(void)")
program+=r"""
static void place(Render3dsVertex *p,unsigned n,unsigned x,unsigned y) {
    for(unsigned i=0;i<n;i++){p[i].u=(x+.5f)/256;p[i].v=1-(y+.5f)/256;}
}
int main(void) {
    unsigned tests=0;
    for(unsigned mode=0;mode<3;mode++)for(unsigned side=0;side<2;side++)
    for(unsigned dest=784;dest<=792;dest+=8)for(unsigned kind=1;kind<=2;kind++) {
        const unsigned page=(mode<<7)|(side<<4)|12;
        draws[0]=(struct GameDraw){.page=page,.textured=kind,.primitives=2};
        place(room_vbo,8,0,0);place(staging_vertices,6,0,0);
        for(unsigned x=0;x<256;x++)for(unsigned y=109;y<123;y++) {
            if(kind==1)place(staging_vertices+3,3,x,y);
            else place(room_vbo,4,x,y);
            unsigned word=768+(x>>(2-mode)),before=notices;
            unsigned ok=game3ds_flare_write(dest);
            if(!side && word>=dest && word<dest+8 && y>=112 && y<120)assert(!ok);
            assert(notices==before+ok);
            ++tests;
        }
        draws[0].page=(mode<<7)|5;
        draws[0].clut=(112<<6)|49;
        assert(game3ds_flare_write(dest)==(mode==2));
        draws[0].clut=0;assert(game3ds_flare_write(dest));
    }
    game_state=12;assert(!game3ds_flare_write(784));game_state=11;
    vram_target_active=1;assert(!game3ds_flare_write(784));vram_target_active=0;
    assert(!game3ds_flare_write(800));
    printf("PASS %u flare samples, CLUT, state, offscreen and linked geometry\n",tests);
    renderer.active=renderer.pending_draw=true;
    wait_idle(); wait_idle();
    assert(attempts==1 && queue_fences==1 && queue_avoided==1);
    assert(renderer.stats.timing_valid && !renderer.pending_draw);
    fail=queue_outstanding=1; wait_idle();
    assert(queue_outstanding && attempts==2 && queue_fences==1);
    fail=0; wait_idle();
    assert(!queue_outstanding && attempts==3 && queue_fences==2);
    old_room_feedback=0; wait_idle(); wait_idle();
    assert(attempts==5 && queue_fences==4);
    puts("PASS pending work, redundant wait, failed begin, retry and legacy mode");
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'check'
    subprocess.run(['cc','-std=c11','-O2','-Wall','-Werror','-fsanitize=address,undefined',
                    '-I'+str(root/'include'),'-x','c','-','-o',exe],input=program,text=True,check=True)
    subprocess.run([exe],check=True)
