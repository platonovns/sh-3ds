/* Swap only the ISO filename in read buffers: no image writes or claim that
 * these synthetic labels reproduce the corresponding regional layouts. */
#include "sh_disc.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *replacement;
size_t __real_fread(void *,size_t,size_t,FILE *);
size_t __wrap_fread(void *p,size_t size,size_t count,FILE *f)
{
    size_t n=__real_fread(p,size,count,f), bytes=size*n;
    const char name[]="SLUS_007.07;1";
    for(size_t i=0;i+sizeof(name)-1<=bytes;i++)
        if(!memcmp((unsigned char *)p+i,name,sizeof(name)-1))
            memcpy((unsigned char *)p+i,replacement,sizeof(name)-1);
    return n;
}
int main(int argc,char **argv)
{
    assert(argc==3); PsxDisc d;
    assert(PsxDisc_Open(&d,argv[1],argv[2])==PD_OK);
    const char *names[]={"SLES_015.14;1","SLPM_861.92;1","SLPM_864.98;1","SLPM_870.29;1"};
    const char *labels[]={"PAL SLES-01514", "NTSC-J SLPM-86192", "NTSC-J SLPM-86498", "NTSC-J SLPM-87029"};
    for(unsigned i=0;i<4;i++) {
        ShDisc sh; replacement=names[i];
        assert(ShDisc_Init(&sh,&d)==PD_UNSUPPORTED);
        assert(strstr(sh.detected,labels[i]) && !sh.supported);
    }
    PsxDisc_Close(&d); puts("PASS: regional labels are rejected safely"); return 0;
}
