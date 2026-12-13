// Classify both PS1 halves on their integer pixel
// grid before projecting any color or UV. A center at x+.5 is <= L iff x<L.
static inline void old_polygon(const uint32_t *words,unsigned code,unsigned len,int folded,const uint16_t *sz)
{
    const unsigned points=(code&8)?4:3,lit=(code&16)!=0,tex=(code&4)!=0;
    const unsigned stride=1+tex+lit;
    if(len!=1+points*(1+tex)+(lit?points-1:0))
        game3ds_halt(425,"polygon length",(code<<16)|len);
    unsigned clut=0;
    if(tex) {
        clut=words[2]>>16;
        // The next command sees this page even if both halves are clipped.
        page=(words[2+stride]>>16)&511;
    }
    const unsigned blend=(code&2)?1+((page>>5)&3):0;
    int x[4],y[4],clip[4];
    game3ds_gpu_clip(clip,clip+1,clip+2,clip+3);
    // A tall inventory target halves Y before the half-pixel offset.
    // Keep size checks on the PSX grid and transform only clip limits.
    int top=folded?clip[1]*2:clip[1],bottom=folded?clip[3]*2-1:clip[3];
    int dx=draw.ofs[0]+plan.x,dy=draw.ofs[1]-draw_origin_y+(folded?2*plan.y:plan.y);
    for(unsigned i=0;i<points;i++) {
        unsigned xy=words[1+i*stride];
        x[i]=game_screen_signed11(xy)+dx;
        y[i]=game_screen_signed11(xy>>16)+dy;
    }
    int margin=sz?5:0;
    unsigned halves=0;
    for(unsigned k=0;k<points-2;k++) {
        unsigned i=k*3;
        int l=x[1]<x[2]?x[1]:x[2],r=x[1]>x[2]?x[1]:x[2];
        int t=y[1]<y[2]?y[1]:y[2],b=y[1]>y[2]?y[1]:y[2];
        if(x[i]<l)l=x[i];
        if(x[i]>r)r=x[i];
        if(y[i]<t)t=y[i];
        if(y[i]>b)b=y[i];
        if(r-l>1023 || b-t>511){++game3ds_gpu_oversize_triangles;continue;}
        if(draw.clip.w>0 && draw.clip.h>0 &&
           (r<clip[0]-margin || b<top || l>=clip[2]+margin || t>=bottom)) {
            ++game3ds_gpu_culled_triangles;continue;
        }
        halves|=1u<<k;
    }
    if(!halves)return;
    unsigned key=tex?page&0x19f:0;
    if(folded && (code&0xfc)==0x2c && clut==0x7fd3 && (page&0x19c)==0x10 &&
       y[1]-y[0]==24 && x[2]-x[0]==12)key|=GAME_STATUS_FONT_PAGE;
    if((key>>7)==2)clut=0;
    Render3dsVertex *out=old_polygon_span(halves==3?6:3,key,clut,tex,blend,clip);
    float alpha=blend==1?.5f:blend==4?.25f:1.f;
    // The second half uses corners 1,3,2. Expand shared corners only once.
    static const unsigned char order[3][4]={{0,1,2,0},{1,3,2,0},{0,1,2,3}};
    const unsigned char *src=order[halves-1];
    for(unsigned j=0;j<(halves==3?4u:3u);j++) {
        unsigned i=src[j],uv=tex?words[2+stride*i]:0;
        unsigned rgb=tex && (code&1)?0x808080:words[lit?stride*i:0];
        float scale=tex?128.f:255.f;
        // Preserve the rank in position.z. In the stereo variant only,
        // pack SZ and half alpha in one exactly representable f24 value.
        float a=alpha;
        if(sz && sz[i]) {
            unsigned z=sz[i];
            a=(float)(z>8192?8192:z)+alpha*.5f;
        }
        out[j==3?4:j]=(Render3dsVertex){
            x[i]+.5f,y[i]*(folded?.5f:1.f)+.5f,0,game_screen_uv(uv&255),1-game_screen_uv((uv>>8)&255),
            (rgb&255)/scale,((rgb>>8)&255)/scale,((rgb>>16)&255)/scale,a};
    }
    if(halves==3){out[3]=out[1];out[5]=out[2];}
}
