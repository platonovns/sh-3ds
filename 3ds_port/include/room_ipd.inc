// Compiled at the original IPD instance loop, after PVS selection and before
// func_80057090. Never dispatch characters or billboard/effect packets here.
#include "room_native.h"
#include "stereo_depth.h"
#ifndef ROOM_CACHE_HOST
#include "game3ds.h"
#include "game_display.h"
#include "game_screen.h"
#include "bodyprog/gfx/world.h"
#include <string.h>
// PsyQ defines bool as a 32-bit type in this translation unit.
#undef bool
extern s_WorldEnvWork g_WorldEnvWork;
extern MATRIX VbWvsMatrix,D_800C3868;
RoomStats room_stats;
float room_params[ROOM_REGS][4];
int16_t room_ramp[ROOM_FACES*4];
static unsigned room_unlit;
static int room_origin[3];
#endif
static unsigned room_ready,room_count,room_frame_faces;
typedef struct {
    const s_ModelHeader *model;
    const s_IpdModelInstance *instance;
    MATRIX transform;
    unsigned first,count,seen;
    RoomBounds bounds;
    MATRIX view;
    unsigned visible;
    uint16_t bias;
    uint8_t shift,projected;
} RoomEntry;
typedef struct {
    uint16_t page,clut;
    uint8_t idx[4];
    float plane[4];
} RoomFace;
// One range per placement, bounded by its original face count. No OT
// pointer, rank, dynamic actor or frame-buffer reference survives a frame.
typedef struct { uint16_t face,bucket; } RoomVisible;
static RoomVisible room_visible[ROOM_FACES];
typedef struct {
    int camera[3],projection[3],classic,stereo,far_z,fog,depth_shift,intensity;
    uint8_t ramp[128];
} RoomView;
static RoomView room_previous;
static unsigned room_repeat;
static unsigned room_same_view(const RoomView *view)
{
    if(!memcmp(&room_previous,view,sizeof(*view)))return 1;
    room_previous=*view;
    return 0;
}
static RoomEntry room_models[ROOM_MODELS];
static RoomFace room_faces[ROOM_FACES];
static unsigned short room_keys[512];
static unsigned room_stale,room_frame,room_pressure;
// IPD load/rebase and material patching are the only writers for the static
// buffers used here. Defer retirement until the next complete IPD traversal.
void room_material_changed(const void *model)
{
    if(!model){room_stale=1;return;}
    if(!room_stale)for(unsigned i=0;i<room_count;i++)
        if(room_models[i].model==model){room_stale=1;break;}
}
void room_cache_reset(void)
{
    memset(room_keys,0,sizeof(room_keys));
    room_pressure=room_stale=room_count=room_ready=room_vbo_end=room_vbo_clean=0;
}

