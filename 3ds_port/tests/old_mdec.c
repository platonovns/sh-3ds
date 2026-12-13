/* SPDX-License-Identifier: GPL-3.0-or-later */
/* From 3ds_port after tools/prepare_audio.py:
 * cc -O2 -Iinclude tests/old_mdec.c source/fmv_stream.c source/psx_disc.c \
 *   source/sh_disc.c build/audio/xa_decode.c -o /tmp/old_mdec
 * /tmp/old_mdec [sh1.bin sh1.cue [all]]
 * Only numerical diagnostics are written. */
#include "fmv_stream.h"
#define FMV_OLD_TEST
#include "../source/fmv_mdec.c"
#include <assert.h>
#include <time.h>

static unsigned seed=0x185734u;
static unsigned sample(void){return seed=1664525u*seed+1013904223u;}
static void units(void)
{
    old_vlc_init();
    for(unsigned i=0;i<65536;i++) {
        vlc_lut_entry_t e=s_vlc_lut[i>>7];
        if(!(e.flags&128))continue;
        int valid=0;
        for(int j=0;j<MPEG12_RL_NB_ELEMS;j++) {
            int bits=s_vlc_code[j][1];
            if(bits>9 && (i>>(16-bits))==s_vlc_code[j][0]) {
                assert(i<1024 && old_long[i].run==s_vlc_run[j] &&
                       old_long[i].level==s_vlc_level[j] && old_long[i].bits==bits);
                valid=1;break;
            }
        }
        if(!valid)assert(i>=1024 || !old_long[i].bits);
    }
    for(int cb=-128;cb<128;cb++)for(int cr=-128;cr<128;cr++) {
        int r,g,b;old_chroma(cr,cb,&r,&g,&b);
        assert(r==(int)(1.4020f*cr));
        assert(g==(int)(-0.3437f*cb+-0.7143f*cr));
        assert(b==(int)(1.7720f*cb));
    }
    for(unsigned k=0;k<20000;k++) {
        int16_t a[64]={0},b[64];uint8_t height[8]={0};
        unsigned width=1;
        for(unsigned j=0;j<64;j++)if((sample()>>24)<k%257) {
            unsigned x=j%8;
            a[j]=(int)(sample()>>21)-1024;
            if(width<=x)width=x+1;
            height[x]=1+j/8;
        }
        memcpy(b,a,sizeof(a));
        idct_block(a);old_idct(b,height,width);
        assert(!memcmp(a,b,sizeof(a)));
    }
    for(unsigned k=0;k<30000;k++) {
        uint8_t input[128];unsigned size=(sample()>>26)*2;
        for(unsigned j=0;j<size;j++)input[j]=sample()>>24;
        int16_t a[64],b[64];bitreader_t x,y;
        br_init(&x,input,size);br_init(&y,input,size);
        int q=1+sample()%63;
        int good=decode_block_intra(&x,a,q,2,s_intra_matrix)==0;
        assert(old_decode_block(&y,b,q)==good);
        if(good) {
            assert(x.byte_pos*8-x.cache_bits==y.byte_pos*8-y.cache_bits);
            idct_block(a);assert(!memcmp(a,b,sizeof(a)));
        }
    }
    puts("PASS VLC prefixes, 65536 chroma pairs, 20000 IDCT blocks and 30000 VLC inputs");
}

int main(int argc,char **argv)
{
    units();if(argc==1)return 0;
    assert(argc==3 || (argc==4 && !strcmp(argv[3],"all")));
    PsxDisc disc;ShDisc sh;
    assert(!PsxDisc_Open(&disc,argv[1],argv[2]) && !ShDisc_Init(&sh,&disc));
    FmvStream *s=malloc(sizeof(*s));
    uint8_t *rgb=malloc(FMV_RGB_BYTES),*storage=malloc(FMV_RGB_BYTES+32);
    assert(s && rgb && storage);
    uint8_t *bgr=storage+16;
    static const unsigned lengths[]={2067,2067,350,119,257,249,314,209,150,304,173,
        359,485,193,378,330,1618,234,159,1421,1424};
    double elapsed[2]={0};
    unsigned pairs=0;
    mdec_ctx_t ctx;mdec_init(&ctx,320,208);
    for(unsigned id=2053;id<=2073;id++) {
        FmvEntry entry;unsigned n=lengths[id-2053];
        assert(!fmv_entry(&sh,id,n,&entry));
        fmv_stream_init(s,&disc,&entry);
        for(unsigned frame=1;frame<=n;frame++) {
            if(argc!=4 && frame!=1 && frame!=n/2 && frame!=n)continue;
            if(argc!=4){s->frame=frame-1;s->cursor=(frame-1)*10;}
            unsigned no,bytes;
            assert(fmv_next_frame(s,NULL,NULL,&no,&bytes)==1 && no==frame);
            assert(mdec_decode_frame_old(&ctx,s->bits,8,bgr)<0);
            assert(mdec_decode_frame_old(&ctx,s->bits,bytes-1,bgr)<0);
            memset(storage,0xa5,FMV_RGB_BYTES+32);
            ctx.output_signed=argc==3 && frame==n/2;
            for(int j=0;j<2;j++) {
                int mode=j^(frame&1);
                clock_t start=clock();
                int count=mode?mdec_decode_frame_old(&ctx,s->bits,bytes,bgr):
                               mdec_decode_frame(&ctx,s->bits,bytes,rgb);
                elapsed[mode]+=(double)(clock()-start);
                if(count!=260){fprintf(stderr,"decode %s frame %u mode %d\n",entry.name,no,mode);return 1;}
            }
            for(unsigned k=0;k<16;k++)assert(storage[k]==0xa5 && bgr[FMV_RGB_BYTES+k]==0xa5);
            for(unsigned x=0;x<320;x++)for(unsigned y=0;y<208;y++) {
                const uint8_t *a=rgb+3*(y*320+x),*b=bgr+3*(x*208+207-y);
                if(a[0]!=b[2] || a[1]!=b[1] || a[2]!=b[0]) {
                    fprintf(stderr,"%s frame %u mismatch %u,%u\n",entry.name,no,x,y);return 2;
                }
            }
            ++pairs;
        }
    }
    printf("PASS %u frames match after BGR rotation, host ms/frame %.4f -> %.4f\n",
           pairs,elapsed[0]*1000/CLOCKS_PER_SEC/pairs,elapsed[1]*1000/CLOCKS_PER_SEC/pairs);
    PsxDisc_Close(&disc);free(s);free(storage);free(rgb);
    return 0;
}
