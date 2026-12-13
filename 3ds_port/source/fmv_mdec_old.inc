/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Old 3DS video worker, single decode owner. The New 3DS and desktop
 * decoders keep their original RGB layout and implementation. */

/* The longest codes all start with at least six zero bits. A secondary
 * 4 KiB table replaces a linear search over 111 run/level pairs. */
static vlc_lut_entry_t old_long[1024];
static void old_vlc_init(void)
{
    static int ready;
    if(ready)return;
    build_vlc_lut();
    for(unsigned i=0;i<MPEG12_RL_NB_ELEMS;i++) {
        unsigned n=s_vlc_code[i][1];
        if(n<=9)continue;
        unsigned base=(unsigned)s_vlc_code[i][0]<<(16-n);
        for(unsigned j=0;j<(1u<<(16-n));j++)
            old_long[base+j]=(vlc_lut_entry_t){s_vlc_run[i],s_vlc_level[i],n,0};
    }
    ready=1;
}

/* Source is a sequence of little-endian halfwords, read MSB first.
 * Only even frame sizes are admitted. Peek zero-pads, skip rejects
 * truncated symbols, including a missing sign bit or EOB. */
static inline unsigned old_peek(bitreader_t *b)
{
    if(b->cache_bits<16 && b->byte_pos<b->len_bytes) {
        const uint8_t *p=b->data+b->byte_pos;
        b->cache|=((unsigned)p[0]+((unsigned)p[1]<<8))<<(16-b->cache_bits);
        b->cache_bits+=16;
        b->byte_pos+=2;
    }
    return b->cache>>16;
}
static inline int old_take(bitreader_t *b,int n)
{
    if(b->cache_bits<n)return 0;
    b->cache_bits-=n;
    b->cache<<=n;
    return 1;
}

static inline int16_t old_sample(int64_t sum)
{
    /* The 9-bit signed wrap precedes clamping on PS1. */
    unsigned bits=(unsigned)((sum+INT64_C(0x80000000))>>32)&511u;
    return (int16_t)clampi((int)(bits^256u)-256,-128,127);
}

/* Exact separable inverse transform. In rows y and 7-y, even
 * frequencies have equal weights and odd ones opposite weights.
 * The first pass is bounded by 8*1024*32768. Only the second
 * requires 64-bit products. No intermediate rounding. */
#define OLD_IDCT_ROW(T,P,H,STORE) do { \
    T a=(T)((P(0))+(P(4)))*23170; \
    T b=(T)((P(0))-(P(4)))*23170; \
    T c=(T)P(2)*30274+(T)P(6)*12540; \
    T d=(T)P(2)*12540-(T)P(6)*30274; \
    T o0=(T)P(1)*32138+(T)P(3)*27246; \
    T o1=(T)P(1)*27246-(T)P(3)*6393; \
    T o2=(T)P(1)*18205-(T)P(3)*32138; \
    T o3=(T)P(1)*6393-(T)P(3)*18205; \
    if((H)>4) { \
        o0+=(T)P(5)*18205+(T)P(7)*6393; \
        o1-=(T)P(5)*32138+(T)P(7)*18205; \
        o2+=(T)P(5)*6393+(T)P(7)*27246; \
        o3+=(T)P(5)*27246-(T)P(7)*32138; \
    } \
    STORE(0,a+c+o0); STORE(7,a+c-o0); \
    STORE(1,b+d+o1); STORE(6,b+d-o1); \
    STORE(2,b-d+o2); STORE(5,b-d-o2); \
    STORE(3,a-c+o3); STORE(4,a-c-o3); \
} while(0)

static inline void old_uniform(int16_t *dst,int dc)
{
    int16_t s=old_sample((int64_t)dc*23170*23170);
    for(unsigned k=0;k<64;k++)dst[k]=s;
}

static void old_idct(int16_t *blk,const uint8_t height[8],unsigned width)
{
    int32_t tmp[64];
    for(unsigned x=0;x<8;x++) {
        if(height[x]<2) {
            int v=blk[x]*23170;
            for(unsigned y=0;y<8;y++)tmp[y*8+x]=v;
            continue;
        }
#define OLD_COL(k) (blk[(k)*8+x])
#define OLD_FIRST(k,v) tmp[(k)*8+x]=(v)
        OLD_IDCT_ROW(int32_t,OLD_COL,height[x],OLD_FIRST);
#undef OLD_COL
#undef OLD_FIRST
    }
    for(unsigned y=0;y<8;y++) {
        int32_t *p=tmp+y*8;
        int16_t *out=blk+y*8;
        if(width==1) {
            int16_t s=old_sample((int64_t)p[0]*23170);
            for(unsigned k=0;k<8;k++)out[k]=s;
            continue;
        }
#define OLD_ROW(k) (p[k])
#define OLD_SECOND(k,v) out[k]=old_sample(v)
        OLD_IDCT_ROW(int64_t,OLD_ROW,width,OLD_SECOND);
#undef OLD_ROW
#undef OLD_SECOND
    }
}
#undef OLD_IDCT_ROW