static unsigned room_slot(const s_IpdModelInstance *instance)
{
    return ((uint32_t)((uintptr_t)instance>>2)*2654435761u)>>23;
}
static int room_has_space(unsigned count)
{
    if(!count)room_stats.cap_empty++;
    else if(count>ROOM_FACES-room_frame_faces)room_stats.cap_frame++;
    else if(room_count==ROOM_MODELS){room_stats.cap_models++;room_pressure=1;}
    else if(count>ROOM_FACES-room_vbo_end/4){room_stats.cap_faces++;room_pressure=1;}
    else return 1;
    room_stats.capacity++;
    return 0;
}
// Called before the next traversal can issue OT references. Preserve the
// last traversal's working set, invalidating neither active IPD placements
// nor their material data. Never overwrite GPU memory in flight.
static void room_trim(void)
{
    room_pressure=0;
    unsigned split=0;
    while(split<room_count && room_models[split].seen==room_frame-1)split++;
    if(split==room_count)return;
    room_repeat=0; // compaction moves faces, not last frame's lookup ranges
    game3ds_gpu_sync();
    render3ds_wait_idle();
    unsigned tail=room_models[split].first,live=split;
    for(unsigned i=split+1;i<room_count;i++) {
        RoomEntry e=room_models[i];
        if(e.seen!=room_frame-1)continue;
        memmove(room_faces+tail,room_faces+e.first,e.count*sizeof(*room_faces));
        memmove(room_vbo+tail*4,room_vbo+e.first*4,e.count*4*sizeof(*room_vbo));
        e.first=tail;room_models[live++]=e;tail+=e.count;
    }
    room_stats.evicted+=room_count-live;
    room_stats.recycled+=room_vbo_end/4-tail;
    room_count=live;
    room_vbo_end=tail*4;
    room_vbo_clean=0;
    memset(room_keys,0,sizeof(room_keys));
    for(unsigned i=0;i<live;i++) {
        unsigned slot=room_slot(room_models[i].instance);
        while(room_keys[slot])slot=(slot+1)&511;
        room_keys[slot]=i+1;
    }
}
#ifndef ROOM_CACHE_HOST
void room_ipd_begin(void)
{
    extern float stereo_screen;
    if(stereo_strength)stereo_screen=ReadGeomScreen();
    room_frame_faces=room_ready=room_repeat=0;++room_frame;
    if(!(room_flags&1) || !g_SavegamePtr || !room_supported(g_SavegamePtr->mapIdx,
       g_SavegamePtr->mapRoomIdx) || g_GameWork.gameState!=GameState_InGame)return;
    // Scripted cameras use the same current transform and environment.
    // Only the static IPD traversal enters here. Characters, event objects
    // and unsupported light/material combinations keep their usual paths.
    const s_WorldEnvWork *e=&g_WorldEnvWork;
    unsigned unlit=e->field_0==0;
    // Match the static mesh lighting dispatch in func_80057090. Map IDs
    // are not lighting modes. Adjacent hospital overlays use the same LL.
    unsigned directional=e->field_0==2;
    unsigned fog=e->isFogEnabled?(directional?2u:unlit):0;
    if((!unlit && !directional && (e->field_0!=1 || (e->isFogEnabled && (e->fog.color.r|e->fog.color.g|e->fog.color.b)))) ||
       (fog && (!room_depth || (unsigned)e->fog.depthShift>23))) {
        room_stats.env++;return;
    }
    if(room_unlit!=unlit || room_fog!=fog)room_stale=1;
    room_unlit=unlit;room_fog=fog;
    if(room_stale) {
        if(room_vbo){game3ds_gpu_sync();room_release();}
        else room_cache_reset();
    }
    // Only the visibility, triangle masks, fog factors and bucket IDs
    // are static for the same view. Update light uniforms every frame.
    extern void old_room_projection(int*);
    RoomView key={.classic=game3ds_classic_view,.stereo=stereo_strength>0,.fog=(int)fog,
                  .far_z=e->isFogEnabled?e->fog.farDistance:-1};
    memcpy(key.camera,D_800C3868.t,sizeof(key.camera));
    old_room_projection(key.projection);
    if(fog) {
        key.depth_shift=e->fog.depthShift;
        key.intensity=e->fog.intensity;
        memcpy(key.ramp,e->fogRamp,sizeof(key.ramp));
    }
    room_repeat=room_same_view(&key);
    if(room_pressure)room_trim();
    if(!room_reserve()){room_stats.capacity++;room_stats.cap_alloc++;return;}
    if(!room_count)for(int i=0;i<3;i++)room_origin[i]=D_800C3868.t[i];
    for(int i=0;i<3;i++) {
        float t=VbWvsMatrix.t[i];
        for(int j=0;j<3;j++) {
            float a=VbWvsMatrix.m[i][j]*(1.f/4096);
            room_params[i][j]=a;
            t+=a*(room_origin[j]-D_800C3868.t[j]);
        }
        room_params[i][3]=t;
    }
    int x,y;ReadGeomOffset(&x,&y);
    room_params[3][0]=x+(game3ds_classic_view?160.5f:200.5f);
    room_params[3][1]=y+120.5f;
    room_params[3][2]=ReadGeomScreen();
    room_params[3][3]=e->field_3;
    room_params[4][0]=(e->field_60.vx>>4)-room_origin[0];
    room_params[4][1]=(e->field_60.vy>>4)-room_origin[1];
    room_params[4][2]=(e->field_60.vz>>4)-room_origin[2];
    room_params[4][3]=e->field_20>>5;
    float gain=e->field_54*(1.f/16777216);
    room_params[5][0]=gain*e->field_58.vx;
    room_params[5][1]=gain*e->field_58.vy;
    room_params[5][2]=gain*e->field_58.vz;
    room_params[5][3]=16.f*e->field_4C;
    room_params[6][0]=e->worldTintColor.r*(1.f/128);
    room_params[6][1]=e->worldTintColor.g*(1.f/128);
    room_params[6][2]=e->worldTintColor.b*(1.f/128);
    room_params[7][0]=e->fog.nearDistance;
    int range=e->fog.farDistance-e->fog.nearDistance;
    room_params[7][1]=e->isFogEnabled && range>0?1.f/range:0;
    room_params[7][2]=e->fog.farDistance;
    extern int Game3ds_AltCameraActive(void);
    room_params[7][3]=game3ds_camera_mode()==3 && Game3ds_AltCameraActive();
    if(unlit) {
        int gain=e->field_20;
        room_params[6][0]=((e->worldTintColor.r*gain)>>12)*(1.f/128);
        room_params[6][1]=((e->worldTintColor.g*gain)>>12)*(1.f/128);
        room_params[6][2]=((e->worldTintColor.b*gain)>>12)*(1.f/128);
    }
    room_params[8][0]=e->fog.color.r*(1.f/255);
    room_params[8][1]=e->fog.color.g*(1.f/255);
    room_params[8][2]=e->fog.color.b*(1.f/255);
    room_params[6][3]=directional && fog?e->fog.intensity*(1.f/4096):0.f;
    room_params[8][3]=directional?-1.f:unlit?1.f:0.f;
    room_ready=1;
}

