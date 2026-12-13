/* Compile with -DSH_3DS_REGIONAL_DIAG and sh_disc, psx_disc, regional_table. */
#include "sh_disc.h"
#include "regional_table.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(int argc,char **argv)
{
    static unsigned char map[0xf9600-0xc9578];
    assert(argc>=3 && argc%2==1);
    for (int i=1;i<argc;i+=2) {
        PsxDisc disc;
        ShDisc sh;
        assert(!PsxDisc_Open(&disc,argv[i],argv[i+1]));
        assert(!ShDisc_Init(&sh,&disc));
        unsigned maps=0,missing=0;
        for (unsigned id=0;id<2074;id++) {
            ShDiscFile f;
            int rc=ShDisc_Resolve(&sh,id,&f);
            if (rc==PD_NOT_FOUND) missing++;
            else assert(!rc);
        }
        assert(missing==(sh.region==SH_TABLE_EUR?15:sh.region==SH_TABLE_USA && !sh.revision?2:0));
        for (sh.language=0;sh.language<(sh.region==SH_TABLE_EUR?5u:1u);sh.language++) {
            for (unsigned id=1995;id<=2037;id++) {
                ShDiscFile f;
                assert(!ShDisc_Resolve(&sh,id,&f) && f.bytes<=sizeof(map));
                assert(!ShDisc_Read(&sh,&f,0,map,f.bytes));
                if (ShDisc_BindMap(&sh,id-1995,map,f.bytes,sizeof(map))) {
                    fprintf(stderr,"%s lang %u: bad overlay %u\n",sh.detected,sh.language,id);
                    continue;
                }
                if (id==2037) {
                    const unsigned roots[]={0x800ec224,0x800ec26c,0x800ec2b4};
                    assert(!memcmp(map+0x18b8,roots,sizeof(roots)));
                    assert(!ShDisc_Read(&sh,&f,0,map,f.bytes));
                    memset(map+0x18b8,0xff,4);
                    assert(ShDisc_BindMap(&sh,42,map,f.bytes,sizeof(map))==PD_FORMAT);
                    assert(!ShDisc_Read(&sh,&f,0,map,f.bytes));
                }
                maps++;
                memset(map+0x34,0xff,4);
                assert(ShDisc_BindMap(&sh,id-1995,map,f.bytes,sizeof(map))!=PD_OK);
            }
        }
        printf("%s base=%08x missing=%u maps=%u\n",sh.detected,sh.overlay_link_base,missing,maps);
        assert(maps==43*sh.language);
        PsxDisc_Close(&disc);
    }
}
