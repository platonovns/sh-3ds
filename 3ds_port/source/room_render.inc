#include "room_native.h"
#include "game_render_budget.h"
// The index buffer MUST follow the vertices. PICA indices and attributes
// are both addressed relative to the physical base in BufInfo.
Render3dsVertex *room_vbo;
unsigned room_vbo_end,room_vbo_clean;
uint16_t *room_indices_gpu;
RoomKey *room_keys_gpu;
static C3D_AttrInfo room_attr,room_standard_attr;
static C3D_BufInfo room_buffers,room_standard_buffers;
static int room_location;
static unsigned room_drawing,room_start,room_length;
int room_reserve(void)
{
    if(room_vbo)return 1;
    const unsigned size=ROOM_FACES*4*(sizeof(*room_vbo)+sizeof(RoomKey))+
        GAME_VERTEX_LIMIT*sizeof(uint16_t);
    room_location=shaderInstanceGetUniformLocation(renderer.program.vertexShader,"room");
    if(room_location<0 || linearSpaceFree()<size+1024*1024)return 0;
    room_vbo=linearAlloc(size);
    if(!room_vbo)return 0;
    room_indices_gpu=(uint16_t*)(room_vbo+ROOM_FACES*4);
    room_keys_gpu=(RoomKey*)(room_indices_gpu+GAME_VERTEX_LIMIT);
    AttrInfo_Init(&room_standard_attr);
    AttrInfo_AddLoader(&room_standard_attr,0,GPU_FLOAT,3);
    AttrInfo_AddLoader(&room_standard_attr,1,GPU_FLOAT,2);
    AttrInfo_AddLoader(&room_standard_attr,2,GPU_FLOAT,4);
    room_attr=room_standard_attr;
    AttrInfo_AddLoader(&room_attr,3,GPU_SHORT,2);
    BufInfo_Init(&room_standard_buffers);BufInfo_Init(&room_buffers);
    if(BufInfo_Add(&room_standard_buffers,renderer.vertices,sizeof(Render3dsVertex),3,0x210)<0 ||
       BufInfo_Add(&room_buffers,room_vbo,sizeof(Render3dsVertex),3,0x210)<0 ||
       BufInfo_Add(&room_buffers,room_keys_gpu,sizeof(RoomKey),1,3)<0) {
        linearFree(room_vbo);room_vbo=NULL;return 0;
    }
    return 1;
}
void room_release(void)
{
    if(!room_vbo)return;
    wait_idle();
    linearFree(room_vbo);room_vbo=NULL;room_indices_gpu=NULL;room_keys_gpu=NULL;
    room_cache_reset();
}
void room_render_begin(unsigned count,unsigned lo,unsigned hi)
{
    // FrameBegin has waited for the previous command list before overwriting indices.
    if(room_vbo_clean<room_vbo_end) {
        GSPGPU_FlushDataCache(room_vbo+room_vbo_clean,(room_vbo_end-room_vbo_clean)*sizeof(*room_vbo));
        room_vbo_clean=room_vbo_end;
    }
    GSPGPU_FlushDataCache(room_indices_gpu,count*sizeof(*room_indices_gpu));
    GSPGPU_FlushDataCache(room_keys_gpu+lo,(hi-lo)*sizeof(*room_keys_gpu));
    room_length=count;
    for(int i=0;i<ROOM_REGS;i++) {
        const float *u=room_params[i];
        // The script's offscreen page is 224 lines high, with its own
        // draw offset. Ordinary widescreen presentation adds eight lines.
        float y=u[1];
        if(i==3 && vram_selected && renderer.native_height==224)y-=8.f;
        C3D_FVUnifSet(GPU_VERTEX_SHADER,room_location+i,u[0],y,u[2],u[3]);
    }
}
static void room_bind(unsigned native)
{
    if(room_drawing==native)return;
    C3D_SetBufInfo(native?&room_buffers:&room_standard_buffers);
    C3D_SetAttrInfo(native?&room_attr:&room_standard_attr);
    if(room_depth) {
        C3D_DepthMap(true,-1,0);
        if(native)C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
        else C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    }
    room_drawing=native;
}
void room_render_legacy(void){room_bind(0);}
unsigned room_has_stp(const Render3dsTexture *texture)
{
    return !texture || (texture_coverage(texture)&2u);
}
void room_render_replay(unsigned enable)
{
    if(enable) {
        C3D_DepthMap(true,-1,0);
        C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    } else C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
}
Render3dsVertex *room_screen_span(unsigned count)
{
    if(count>VERTEX_CAPACITY-renderer.stats.vertices_used)return NULL;
    return renderer.vertices+renderer.stats.vertices_used;
}
int room_render_screen(unsigned count,Render3dsTexture *texture,unsigned blend)
{
    C3D_DepthTest(true,GPU_GEQUAL,GPU_WRITE_ALL);
    C3D_DepthMap(true,-1,0);
    int ok=render3ds_draw_psx_triangles(room_screen_span(count),count,texture,blend);
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    return ok;
}
int room_render_draw(unsigned start,unsigned count,Render3dsTexture *texture,unsigned blend,unsigned underlay)
{
    if(start>room_length || count>room_length-start || !texture || !count || count%6)return 0;
    room_bind(1);
    if(blend&ROOM_OVERLAY) {
        // The GT4 writes STP at its original rank. The G4 then adds
        // fog only where the stencil is clear, and sets the mask bit.
        if(count!=6 || underlay)return 0;
        const float *u=room_params[8];
        unsigned step=(renderer.psx_mask&2) && texture_coverage(texture)==3 ? 3:6;
        unsigned only=blend&ROOM_FOG_ONLY;
        blend&=~ROOM_FOG_ONLY;
        for(unsigned i=0;!only && i<6;i+=step) {
            room_start=start+i;
            if(!render3ds_draw_psx_triangles(room_vbo,step,texture,0))return 0;
            ++room_stats.batches;
        }
        room_start=start;
        render3ds_set_psx_mask(3);
        C3D_FVUnifSet(GPU_VERTEX_SHADER,room_location+8,u[0],u[1],u[2],2);
        int ok=render3ds_draw_psx_triangles(room_vbo,6,NULL,blend&~ROOM_OVERLAY);
        C3D_FVUnifSet(GPU_VERTEX_SHADER,room_location+8,u[0],u[1],u[2],u[3]);
        render3ds_set_psx_mask(0);
        ++room_stats.batches;
        if(!only)++room_stats.submitted;
        return ok;
    }
    if(blend) {
        // The opaque fog underlay writes the final OT rank even for
        // transparent texels. Only the matching texture can cover it.
        unsigned step=(renderer.psx_mask&2)?6:count;
        const float *u=room_params[8];
        for(unsigned i=0;i<count;i+=step) {
            room_start=start+i;
            unsigned span=(renderer.psx_mask&2)?step:underlay;
            if(span) {
                if(span>room_length-room_start)return 0;
                C3D_FVUnifSet(GPU_VERTEX_SHADER,room_location+8,u[0],u[1],u[2],2);
                if(!render3ds_draw_psx_triangles(room_vbo,span,NULL,0))return 0;
                C3D_FVUnifSet(GPU_VERTEX_SHADER,room_location+8,u[0],u[1],u[2],u[3]);
                ++room_stats.batches;
            }
            if(!render3ds_draw_psx_triangles(room_vbo,step,texture,blend))return 0;
            ++room_stats.batches;
        }
        room_stats.submitted+=count/6;
        return 1;
    }
    // Preserve the two alpha/mask passes in primitive order on mixed STP pages.
    unsigned step=(!room_depth || (renderer.psx_mask&2)) && texture_coverage(texture)==3 && !(renderer.psx_mask&1)?3:count;
    for(unsigned i=0;i<count;i+=step) {
        room_start=start+i;
        if(!render3ds_draw_psx_triangles(room_vbo,step,texture,0))return 0;
        room_stats.batches++;
    }
    room_stats.submitted+=count/6;
    return 1;
}
void room_render_end(void)
{
    room_render_legacy();
    if(!room_depth)return;
    // RGB5 + STP readback interprets a nonzero D24S8 word as a mask. Erase
    // only the transient depth field, preserving both color and stencil.
    render3ds_set_scissor(0,0,renderer.native_width,renderer.native_height);
    texture_env(0);
    alpha_test(false,GPU_ALWAYS,0);
    C3D_StencilTest(false,GPU_ALWAYS,0,255,255);renderer.stencil_state=-1;
    C3D_DepthMap(true,0,0);
    C3D_DepthTest(true,GPU_ALWAYS,GPU_WRITE_DEPTH);
    C3D_DrawArrays(GPU_TRIANGLES,VERTEX_CAPACITY,6);renderer.stats.draw_calls++;
    C3D_DepthTest(false,GPU_ALWAYS,GPU_WRITE_COLOR);
    C3D_DepthMap(true,-1,0);
}