static float room_rotate(const MATRIX *w,unsigned axis,int x,int y,int z)
{
    return (w->m[axis][0]*x+w->m[axis][1]*y+w->m[axis][2]*z)*(1.f/4096);
}
static void room_plane(RoomFace *f,Render3dsVertex *p)
{
    // Plane orientation in room space, for cheap conservative backface rejection.
    float ax=p[1].x-p[0].x,ay=p[1].y-p[0].y,az=p[1].z-p[0].z;
    float bx=p[2].x-p[0].x,by=p[2].y-p[0].y,bz=p[2].z-p[0].z;
    float nx=ay*bz-az*by,ny=az*bx-ax*bz,nz=ax*by-ay*bx;
    f->plane[0]=nx;f->plane[1]=ny;f->plane[2]=nz;
    f->plane[3]=nx*p->x+ny*p->y+nz*p->z;
}
static RoomEntry *room_prepare(const s_IpdModelInstance *instance,s_ModelHeader *model,const MATRIX *w)
{
    // Open addressing keyed by the static placement. A reused model may have
    // many placements. Do not rehash the mesh contents or rebuild its UVs.
    unsigned slot=room_slot(instance);
    while(room_keys[slot]) {
        RoomEntry *e=&room_models[room_keys[slot]-1];
        if(e->instance==instance) {
            if(e->model!=model || memcmp(w->m,e->transform.m,sizeof(w->m)) ||
               memcmp(w->t,e->transform.t,sizeof(w->t))) {
                room_stats.special++;room_stale=1;return NULL;
            }
            if(e->count+room_frame_faces>ROOM_FACES){room_stats.cap_frame++;room_stats.capacity++;return NULL;}
            if(e->seen==room_frame){room_stats.special++;return NULL;}
            room_stats.hits++;return e;
        }
        slot=(slot+1)&511;
    }
    unsigned total=0;
    for(unsigned m=0;m<model->meshCount;m++) {
        const s_MeshHeader *h=model->meshHdrs+m;
        if(!h->primitives || !h->verticesXy || !h->verticesZ ||
           (!room_unlit && (!h->normals || !h->normalCount)) || !h->vertexCount || h->vertexCount>99)return NULL;
        total+=h->primitiveCount;
    }
    if(!room_has_space(total))return NULL;
    unsigned first=room_vbo_end/4,cursor=first;
    RoomBounds bounds={{32767,32767,32767},{-32768,-32768,-32768}};
    for(unsigned m=0;m<model->meshCount;m++) {
        const s_MeshHeader *h=model->meshHdrs+m;
        unsigned char normals[256];unsigned n=0;
        for(unsigned j=0;!room_unlit && j<h->normalCount;j++) {
            if(n+h->normals[j].count>256){room_stats.indices++;return NULL;}
            memset(normals+n,j,h->normals[j].count);n+=h->normals[j].count;
        }
        for(unsigned j=0;j<h->primitiveCount;j++) {
            const s_Primitive *p=h->primitives+j;
            RoomFace *f=&room_faces[cursor];
            Render3dsVertex *v=room_vbo+cursor*4;
            f->page=p->field_6.flags&0x80ff;f->clut=p->field_2;
            const uint16_t uv[4]={p->field_0,p->field_4,p->field_8,p->field_A};
            for(unsigned k=0;k<4;k++) {
                unsigned vi=p->field_C[k],ni=p->field_10[k];
                if(vi>=h->vertexCount || (!room_unlit && ni>=n)){room_stats.indices++;return NULL;}
                f->idx[k]=vi;
                int x=h->verticesXy[vi].vx,y=h->verticesXy[vi].vy,z=h->verticesZ[vi];
                room_extend(&bounds,x,y,z);
                static const s_Normal zero={0};
                const s_Normal *dir=room_unlit?&zero:h->normals+normals[ni];
                v[k]=(Render3dsVertex){
                    room_rotate(w,0,x,y,z)+(w->t[0]-room_origin[0]),
                    room_rotate(w,1,x,y,z)+(w->t[1]-room_origin[1]),
                    room_rotate(w,2,x,y,z)+(w->t[2]-room_origin[2]),
                    game_screen_uv(uv[k]&255),1-game_screen_uv(uv[k]>>8),
                    room_rotate(w,0,dir->nx,dir->ny,dir->nz)/128,
                    room_rotate(w,1,dir->nx,dir->ny,dir->nz)/128,
                    room_rotate(w,2,dir->nx,dir->ny,dir->nz)/128,-1};
            }
            room_plane(f,v);
            ++cursor;
        }
    }
    RoomEntry *e=&room_models[room_count++];
    *e=(RoomEntry){.model=model,.instance=instance,.transform=*w,.first=first,.count=total,.bounds=bounds};
    room_keys[slot]=room_count;
    room_vbo_end=cursor*4;
    room_stats.builds++;
    return e;
}

