// Verify shared wide display and center crop against two independent resolves.
#include "psx_readback_region.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t color[1024*512],mask[1024*512];
static uint16_t native[400*240],page[1024*240],ref[1024*240],wide[400*240];
int main(void)
{
    unsigned seed=13579,cases=0;
    for(unsigned i=0;i<1024*512;i++) {
        color[i]=(seed=seed*1664525u+1013904223u);
        if(i%11==0)color[i]=0;
        mask[i]=i%3?0:1u<<(i%32);
    }
    for(unsigned pitch=512;pitch<=1024;pitch*=2)
    for(unsigned width=320;width<=400;width+=8)
    for(unsigned h=224;h<=240;h+=16) {
        PsxResolveRegion full={0,0,width,240,width,240,0,0,width,240};
        memset(native,0xcc,sizeof(native));memset(wide,0xcc,sizeof(wide));
        assert(psx_resolve_native(color,mask,pitch,&full,native,400));
        psx_resolve_region(color,mask,pitch,&full,wide,400);
        assert(!memcmp(wide,native,sizeof(wide)));
        for(unsigned crop=0;crop<2;crop++) {
            unsigned x=crop?(width-320)/2:0,w=crop?320:width;
            PsxResolveRegion r={x,0,w,240,320,h,0,0,320,h};
            memset(ref,0xcc,sizeof(ref));memset(page,0xcc,sizeof(page));
            psx_resolve_region(color,mask,pitch,&r,ref,1024);
            psx_page_from_native(native+x,400,w,240,page,1024,320,h);
            assert(!memcmp(page,ref,sizeof(page)));
            ++cases;
            memset(page,0xcc,sizeof(page));
            int scaled=psx_resolve_wide(color,mask,pitch,&r,page,1024);
            assert(scaled==(!crop && width==400));
            if(scaled) {
                assert(!memcmp(page,ref,sizeof(page)));
                assert(psx_check_wide(color,mask,pitch,r,page,1024));
                page[(h-1)*1024+319]^=0x8000;
                assert(!psx_check_wide(color,mask,pitch,r,page,1024));
            }
            ++cases;
        }
        for(unsigned x=0;x<17;x++) {
            PsxResolveRegion r={x,3,300,224,300,224,8,2,288,208};
            memset(ref,0xcc,sizeof(ref));memset(page,0xcc,sizeof(page));
            psx_resolve_region(color,mask,pitch,&r,ref,1024);
            int fast=psx_resolve_native(color,mask,pitch,&r,page,1024);
            assert(fast==(x%8==0));
            if(fast)assert(!memcmp(page,ref,sizeof(page)));
            ++cases;
        }
    }
    printf("PASS %u cases including tiled mask, STP black, wide sampling and crop guards\n",cases);
}
