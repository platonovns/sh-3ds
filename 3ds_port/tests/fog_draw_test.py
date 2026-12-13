"""Trace production PICA submission order using deterministic host stand-ins."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / "source/room_render.inc").read_text()
draw = src[src.index("int room_render_draw("):src.index("void room_render_end(")]
mock = r"""
#include <assert.h>
#include <stdio.h>
#include "room_native.h"
#define GPU_VERTEX_SHADER 0
static unsigned room_location=13,room_start,room_length=24;
static struct {unsigned psx_mask;} renderer;
unsigned room_depth=1;
static int shader;
static unsigned calls;
static struct {unsigned first,count,mask,blend;int shader,tex;} logbook[10];
float room_params[ROOM_REGS][4];
RoomStats room_stats;
static Render3dsVertex vertices[16];
Render3dsVertex *room_vbo=vertices;
struct Render3dsTexture {unsigned coverage;};
static unsigned texture_coverage(const Render3dsTexture *t){return t->coverage;}
static void room_bind(unsigned n){assert(n==1);}
static void C3D_FVUnifSet(unsigned stage,unsigned loc,float x,float y,float z,float mode){
    assert(stage==0 && loc==room_location+8);
    assert(x==room_params[8][0] && y==room_params[8][1] && z==room_params[8][2]);
    shader=mode;
}
void render3ds_set_psx_mask(unsigned bits){renderer.psx_mask=bits;}
bool render3ds_draw_psx_triangles(const Render3dsVertex *v,size_t n,Render3dsTexture *t,unsigned blend) {
    assert(v==vertices && calls<10);
    logbook[calls++]=(typeof(logbook[0])){room_start,n,renderer.psx_mask,blend,shader,t!=NULL};
    return true;
}
"""
check = r"""
int main(void) {
    Render3dsTexture tex;
    for(int mode=-1;mode<=1;mode+=2)
    for(unsigned mask=0;mask<=3;mask++)
    for(unsigned coverage=0;coverage<=3;coverage++)
    for(unsigned blend=1;blend<=4;blend++) {
        tex.coverage=coverage;
        renderer.psx_mask=mask;calls=0;
        room_params[8][0]=.5f;room_params[8][3]=shader=mode;
        assert(!room_render_draw(6,12,&tex,blend|ROOM_OVERLAY,0));
        assert(!room_render_draw(6,6,&tex,blend|ROOM_OVERLAY,6));
        assert(!calls);
        assert(room_render_draw(6,6,&tex,blend|ROOM_OVERLAY,0));
        unsigned n=(mask&2)&&coverage==3?2:1;
        assert(calls==n+1);
        for(unsigned j=0;j<n;j++){
            assert(logbook[j].tex && logbook[j].shader==mode);
            assert(logbook[j].mask==mask && !logbook[j].blend);
            assert(logbook[j].count==6/n && logbook[j].first==6+3*j);
        }
        assert(!logbook[n].tex && logbook[n].shader==2 && logbook[n].mask==3);
        assert(logbook[n].first==6 && logbook[n].count==6 && logbook[n].blend==blend);
        assert(shader==mode && renderer.psx_mask==0);
        calls=0;
        assert(room_render_draw(6,6,&tex,blend|ROOM_OVERLAY|ROOM_FOG_ONLY,0));
        assert(calls==1 && !logbook[0].tex && logbook[0].shader==2 && logbook[0].mask==3);
        assert(logbook[0].first==6 && logbook[0].count==6 && logbook[0].blend==blend);
        assert(shader==mode && renderer.psx_mask==0);
        calls=0;
        assert(room_render_draw(12,6,&tex,blend,12));
        assert(calls==2 && !logbook[0].tex && logbook[0].count==12 && logbook[0].shader==2);
        assert(logbook[1].tex && logbook[1].shader==mode && logbook[1].blend==blend);
        assert(room_render_draw(18,6,&tex,blend,0) && calls==3 && logbook[2].tex);
    }
    puts("PASS 128 combinations of priority mask, texture class, fog and blend state");
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "fog"
    subprocess.run(["cc", "-std=gnu11", "-Wall", "-Werror", "-O2",
                    "-fsanitize=address,undefined", "-I"+str(root/"include"),
                    "-x", "c", "-", "-o", exe], input=mock+draw+check, text=True, check=True)
    subprocess.run([exe], check=True)