static int room_area(DVECTOR a,DVECTOR b,DVECTOR c)
{
    return (b.vx-a.vx)*(c.vy-a.vy)-(b.vy-a.vy)*(c.vx-a.vx);
}

static int room_project_mask(const RoomFace *f,const s_MeshHeader *h,MATRIX *view)
{
    // Saturation at the camera can reverse NCLIP or reject just one
    // triangle of a large quad. Use the actual GTE divide in that case.
    extern void old_project_prefix(DVECTOR *,short *,int);
    DVECTOR xy[4];short z[4];
    for(int k=0;k<4;k++) {
        xy[k]=h->verticesXy[f->idx[k]];
        z[k]=h->verticesZ[f->idx[k]];
    }
    SetRotMatrix(view);SetTransMatrix(view);
    old_project_prefix(xy,z,4);
    if(room_area(xy[0],xy[1],xy[2])<=0 && room_area(xy[3],xy[1],xy[2])>=0)return 0;
    int visible=0,half=(game3ds_classic_view?160:200)+(stereo_strength?5:0);
    for(int j=0;j<2;j++) {
        int i=j?3:0;
        if(!game_screen_triangle_size_valid(xy[i].vx,xy[i].vy,xy[1].vx,xy[1].vy,xy[2].vx,xy[2].vy))continue;
        float a[2],b[2],c[2];
        game_screen_point(a,xy[i].vx,xy[i].vy);
        game_screen_point(b,xy[1].vx,xy[1].vy);
        game_screen_point(c,xy[2].vx,xy[2].vy);
        if(!game_screen_triangle_outside(a,b,c,-half,-120,half,120))visible|=1<<j;
    }
    return visible;
}

