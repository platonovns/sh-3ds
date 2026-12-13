/* Options renders on the lower LCD. Use the spare part of this presentation
 * frame's VBO for a small perspective scene on the two upper LCD targets.
 * No game state, camera, PSX packets or texture cache entries are replaced. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wcomment"
#include "../../pc_port/include/font_region.h"
#pragma GCC diagnostic pop
extern PsxVram *game3ds_canonical;
extern _Bool game3ds_is_new;
static unsigned pv_count;
#include "text_room.inc"

static void pv_rect(int x,int y,int w,int h,unsigned rgb,float opacity)
{
    if(pv_count+6>VERTEX_CAPACITY)return;
    const unsigned seq[6]={0,1,3,0,3,2};
    for(int i=0;i<6;i++) {
        unsigned k=seq[i];
        renderer.vertices[pv_count++]=(Render3dsVertex){x+((k&1)?w:0),y+((k&2)?h:0),0,0,0,
            ((rgb>>16)&255)/255.f,((rgb>>8)&255)/255.f,(rgb&255)/255.f,opacity};
    }
}
/* Sample the live 4bpp atlas and palette. Both eyes use the same glyphs. */
static void pv_text(const TextOptions *style)
{
    const char *line=game_text_preview==1?"The door is locked.":"Is someone there?";
    static unsigned char pixels[18][208];
    memset(pixels,0,sizeof(pixels));
    int pen=1;
    const s_FontLayout *f=g_FontLayout;
    if(!f || !game3ds_canonical)return;
    for(;*line && pen<=195;line++) {
        if(*line==' '){pen+=6;continue;}
        s_GlyphEmit emits[2];
        if(!Font_MapChar((unsigned char)*line,emits))continue;
        int cell=emits[0].cell,row=cell/21;
        unsigned page=f->tpageBase+row/f->rowsPerPage;
        unsigned x0=(page&15)*64+(cell%21)*3;
        unsigned y0=(page&16)*16+f->vBase+(row%f->rowsPerPage)*16;
        unsigned clut=(f->packedClut>>6)*1024+(f->packedClut&63)*16;
        const uint16_t *vram=game3ds_canonical->words;
        for(int y=0;y<16;y++)for(int x=0;x<12;x++){
            unsigned word=vram[(y0+y)*1024+x0+x/4];
            unsigned rgb=vram[clut+((word>>((x%4)*4))&15)];
            if(rgb)pixels[y+1][pen+x]=((rgb&31)*255)/31+((rgb&31)==0);
        }
        pen+=emits[0].advance;
    }
    int w=pen+5,l=200-w/2,t=177;
    if(style->frame){
        pv_rect(l-6,t-3,w+12,24,0,.5f);
        if(style->frame==2){
            pv_rect(l-6,t-3,w+12,1,0x7c7c7c,1);
            pv_rect(l-6,t+20,w+12,1,0x7c7c7c,1);
            pv_rect(l-6,t-3,1,24,0x7c7c7c,1);
            pv_rect(l+w+5,t-3,1,24,0x7c7c7c,1);
        }
    }
    for(int y=0;y<18;y++)for(int x=0;x<208;x++) {
        unsigned a=pixels[y][x];
        if(!a && style->outline){
            unsigned edge=0;
            if(x)edge=pixels[y][x-1];
            if(x<207 && pixels[y][x+1])edge=pixels[y][x+1];
            if(y && pixels[y-1][x])edge=pixels[y-1][x];
            if(y<17 && pixels[y+1][x])edge=pixels[y+1][x];
            if(edge)a=1+edge*text_ink(style->outline)/128;
        }
        if(a)pv_rect(l+x,t+y,1,1,a*0x010101,1);
    }
}
static void text_preview_present(void)
{
    static bool was_preview;
    if(!game_text_preview || !renderer.display) {
        if(was_preview && renderer.display){
            stereo_lcd(false);
            C3D_RenderTargetClear(renderer.target,C3D_CLEAR_COLOR,0x000000ff,0);
            C3D_FrameDrawOn(renderer.target);
        }
        was_preview=false;
        return;
    }
    was_preview=true;
    const TextOptions *style=&game_text[game_text_preview-1];
    float s=game3ds_is_new?render3ds_stereo_request(true):0;
    stereo_lcd(s>0);
    unsigned start=renderer.stats.vertices_used;
    if(start+15000>VERTEX_CAPACITY)return;
    pv_count=start;
    pv_rect(0,0,400,240,0x151819,1);
    for(unsigned i=0;i<6;i++) {
        Render3dsVertex *v=renderer.vertices+start+i;
        v->u=v->x/512.f;
        v->v=1.f-v->y/256.f;
    }
    unsigned text=pv_count;
    pv_text(style);
    GSPGPU_FlushDataCache(renderer.vertices+start,(pv_count-start)*sizeof(Render3dsVertex));
    C3D_BindProgram(&renderer.program);
    C3D_BufInfo *buf=C3D_GetBufInfo();
    BufInfo_Init(buf);
    BufInfo_Add(buf,renderer.vertices,sizeof(Render3dsVertex),3,0x210);
    for(unsigned eye=0;eye<=(unsigned)(s>0);eye++) {
        C3D_RenderTarget *target=eye?right_target:renderer.target;
        C3D_FrameDrawOn(target);
        C3D_Mtx m;
        Mtx_OrthoTilt(&m,0,400,240,0,1,-1,true);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,renderer.projection_location,&m);
        C3D_TexEnv *layer=C3D_GetTexEnv(0);
        C3D_TexEnvInit(layer);
        if(pv_room.loaded==1 && pv_room.eyes[eye]) {
            C3D_TexBind(0,&pv_room.eyes[eye]->gpu);
            C3D_TexEnvSrc(layer,C3D_Both,GPU_TEXTURE0,0,0);
        } else C3D_TexEnvSrc(layer,C3D_Both,GPU_PRIMARY_COLOR,0,0);
        C3D_TexEnvFunc(layer,C3D_Both,GPU_REPLACE);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_ONE,GPU_ZERO,GPU_ONE,GPU_ZERO);
        draw_arrays(start,6);
        layer=C3D_GetTexEnv(0);
        C3D_TexEnvSrc(layer,C3D_Both,GPU_PRIMARY_COLOR,0,0);
        C3D_AlphaBlend(GPU_BLEND_ADD,GPU_BLEND_ADD,GPU_SRC_ALPHA,GPU_ONE_MINUS_SRC_ALPHA,GPU_ONE,GPU_ZERO);
        int dx=text_shift(style->depth,eye?-s:s);
        Mtx_OrthoTilt(&m,-dx,400-dx,240,0,1,-1,true);
        C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,renderer.projection_location,&m);
        if(pv_count>text)draw_arrays(text,pv_count-text);
    }
    invalidate_draw_state();
}
