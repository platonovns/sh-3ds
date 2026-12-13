/* Static view of the actual Alchemilla examination room. Read its retail
 * IPD and three TIMs from the mounted region, independently of live VRAM.
 * The model viewer has no access to the active map or story state. */
extern int stage4_fs_presentation_read(uint32_t,void **,uint32_t *);
enum { PV_W=400,PV_H=240 };
typedef struct {unsigned char *data;uint32_t size;} PvFile;
typedef struct {const unsigned char *palette,*image;unsigned colors,w,h;} PvTim;
typedef struct {float x,y,z,u,v;} PvCorner;
typedef struct {uint32_t rgb[PV_H][PV_W];float depth[PV_H][PV_W];} PvRaster;
static struct {
    PvFile files[4];
    PvTim tim[3];
    Render3dsTexture *eyes[2];
    int loaded,step;
} pv_room;

static unsigned pv_u16(const unsigned char *p){return p[0]+256u*p[1];}
static unsigned pv_u32(const unsigned char *p){return pv_u16(p)+(pv_u16(p+2)<<16);}
static const unsigned char *pv_span(PvFile f,unsigned offset,unsigned len)
{
    return offset<=f.size && len<=f.size-offset?f.data+offset:NULL;
}
static bool pv_load_tim(PvFile f,PvTim *t)
{
    if(f.size<32 || pv_u32(f.data)!=16 || pv_u32(f.data+4)!=8)return false;
    unsigned n=pv_u32(f.data+8);
    if(n<12 || n>f.size-20 || pv_u16(f.data+16)!=16)return false;
    t->colors=pv_u16(f.data+18);
    if(!t->colors || t->colors>32 || n<12+t->colors*32)return false;
    t->palette=f.data+20;
    t->w=pv_u16(f.data+n+16)*4;
    t->h=pv_u16(f.data+n+18);
    if(!t->w || t->w>256 || !t->h || t->h>256)return false;
    t->image=pv_span(f,n+20,t->w*t->h/2);
    return t->image!=NULL;
}
static bool pv_load_room(void)
{
    /* USA logical IDs, resolved by ShDisc for all supported revisions.
     * HP0202.IPD, HP1F031.TIM, HP1F032.TIM, HP1F03H.TIM. */
    const unsigned ids[]={421,432,433,434};
    for(unsigned i=0;i<4;i++){
        void *bytes=NULL;
        if(stage4_fs_presentation_read(ids[i],&bytes,&pv_room.files[i].size))return false;
        pv_room.files[i].data=bytes;
        if(i && !pv_load_tim(pv_room.files[i],&pv_room.tim[i-1]))return false;
    }
    return true;
}
static void pv_triangle(PvRaster *r,const PvTim *t,unsigned pal,PvCorner a,PvCorner b,PvCorner c)
{
    float ax=b.x-a.x,ay=b.y-a.y,bx=c.x-a.x,by=c.y-a.y,det=ax*by-bx*ay;
    if(det>-.01f && det<.01f)return;
    int x0=(int)a.x,x1=x0,y0=(int)a.y,y1=y0;
    PvCorner corners[]={b,c};
    for(int k=0;k<2;k++){
        int x=(int)corners[k].x,y=(int)corners[k].y;
        if(x<x0)x0=x;
        if(x>x1)x1=x;
        if(y<y0)y0=y;
        if(y>y1)y1=y;
    }
    if(x0<0)x0=0;
    if(y0<0)y0=0;
    if(x1>=PV_W)x1=PV_W-1;
    if(y1>=PV_H)y1=PV_H-1;
    float inv=1.f/det;
    for(int y=y0;y<=y1;y++)for(int x=x0;x<=x1;x++){
        float dx=x+.5f-a.x,dy=y+.5f-a.y;
        float q=(dx*by-dy*bx)*inv,s=(dy*ax-dx*ay)*inv,p=1.f-q-s;
        if(q<-.00001f || s<-.00001f || p<-.00001f)continue;
        float iz=a.z*p+b.z*q+c.z*s;
        if(iz<=r->depth[y][x])continue;
        /* Perspective-correct interpolation when the camera is close to
         * a wall. UVs reference the material before gameplay atlas packing. */
        float z=1.f/iz;
        int u=(int)((a.u*p+b.u*q+c.u*s)*z+.5f);
        int v=(int)((a.v*p+b.v*q+c.v*s)*z+.5f);
        if((unsigned)u>=t->w || (unsigned)v>=t->h)continue;
        unsigned index=(t->image[(v*t->w+u)/2]>>((u&1)*4))&15;
        unsigned rgb=pv_u16(t->palette+32*pal+index*2);
        if(!rgb)continue;
        float light=1.55f-z*.00082f;
        if(light<.44f)light=.44f;
        unsigned col=0xff000000;
        for(unsigned k=0;k<3;k++){
            unsigned l=(unsigned)(((rgb>>(5*k))&31)*8.2f*light);
            col|=(l>255?255:l)<<(k*8);
        }
        r->rgb[y][x]=col;
        r->depth[y][x]=iz;
    }
}
static bool pv_render_room(PvRaster *r,float eye)
{
    PvFile ipd=pv_room.files[0];
    if(ipd.size<392 || ipd.data[0]!=20)return false;
    unsigned off=pv_u32(ipd.data+4);
    if(off>ipd.size-20)return false;
    PvFile lm={ipd.data+off,ipd.size-off};
    if(lm.data[0]!=48 || lm.data[3]!=3 || lm.data[8]>32)return false;
    const unsigned char *models=pv_span(lm,pv_u32(lm.data+12),lm.data[8]*16);
    const unsigned char *mats=pv_span(lm,pv_u32(lm.data+4),72);
    if(!models || !mats || memcmp(mats,"HP1F031",7) || memcmp(mats+24,"HP1F032",7) ||
       memcmp(mats+48,"HP1F03H",7))return false;
    memset(r,0,sizeof(*r));
    /* HP1F03 fixed shot: four identity placements share a local origin.
     * Skip the invisible event volumes. Camera is in Q8 room coordinates. */
    unsigned remaining=2400;
    for(unsigned i=0;i<lm.data[8];i++){
        const unsigned char *m=models+i*16;
        if(memcmp(m,"NULL1",6) && memcmp(m,"NU_BACK0",8) && memcmp(m,"NU_BACK2",8) &&
           memcmp(m,"NULL_NEA",8))continue;
        const unsigned char *meshes=pv_span(lm,pv_u32(m+12),m[8]*24);
        if(!meshes)return false;
        for(unsigned j=0;j<m[8];j++){
            const unsigned char *h=meshes+j*24;
            const unsigned char *prims=pv_span(lm,pv_u32(h+4),h[0]*20);
            const unsigned char *xy=pv_span(lm,pv_u32(h+8),h[1]*4);
            const unsigned char *zs=pv_span(lm,pv_u32(h+12),h[1]*2);
            if(!prims || !xy || !zs || h[0]>remaining)return false;
            remaining-=h[0];
            for(unsigned k=0;k<h[0];k++){
                const unsigned char *p=prims+20*k;
                unsigned material=p[7]&127,pal=pv_u16(p+2)>>6;
                if(material>=3 || pal>=pv_room.tim[material].colors)continue;
                PvCorner v[4];
                unsigned n=0;
                for(;n<4;n++){
                    unsigned idx=p[12+n];
                    if(idx>=h[1])break;
                    float x=(int16_t)pv_u16(xy+4*idx)-105.f;
                    float y=(int16_t)pv_u16(xy+4*idx+2)+431.f;
                    float z=(int16_t)pv_u16(zs+2*idx)-483.f;
                    float vx=-.616f*x+.788f*z,forward=-.788f*x-.616f*z;
                    float vy=.992f*y-.124f*forward,vz=.992f*forward+.124f*y;
                    if(vz<40.f)break;
                    float scale=263.f/vz,delta=11.f*scale-4.5f;
                    if(delta>3.5f)delta=3.5f;
                    unsigned uv=n==3?10:n*4;
                    v[n]=(PvCorner){200.f+scale*vx+eye*delta,120.f+scale*vy,
                                    1.f/vz,p[uv]/vz,p[uv+1]/vz};
                }
                if(n>=3)pv_triangle(r,&pv_room.tim[material],pal,v[0],v[1],v[2]);
                if(n==4)pv_triangle(r,&pv_room.tim[material],pal,v[1],v[3],v[2]);
            }
        }
    }
    return remaining<2400;
}
static bool pv_row(void *ctx,unsigned y,uint8_t *rgba,unsigned width)
{
    memset(rgba,0,width*4);
    if(y<PV_H && width>=PV_W)memcpy(rgba,((PvRaster*)ctx)->rgb[y],PV_W*4);
    return true;
}
/* Prepare only between GPU frames. Cache the static pair until the physical
 * slider changes. No CPU rendering or resource reads during gameplay. */
