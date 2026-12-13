"""Run the production draw loop against an interleaved OT and a fake vertex arena."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / "source/main_game.c").read_text()
start = src.index("        unsigned partition=(room_index_count")
submit = src[start:src.index("        room_index_count=0;", start)]
render = (root / "source/render_3ds.c").read_text()
ordered = render[render.index("bool render3ds_draw_psx_ordered("):render.index("static void finish_frame(bool present)\n{")]
mock = r"""
#define main room_oracle_main
#include "room_order_host.c"
#undef main
static unsigned stereo_pair;
unsigned render3ds_eye_count(void){return 1+stereo_pair;}
static Render3dsVertex arena[VERTEX_LIMIT];
static unsigned used,active,world,remaining,expected,checked,transitions,mask_state;
bool render3ds_right_eye(void){
    assert(stereo_pair && world==1 && expected && used && !active && transitions==2);
    expected=used=0;
    return true;
}
bool render3ds_set_scissor(int l,int t,int r,int b){assert(!l && !t && r==400 && b==240);return true;}
void render3ds_set_psx_mask(unsigned bits){mask_state=bits;}
void room_render_legacy(void){}
void room_render_replay(unsigned enable){
    assert(enable!=active);
    active=enable;transitions++;
}
Render3dsVertex *room_screen_span(unsigned n){
    assert(n<=VERTEX_LIMIT-used);
    return arena+used;
}
int room_render_screen(unsigned n,Render3dsTexture *texture,unsigned blend){
    assert(!active && !blend && texture && n);
    used+=n;return 1;
}
int room_render_draw(unsigned start,unsigned count,Render3dsTexture *texture,unsigned blend,unsigned under){
    assert(!active && !mask_state && !blend && !under && !start && count==6*remaining);
    (void)texture;world++;return 1;
}
void room_render_end(void){assert(!active);}
static unsigned texture_coverage(const Render3dsTexture *texture){(void)texture;return 3;}
bool render3ds_draw_psx_triangles(const Render3dsVertex *v,size_t n,Render3dsTexture *tex,unsigned blend)
{
    assert(n && !(n%3) && tex);
    if(mask_state==2) {
        assert(!active && blend==1 && n==3);
        checked++;
    } else {
        assert(active && !mask_state && blend);
        for(unsigned j=0;j<n;j+=3) {
            assert(v[j].x==expected);
            assert(blend==1+(expected/8)%4);
            ++expected;
        }
    }
    if(v!=arena+used)memcpy(arena+used,v,n*sizeof(*v));
    used+=n;
    return true;
}
static struct {unsigned psx_mask;} renderer;
"""
check = r"""
static void submit(void) {
    unsigned rank_items=0;
""" + submit + r"""
}
int main(void)
{
    room_depth=1;room_fog=0;testing_mix=1;
    for(stereo_pair=0;stereo_pair<=1;stereo_pair++)
    for(unsigned barrier=0;barrier<=1;barrier++) {
        unsigned count=0,tris=0;
        expected=used=transitions=world=checked=0;
        draw_count=primitive_count=room_index_count=0;
        remaining=500;
        for(unsigned i=0;i<remaining+barrier;i++) {
            if(i<remaining)room_stage(i*4,2,3);
            struct GameDraw *d=&draws[draw_count++];
            *d=(struct GameDraw){.page=1,.textured=1,.first=count,
                .primitives=1,.first_primitive=primitive_count,.texture=(Render3dsTexture*)(uintptr_t)1,
                .blend=i==remaining?1:1+(tris/8)%4,.mask=i==remaining?2:0};
            game3ds_gpu_clip(&d->clip[0],&d->clip[1],&d->clip[2],&d->clip[3]);
            unsigned halves=i==remaining?1:1+(i%3==1);
            d->count=primitive_sizes[primitive_count++]=3*halves;
            for(unsigned k=0;k<halves;k++) {
                staging_vertices[count++]=(Render3dsVertex){.x=tris,.y=0};
                staging_vertices[count++]=(Render3dsVertex){.x=tris+5,.y=0};
                staging_vertices[count++]=(Render3dsVertex){.x=tris,.y=5};
                if(i!=remaining)++tris;
            }
        }
        submit();
        assert(world==1+stereo_pair && checked==barrier*world && expected==tris);
        assert(transitions==2*world && !active && used==count);
    }
    puts("PASS mono/stereo production replay submission, ordered mixed STP spans, folded halves and depth restoration");
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "replay"
    subprocess.run(["cc", "-O2", "-std=c11", "-Wall", "-Wextra", "-Iinclude", "-Itests",
                    "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-no-pie",
                    "-x", "c", "-", "-lm", "-o", exe], cwd=root,
                   input=mock+ordered+check, text=True, check=True)
    subprocess.run([exe], cwd=root, check=True)