static void room_emit_visible(const RoomEntry *entry,GsOT *ot)
{
    if(!entry->visible)return;
    const RoomVisible *list=room_visible+entry->first;
    // Reserve the entire contiguous native packet range before linking.
    OT_TAG *token=(OT_TAG*)GsOUT_PACKET_P;
    Game3ds_PacketCheck(token,entry->visible*(sizeof(*token)+8));
    for(unsigned i=0;i<entry->visible;i++) {
        unsigned cursor=list[i].face,bucket=list[i].bucket;
        const RoomFace *f=room_faces+cursor;
        uint32_t *data=(uint32_t*)(token+1);
        data[0]=0xfa000000u|(cursor*4);data[1]=(unsigned)(f->page&255)<<16|f->clut;
        setlen(token,2);
        setaddr(token,getaddr(&ot->org[bucket]));
        setaddr(&ot->org[bucket],token);
        token=(OT_TAG*)(data+2);
    }
    GsOUT_PACKET_P=(PACKET*)token;
    room_stats.queued+=entry->visible;
}

static int room_ipd_model(const s_IpdModelInstance *instance,GsOT *ot,unsigned shift,MATRIX *view,MATRIX *world)
{
    if(!room_ready)return 0;
    s_ModelHeader *model=instance->modelHdr;
    room_stats.models++;
    if(shift>1 || !model->meshHdrs || model->field_B_4 || model->field_B_0 ||
       model->vertexOffset || model->normalOffset) {room_stats.special++;return 0;}
    uint64_t stamp=game3ds_ticks();
    RoomEntry *entry=room_prepare(instance,model,world);
    uint64_t now=game3ds_ticks();
    room_stats.build_ticks+=(unsigned)(now-stamp);
    if(!entry)return 0; // no OT mutation until the entire model is supported
    unsigned previous=entry->seen;
    entry->seen=room_frame;
    unsigned bias=func_800571D0(model->field_B_1),farZ=0x79c<<(shift+2);
    if(g_WorldEnvWork.isFogEnabled && g_WorldEnvWork.fog.farDistance<(int)farZ)
        farZ=g_WorldEnvWork.fog.farDistance;
    const float cx=D_800C3868.t[0]-room_origin[0],cy=D_800C3868.t[1]-room_origin[1],cz=D_800C3868.t[2]-room_origin[2];
    unsigned cursor=entry->first;
    room_frame_faces+=entry->count;
    room_stats.accepted++;room_stats.faces+=entry->count;
    if(room_repeat && previous && previous==room_frame-1 && !room_stale &&
       entry->bias==bias && entry->shift==shift &&
       !memcmp(entry->view.m,view->m,sizeof(view->m)) &&
       !memcmp(entry->view.t,view->t,sizeof(view->t))) {
        if(entry->projected){SetRotMatrix(view);SetTransMatrix(view);}
        room_emit_visible(entry,ot);
        room_stats.view_hits++;room_stats.view_faces+=entry->visible;
        room_stats.issue_ticks+=(unsigned)(game3ds_ticks()-now);
        return 1;
    }
    entry->view=*view;entry->visible=entry->projected=0;
    entry->bias=bias;entry->shift=shift;
    const int screen=(int)room_params[3][2];
    const int half=(game3ds_classic_view?160:200)+6+(stereo_strength?5:0);
    if(entry->count>=8 && room_bounds_outside(&entry->bounds,view->m,
            view->t[0],view->t[1],view->t[2],screen,half,farZ)) {
        room_stats.issue_ticks+=(unsigned)(game3ds_ticks()-now);
        return 1;
    }
    for(unsigned m=0;m<model->meshCount;m++) {
        const s_MeshHeader *h=model->meshHdrs+m;
        int z[100];uint8_t outside[100];
        room_stats.vertices+=h->vertexCount;
        // Z supplies the ordering key. Conservative frustum testing
        // prevents moving large off-screen batches to the PICA queue.
        for(unsigned j=0;j<h->vertexCount;j++) {
            int u=h->verticesXy[j].vx,v=h->verticesXy[j].vy,w=h->verticesZ[j];
            z[j]=view->t[2]+((view->m[2][0]*u+view->m[2][1]*v+view->m[2][2]*w)>>12);
            int x=view->t[0]+((view->m[0][0]*u+view->m[0][1]*v+view->m[0][2]*w)>>12);
            int edge=half*(z[j]>screen/2?z[j]:screen/2)+screen*3;
            outside[j]=x*screen>edge?1:x*screen<-edge?2:0;
            int y=view->t[1]+((view->m[1][0]*u+view->m[1][1]*v+view->m[1][2]*w)>>12);
            int top=124*(z[j]>screen/2?z[j]:screen/2)+screen*3;
            outside[j]|=y*screen>top?4:y*screen<-top?8:0;
            // If all projected coordinates fit the inner rectangle
            // neither triangle can exceed the PS1 1023 x 511 limit.
            if(z[j]<=screen/2 || x*screen>508*z[j] || x*screen< -508*z[j] ||
               y*screen>252*z[j] || y*screen< -252*z[j])outside[j]|=16;
        }
        for(unsigned j=0;j<h->primitiveCount;j++,cursor++) {
            const RoomFace *f=room_faces+cursor;
            if(15 & outside[f->idx[0]] & outside[f->idx[1]] & outside[f->idx[2]] & outside[f->idx[3]])continue;
            int a=z[f->idx[0]],b=z[f->idx[1]],c=z[f->idx[2]],d=z[f->idx[3]];
            int depth=a>b?a:b;if(c>depth)depth=c;if(d>depth)depth=d;
            if(depth<=0)continue;
            if((unsigned)depth>farZ) {
                /* A road quad can straddle the fog limit. Keep its near
                 * vertices, while retaining the hard ordering-table cap. */
                if(!game3ds_is_new || !g_Map.isExterior ||
                   (a>(int)farZ && b>(int)farZ && c>(int)farZ && d>(int)farZ) ||
                   (unsigned)depth>(0x79cu<<(shift+2)))continue;
            }
            if(a>0 && b>0 && c>0 && d>0 &&
               f->plane[0]*cx+f->plane[1]*cy+f->plane[2]*cz>f->plane[3]) {
                room_stats.planes++;continue;
            }
            unsigned check=outside[f->idx[0]]|outside[f->idx[1]]|outside[f->idx[2]]|outside[f->idx[3]];
            room_skip[cursor]=0;
            unsigned priority=room_fog && (f->page&0x8000);
            if(priority || (check&16) || (!(f->page&15) && !f->clut)) {
                entry->projected=1;
                int visible=room_project_mask(f,h,view);
                if(!visible){room_stats.material++;continue;}
                room_skip[cursor]=3^visible;
            }
            if(priority)room_skip[cursor]|=ROOM_PRIORITY;
            if(room_fog) {
                const s_WorldEnvWork *e=&g_WorldEnvWork;
                for(unsigned k=0;k<4;k++) {
                    int zz=z[f->idx[k]];
                    unsigned idx=((unsigned)(zz>0?zz:0)<<7)>>e->fog.depthShift;
                    int factor=(idx<128?e->fogRamp[idx]:255)*16+(room_fog==2?0:e->fog.intensity);
                    room_ramp[4*cursor+k]=factor<0?0:factor>4096?4096:factor;
                }
            }
            if(depth<32)depth=32;
            unsigned bucket=bias+(depth>>(shift+2));
            if(bucket>=2048)continue;
            room_visible[entry->first+entry->visible++]=(RoomVisible){cursor,bucket};
        }
    }
    room_emit_visible(entry,ot);
    room_stats.issue_ticks+=(unsigned)(game3ds_ticks()-now);
    return 1;
}
#endif