static int old_decode_block(bitreader_t *b,int16_t *blk,int q)
{
    unsigned v=old_peek(b);
    int dc=2*((int)((v>>6)^512u)-512);
    if((v&48u)==32u) {
        if(!old_take(b,12))return 0;
        old_uniform(blk,dc);
        return 1;
    }
    if(!old_take(b,10))return 0;
    memset(blk,0,64*sizeof(*blk));
    blk[0]=(int16_t)dc;
    uint8_t height[8]={1};
    unsigned width=1,pos=0;
    for(;;) {
        unsigned peek=old_peek(b);
        vlc_lut_entry_t e=s_vlc_lut[peek>>7];
        if(e.flags&0x80) {
            if(peek>=1024)return 0;
            e=old_long[peek];
        }
        if(!e.bits || !old_take(b,e.bits))return 0;
        if(e.flags&2)break;
        int level;
        if(e.flags&1) {
            unsigned payload=old_peek(b);
            if(!old_take(b,16))return 0;
            pos+=(payload>>10)+1u;
            level=(int)((payload&1023u)^512u)-512;
        } else {
            if(!b->cache_bits)old_peek(b);
            unsigned sign=b->cache>>31;
            if(!old_take(b,1))return 0;
            pos+=e.run+1;
            level=sign?-e.level:e.level;
        }
        if(pos>63)return 0;
        unsigned j=s_zigzag[pos],x=j&7,y=j>>3;
        int scaled=level*q*s_intra_matrix[j];
        int dq=scaled>>3;
        if(e.flags&1) {
            int odd=((abs(scaled)>>3)-1)|1;
            dq=scaled<0?-odd:odd;
        }
        blk[j]=(int16_t)clampi(dq,-1024,1023);
        if(width<=x)width=x+1;
        if(height[x]<=y)height[x]=y+1;
    }
    old_idct(blk,height,width);
    return 1;
}

/* Truncation toward zero matches the reference float coefficients on
 * all 65536 signed Cr,Cb pairs. Check exhaustively in tests/old_mdec.c. */
static inline void old_chroma(int cr,int cb,int *r,int *g,int *b)
{
    *r=11485*cr/8192;
    *g=(-360396*cb-748997*cr)/1048576;
    *b=3629*cb/2048;
}
static inline void old_bgr(uint8_t *out,int y,int r,int g,int b,unsigned flip)
{
    out[0]=(uint8_t)(clampi(y+b,0,255)^flip);
    out[1]=(uint8_t)(clampi(y+g,0,255)^flip);
    out[2]=(uint8_t)(clampi(y+r,0,255)^flip);
}
static void old_tile(uint8_t *dst,const int16_t *cr,const int16_t *cb,
                     const int16_t *luma,unsigned flip)
{
    /* dst points at the bottom-left sample of this tile. The frame
     * is already in top-screen column-major BGR, with no RGB staging. */
    for(unsigned x=0;x<8;x+=2)for(unsigned y=0;y<8;y+=2) {
        unsigned i=(x/2)+(y/2)*8;
        int r,g,b;
        old_chroma(cr[i],cb[i],&r,&g,&b);
        const int16_t *p=luma+x+y*8;
        uint8_t *out=dst+(x*208+6-y)*3;
        old_bgr(out,p[8]+128,r,g,b,flip);
        old_bgr(out+3,p[0]+128,r,g,b,flip);
        old_bgr(out+208*3,p[9]+128,r,g,b,flip);
        old_bgr(out+208*3+3,p[1]+128,r,g,b,flip);
    }
}

int mdec_decode_frame_old(mdec_ctx_t *ctx,const uint8_t *src,size_t bytes,uint8_t *bgr)
{
    if(!ctx || !src || !bgr || bytes<8 || (bytes&1) ||
       ctx->width!=320 || ctx->height!=208)return -1;
    int q=src[4]+256*src[5];
    if(src[2] || src[3]!=0x38 || q<1 || q>63 || src[6]!=2 || src[7])return -1;
    old_vlc_init();
    bitreader_t br;
    br_init(&br,src+8,bytes-8);
    for(unsigned x=0;x<320;x+=16)for(unsigned y=0;y<208;y+=16) {
        int16_t cr[64],cb[64],luma[64];
        if(!old_decode_block(&br,cr,q) || !old_decode_block(&br,cb,q))return -1;
        for(unsigned i=0;i<4;i++) {
            if(!old_decode_block(&br,luma,q))return -1;
            unsigned u=(i&1)*8,v=(i>>1)*8,chroma=(u+8*v)/2;
            uint8_t *dst=bgr+((x+u)*208+200-y-v)*3;
            old_tile(dst,cr+chroma,cb+chroma,luma,ctx->output_signed?128:0);
        }
    }
    return 260;
}
