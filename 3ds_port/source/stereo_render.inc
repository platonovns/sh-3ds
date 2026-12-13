// The two eyes occupy rows [0,240) and [256,496) of the existing
// 512-line attachment, including its D24S8 plane. Keep CPU readback on
// the first page. No stereo allocations during boot or on Old hardware.
#include "stereo_shbin.h"
#include "stereo_depth.h"
#include "text_options.h"
extern float stereo_screen;
static DVLB_s *eye_shader;
static shaderProgram_s eye_program;
static int eye_location,caption_location=-1;
static bool stereo_output;
static bool stereo_ready(void)
{
    if(!eye_shader) {
        eye_shader=DVLB_ParseFile((u32 *)stereo_shbin,stereo_shbin_size);
        if(!eye_shader)return false;
        eye_location=-1;
        if(R_FAILED(shaderProgramInit(&eye_program)) ||
           R_FAILED(shaderProgramSetVsh(&eye_program,&eye_shader->DVLE[0])))return false;
        // Room uploads are shared between the two variants.
        if(shaderInstanceGetUniformLocation(eye_program.vertexShader,"projection")!=renderer.projection_location ||
           shaderInstanceGetUniformLocation(eye_program.vertexShader,"room")!=
           shaderInstanceGetUniformLocation(renderer.program.vertexShader,"room"))return false;
        caption_location=shaderInstanceGetUniformLocation(eye_program.vertexShader,"caption");
        eye_location=shaderInstanceGetUniformLocation(eye_program.vertexShader,"eye");
    }
    if(eye_location<0 || caption_location<0)return false;
    if(!right_target)right_target=C3D_RenderTargetCreate(240,400,GPU_RB_RGBA8,-1);
    return right_target!=NULL;
}
float render3ds_stereo_request(bool world)
{
    float s=world?osGet3DSliderState():0.f;
    if(!(s>0.f) || !stereo_ready())return 0.f;
    return s>1.f?1.f:s;
}
void render3ds_stereo_off(void)
{
    stereo_pair=false;
    eye_row=0;
    if(stereo_output) {
        C3D_RenderTargetDetachOutput(right_target);
        gfxSet3D(false);
        stereo_output=false;
    }
}
static void stereo_lcd(bool pair)
{
    if(pair && !stereo_output) {
        gfxSet3D(true);
        C3D_RenderTargetSetOutput(right_target,GFX_TOP,GFX_RIGHT,TRANSFER_FLAGS);
        stereo_output=true;
    } else if(!pair && stereo_output)render3ds_stereo_off();
}
static void stereo_eye(unsigned right)
{
    // Parallel cameras with an asymmetric frustum. 256 world units per
    // metre. Limit both near pop-out and distant separation on the LCD.
    float focal=stereo_screen;
    if(focal<100.f)focal=100.f;
    if(focal>320.f)focal=320.f;
    float scale=focal*11.f;
    // The loading camera is fixed at roughly 512 Q8 from the runner.
    float convergence=scale/(stereo_loading?800.f:576.f);
    if(convergence>4.5f)convergence=4.5f;
    eye_row=right?256:0;
    C3D_Mtx m;
    Mtx_Ortho(&m,0,renderer.native_color.width,-eye_row,512-eye_row,1,-1,true);
    C3D_BindProgram(&eye_program);
    C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER,renderer.projection_location,&m);
    C3D_FVUnifSet(GPU_VERTEX_SHADER,eye_location,scale,convergence,3.5f,
                  right?-stereo_strength:stereo_strength);
    int dx=text_shift(game_text[game_text_context].depth,right?-stereo_strength:stereo_strength);
    C3D_FVUnifSet(GPU_VERTEX_SHADER,caption_location,(float)dx,0.f,0.f,0.f);
    renderer.scissor_valid=false;
}
unsigned render3ds_eye_count(void)
{
    stereo_pair=stereo_strength && !renderer.display && !vram_selected &&
        renderer.native_height<=240 && renderer.native_width<=400;
    if(stereo_pair)stereo_eye(0);
    return stereo_pair?2:1;
}
bool render3ds_right_eye(void)
{
    // Leave room for state setup and presentation even on very large OTs.
    // Split only at a completed eye, never mid-mask or mid-primitive.
    u32 words,used;
    GPUCMD_GetBuffer(NULL,&words,&used);
    if(used>words*45/100) {
        render3ds_end_psx_part();
        render3ds_continue_psx_frame(true);
        if(!render3ds_begin_psx_frame(renderer.native_width,renderer.native_height))return false;
    }
    renderer.stats.vertices_used=0;
    stereo_eye(1);
    return true;
}
