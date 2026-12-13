#ifndef SH_PSX_READBACK_REGION_H
#define SH_PSX_READBACK_REGION_H
#include <stdint.h>
#include <stddef.h>
/* Exactly the R5 nearest RGB5/stencil resolve, factored by row/column. Crops
 * retain the full logical sample phase; scaling a rounded crop independently
 * would choose different pixels at 400 -> 320 and interlaced field ratios. */
typedef struct {unsigned x,y,width,height,logical_width,logical_height;
    unsigned crop_x,crop_y,crop_width,crop_height;} PsxResolveRegion;
static inline void psx_resolve_region(const uint32_t *color,const uint32_t *mask,
    unsigned physical_width,const PsxResolveRegion *r,uint16_t *out,unsigned stride)
{
    static const unsigned spread[8]={0,1,4,5,16,17,20,21};
    struct {uint16_t x,column;} columns[1024];
    for(unsigned i=0;i<r->crop_width;i++) {
        unsigned x=r->x+(r->crop_x+i)*r->width/r->logical_width;
        columns[i].x=x;columns[i].column=(x>>3)*64+spread[x&7];
    }
    for(unsigned j=0;j<r->crop_height;j++) {
        unsigned y=511-(r->y+(r->crop_y+j)*r->height/r->logical_height);
        unsigned row=(y>>3)*(physical_width>>3)*64+2*spread[y&7];
        const uint32_t *colors=color+y*physical_width;
        for(unsigned i=0;i<r->crop_width;i++) {
            uint32_t c=colors[columns[i].x],stencil=mask[row+columns[i].column];
            out[j*stride+i]=((c>>27)&31)|(((c>>19)&31)<<5)|(((c>>11)&31)<<10)|(stencil?0x8000:0);
        }
    }
}

/* The native surface has linear color and tiled stencil. Consume eight
 * consecutive pixels from the same tile, preserving the full-word stencil
 * predicate (including black with STP). All other layouts use the oracle. */
static inline int psx_resolve_native(const uint32_t *color,const uint32_t *mask,
    unsigned pitch,const PsxResolveRegion *r,uint16_t *out,unsigned stride)
{
    if(r->width!=r->logical_width || r->height!=r->logical_height ||
       ((r->x+r->crop_x)|r->crop_width)&7u)return 0;
    static const unsigned row_offset[]={0,2,8,10,32,34,40,42};
    for(unsigned j=0;j<r->crop_height;j++) {
        unsigned y=511-(r->y+r->crop_y+j),x=r->x+r->crop_x;
        const uint32_t *c=color+y*pitch+x;
        const uint32_t *m=mask+(y&~7u)*pitch+row_offset[y&7]+x*8;
        uint16_t *d=out+j*stride;
        for(unsigned i=0;i<r->crop_width;i+=8,c+=8,d+=8) {
            const uint32_t *tile=m+i*8;
#define SH_PIXEL(k,t) d[k]=(c[k]>>27)|((c[k]>>14)&0x3e0)|((c[k]>>1)&0x7c00)|(tile[t]?0x8000:0)
            SH_PIXEL(0,0); SH_PIXEL(1,1); SH_PIXEL(2,4); SH_PIXEL(3,5);
            SH_PIXEL(4,16); SH_PIXEL(5,17); SH_PIXEL(6,20); SH_PIXEL(7,21);
#undef SH_PIXEL
        }
    }
    return 1;
}

/* Nearest-neighbor selection commutes with RGB5 + stencil packing.
 * The canonical page and native snapshot share exactly one capture.
 * A VRAM target takes the central crop. A wide display takes the same
 * full-frame sample phase as psx_resolve_region, including 240 -> 224. */