static void pv_prepare(void)
{
    if(!game_text_preview || !renderer.display) {
        if(pv_room.loaded){
            for(int i=0;i<4;i++)free(pv_room.files[i].data);
            for(int i=0;i<2;i++)render3ds_texture_destroy(pv_room.eyes[i]);
            memset(&pv_room,0,sizeof(pv_room));
        }
        return;
    }
    if(!pv_room.loaded){
        pv_room.loaded=pv_load_room()?1:-1;
        pv_room.step=-1;
    }
    if(pv_room.loaded<0)return;
    float slider=game3ds_is_new?osGet3DSliderState():0.f;
    int step=slider>0.f?(int)(slider*16.f+.5f):0;
    if(slider>0.f && !step)step=1;
    if(step==pv_room.step)return;
    PvRaster *r=malloc(sizeof(*r));
    if(!r){pv_room.loaded=-1;return;}
    for(int i=0;i<=(step>0);i++){
        if(!pv_render_room(r,(i?-step:step)/16.f)){pv_room.loaded=-1;break;}
        Render3dsTexture **tex=&pv_room.eyes[i];
        if(!*tex)*tex=render3ds_texture_create_rows(512,256,pv_row,r,NULL,NULL);
        else if(!render3ds_texture_update_rows(*tex,pv_row,r)){pv_room.loaded=-1;break;}
        if(!*tex){pv_room.loaded=-1;break;}
    }
    free(r);
    pv_room.step=step;
}
