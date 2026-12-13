"""Differential test against the ordinary polygon path. Run from 3ds_port."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
gpu = (root / "source/game_gpu.c").read_text()
game = (root / "source/main_game.c").read_text()


def body(text, token):
    i = text.index(token)
    return text[i:text.index("\n}", i)+2] + "\n"


mock = r"""
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "render_3ds.h"
#include "game_screen.h"
#include "game_display.h"
#include "game_feedback.h"
enum {DRAW_LIMIT=64,VERTEX_LIMIT=384,GameState_InventoryScreen=5};
static unsigned draw_count,primitive_count,staged_vertices,page,game3ds_gpu_mask_bits;
static unsigned feedback_staged_color,game3ds_gpu_oversize_triangles,game3ds_gpu_culled_triangles;
static int update_state=11,offscreen_active,offscreen_margin,draw_origin_y,height=240;
static struct { int x,y; } offscreen_rect;
static struct {int ofs[2];struct {int w,h;} clip;} draw;
static GameDisplayPlan plan;
static int area[4];
static uint16_t primitive_sizes[DRAW_LIMIT];
static Render3dsVertex staging_vertices[VERTEX_LIMIT];
static void game3ds_gpu_clip(int *l,int *t,int *r,int *b)
{*l=area[0];*t=area[1];*r=area[2];*b=area[3];}
static void game3ds_gpu_sync(void){abort();}
static void game3ds_halt(int n,const char *s,unsigned arg){fprintf(stderr,"%d %s %u",n,s,arg);abort();}
"""
mock += game[game.index("static struct GameDraw {"):game.index("static uint16_t primitive_sizes")]
mock += body(game, "Render3dsVertex *old_polygon_span(")
mock += body(game, "void game3ds_gpu_rect(")
mock += body(gpu, "static void vertex(")
mock += '#include "old_polygon.inc"\n'
mock += """static void reference(const uint32_t *words,unsigned code,unsigned len)
{
    unsigned blend=0,kind=code&0xfc;
"""
mock += gpu[gpu.index("    float q[4][9]"):gpu.index("unsigned polygon=0;")+len("unsigned polygon=0;")]
mock += gpu[gpu.index("        polygon=1;"):gpu.index("        count=points==3?3:6;")] + "count=points==3?3:6;\n"
mock += gpu[gpu.index("    const unsigned order[] = {0,1,2,1,3,2};"):gpu.index("void DrawPrim(")]
mock += r"""
static uint32_t seed;
static uint32_t next(void) {seed=1664525*seed+1013904223;return seed;}
static void run(void (*emit)(const uint32_t *,unsigned,unsigned),unsigned id)
{
    plan.display=!!(id&4);
    height=plan.display?448:240;
    update_state=plan.display?GameState_InventoryScreen:11;
    seed=id;page=next()&511;draw_count=primitive_count=staged_vertices=0;
    game3ds_gpu_oversize_triangles=game3ds_gpu_culled_triangles=0;
    memset(draws,0,sizeof(draws));
    for(unsigned n=0;n<64;n++) {
        unsigned code=32+(n%32),points=3+!!(code&8),stride=1+!!(code&4)+!!(code&16);
        unsigned len=points*stride+!(code&16);
        uint32_t words[12];
        for(unsigned j=0;j<len;j++)words[j]=next();
        words[0]=(words[0]&0xffffff)|(code<<24);
        if(id%3)for(unsigned j=0;j<points;j++){
            unsigned x=next()>>23,y=next()>>24;
            words[1+j*stride]=((x-256)&2047)|((y-128)<<16);
        }
        if(!(n%8)){
            game3ds_gpu_mask_bits=next()>>30;
            area[0]=next()>>27;area[1]=next()>>27;
            area[2]=area[0]+(id%2?320:400);area[3]=area[1]+240;
            draw.clip.w=id%7?320:0;draw.clip.h=id%13?240:0;
            draw_origin_y=n&8?256:0;
            draw.ofs[0]=160;draw.ofs[1]=draw_origin_y+120;
            plan.x=(id%2)?0:40;plan.y=(int)(next()>>28)-8;
        }
        if(plan.display && code==0x2c && (id&8)) {
            words[1]=0;words[3]=24<<16;words[5]=12;words[7]=(24<<16)+12;
            words[2]=0x7fd30000;words[4]=0x100000;
        }
        emit(words,code,len);
    }
}
static void fast(const uint32_t *words,unsigned code,unsigned len)
{
    old_polygon(words,code,len,plan.display,NULL);
}
int main(void)
{
    // A folded PSX quad can survive as either triangle. Check both the
    // mixed-STP alpha and the mapping of SZ to shared vertices.
    const uint16_t z[]={100,200,300,400};
    uint32_t quad[]={0x2a000000,0,20,20<<16,(20<<16)+20};
    area[2]=400;area[3]=240;draw.clip.w=400;draw.clip.h=240;
    old_polygon(quad,0x2a,5,0,z);
    assert(staged_vertices==6);
    const int order[]={0,1,2,1,3,2};
    for(int k=0;k<6;k++)assert(staging_vertices[k].a==z[order[k]]+.25f);
    area[0]=21;
    old_polygon(quad,0x2a,5,0,NULL);
    assert(staged_vertices==6);
    old_polygon(quad,0x2a,5,0,z);
    assert(staged_vertices==12);
    quad[1]=0x400;
    old_polygon(quad,0x2a,5,0,z);
    assert(staged_vertices==15 && staging_vertices[12].a==200.25f &&
           staging_vertices[13].a==400.25f && staging_vertices[14].a==300.25f);
    for(unsigned i=1;i<=16384;i++){
        run(reference,i);
        unsigned p=page,d=draw_count,n=primitive_count,v=staged_vertices;
        unsigned big=game3ds_gpu_oversize_triangles,clip=game3ds_gpu_culled_triangles;
        struct GameDraw state[DRAW_LIMIT]; Render3dsVertex vertices[VERTEX_LIMIT];uint16_t sizes[DRAW_LIMIT];
        memcpy(state,draws,sizeof(state));memcpy(vertices,staging_vertices,sizeof(vertices));
        memcpy(sizes,primitive_sizes,sizeof(sizes));
        memset(staging_vertices,0xff,sizeof(staging_vertices));
        run(fast,i);
        assert(page==p && d==draw_count && n==primitive_count && v==staged_vertices);
        assert(big==game3ds_gpu_oversize_triangles && clip==game3ds_gpu_culled_triangles);
        assert(!memcmp(state,draws,d*sizeof(*state)) && !memcmp(sizes,primitive_sizes,n*sizeof(*sizes)));
        assert(!memcmp(vertices,staging_vertices,v*sizeof(*vertices)));
    }
    puts("PASS 1048576 polygons, all GP0 polygon codes, draw states, clipping, page and vertex bytes");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp) / "polygons"
    subprocess.run(["cc", "-O2", "-fwrapv", "-Wall", "-Werror", "-fno-sanitize-recover=all",
                    "-fsanitize=undefined,address", "-no-pie", "-Iinclude", "-Isource", "-x", "c",
                    "-", "-o", str(path)], cwd=root, input=mock, text=True, check=True)
    subprocess.run([path], check=True)