static inline void psx_page_from_native(const uint16_t *src,unsigned src_stride,
    unsigned width,unsigned height,uint16_t *out,unsigned stride,unsigned w,unsigned h)
{
    unsigned short xmap[400];
    if(width!=w)for(unsigned x=0;x<w;++x)xmap[x]=x*width/w;
    for(unsigned y=0;y<h;++y) {
        const uint16_t *row=src+(y*height/h)*src_stride;
        if(width==w)__builtin_memcpy(out,row,w*sizeof(*out));
        else for(unsigned x=0;x<w;++x)out[x]=row[xmap[x]];
        out+=stride;
    }
}

typedef struct {
    unsigned src_w,src_h,dst_w,dst_h,calls,pixels,fast,checked,failed;
} OldResolveStats;
extern OldResolveStats old_rb;
extern unsigned old_scaled,old_check;

/* 400 -> 320 repeats after 40 source pixels (five complete stencil tiles).
 * Keep one tile band hot and write a 32-pixel span per row. The original
 * integer phase, Y flip and nonzero D24S8 test must match the general path. */
static inline int psx_resolve_wide(const uint32_t *color,const uint32_t *mask,
    unsigned pitch,const PsxResolveRegion *r,uint16_t *out,unsigned stride)
{
    if(r->x || r->y || r->crop_x || r->crop_y || r->width!=400 ||
       r->height!=240 || r->logical_width!=320 || r->crop_width!=320 ||
       r->crop_height!=r->logical_height ||
       (r->logical_height!=224 && r->logical_height!=240))return 0;
    static const unsigned offset[8]={0,2,8,10,32,34,40,42};
    for(unsigned first=0;first<r->logical_height;) {
        // floor(j * 240 / 224) = j + floor(j / 14).
        unsigned y[8],n=0;
        while(first+n<r->logical_height && n<8) {
            unsigned j=first+n;
            unsigned sy=511-j-(r->logical_height==224?j/14:0);
            if(n && (y[0]>>3)!=(sy>>3))break;
            y[n++]=sy;
        }
        for(unsigned block=0;block<10;block++) {
            for(unsigned k=0;k<n;k++) {
                const uint32_t *c=color+y[k]*pitch+40*block;
                const uint32_t *m=mask+(y[k]&~7u)*pitch+offset[y[k]&7]+320*block;
                uint16_t *d=out+(first+k)*stride+32*block;
#define SH_WIDE_PIXEL(i) do { \
    enum { sx=(i)*5/4, col=(sx/8)*64+(sx&1)+((sx&2)<<1)+((sx&4)<<2) }; \
    const uint32_t v=c[sx]; \
    d[i]=(v>>27)|((v>>14)&0x3e0)|((v>>1)&0x7c00)|(m[col]?0x8000:0); \
} while(0)
#define SH_WIDE_FOUR(i) SH_WIDE_PIXEL(i); SH_WIDE_PIXEL(i+1); SH_WIDE_PIXEL(i+2); SH_WIDE_PIXEL(i+3)
                SH_WIDE_FOUR(0);  SH_WIDE_FOUR(4);  SH_WIDE_FOUR(8);  SH_WIDE_FOUR(12);
                SH_WIDE_FOUR(16); SH_WIDE_FOUR(20); SH_WIDE_FOUR(24); SH_WIDE_FOUR(28);
#undef SH_WIDE_FOUR
#undef SH_WIDE_PIXEL
            }
        }
        first+=n;
    }
    return 1;
}

// Verify a single immutable capture in strips, with no second GPU transfer.
static inline int psx_check_wide(const uint32_t *color,const uint32_t *mask,
    unsigned pitch,PsxResolveRegion r,const uint16_t *out,unsigned stride)
{
    static uint16_t rows[8*320];
    for(r.crop_y=0;r.crop_y<r.logical_height;r.crop_y+=8) {
        r.crop_height=8;
        psx_resolve_region(color,mask,pitch,&r,rows,320);
        for(unsigned j=0;j<8;j++)
            if(__builtin_memcmp(rows+j*320,out+(r.crop_y+j)*stride,640))return 0;
    }
    return 1;
}
#endif
