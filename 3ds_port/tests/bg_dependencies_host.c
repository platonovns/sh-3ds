/* Optional local-disc integration test. From 3ds_port:
 * cc -Iinclude tests/bg_dependencies_host.c source/psx_disc.c -o /tmp/bgtest
 * /tmp/bgtest /path/to/USA/sh1.bin */
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include "psx_disc.h"
typedef struct {unsigned startSector, blockCount, pathIdx, name0123, name4567, type;} s_FileInfo;
#define KEY(a,b,c,d) (((a)-32u)|(((b)-32u)<<6)|(((c)-32u)<<12)|(((d)-32u)<<18))
#define FN(a,b,c,d,e,f,g,h) KEY(a,b,c,d),KEY(e,f,g,h)
static const s_FileInfo g_FileTable[]={
#include "../../src/main/filetable.c.USA.inc"
};
enum { FILE_ITEM_TIM01_TIM=1508,FILE_ITEM_TIM07_TIM=1514,FileType_Tim=0,FileType_Plm=5,FileType_Ipd=6,FS_FILE_COUNT=sizeof(g_FileTable)/sizeof(g_FileTable[0]) };
static uint64_t game3ds_ticks(void){return 0;}
#include "../source/bg_dependencies.inc"

int main(int argc,char **argv)
{
    assert(argc==2);
    PsxDisc d={.file=fopen(argv[1],"rb")};
    assert(d.file && !fseek(d.file,0,SEEK_END));
    d.sectors=ftell(d.file)/PSX_RAW_BYTES;
    const unsigned prefix=KEY('S','P','U',' ');
    unsigned lo=g_FileTable[913].startSector,hi=g_FileTable[976].startSector+(g_FileTable[976].blockCount+7)/8;
    assert(!PsxDisc_CacheRange(&d,lo,hi-lo));
    uint8_t sample[8];
    assert(bg_field(&d,&g_FileTable[913],2046,sample,8));
    assert(!memcmp(sample,d.raw_cache+24+2046,2) && !memcmp(sample+2,d.raw_cache+2352+24,6));
    assert(!bg_field(&d,&g_FileTable[913],UINT32_MAX,sample,8));
    uint8_t saved[4];
    memcpy(saved,d.raw_cache+28,4);
    memset(d.raw_cache+28,255,4);
    uint8_t wanted[FS_FILE_COUNT]={0};
    bg_collect(&d,&g_FileTable[913],wanted);
    for(unsigned i=0;i<FS_FILE_COUNT;i++)assert(!wanted[i]);
    memcpy(d.raw_cache+28,saved,4);
    bg_dep_load(&d,prefix,0);
    assert(!bg_dep.count && bg_dep.skipped==19);
    bg_dep_load(&d,prefix,BG_DEP_BYTES);
    assert(bg_dep.count==19 && bg_dep.bytes==299*PSX_RAW_BYTES && !bg_dep.skipped);
    assert(!d.sequential_position_valid);
    unsigned found=0;
    for(unsigned i=0;i<bg_dep.count;i++) {
        unsigned id=bg_dep.entry[i].file,n=bg_dep.entry[i].sectors,lba=bg_dep.entry[i].lba;
        found+=id==858 || id==859 || id==864 || id==869 || id==870;
        unsigned char *dst=malloc(n*PSX_DATA_BYTES);
        assert(dst && !bg_dep_read(id,lba+1,n,dst) && !bg_dep_read(id,lba,n+1,dst));
        assert(bg_dep_read(id,lba,n,dst));
        for(unsigned j=0;j<n;j++) {
            uint8_t sector[PSX_DATA_BYTES];
            assert(!PsxDisc_ReadDataSector(&d,lba+j,sector));
            assert(!memcmp(dst+j*PSX_DATA_BYTES,sector,PSX_DATA_BYTES));
        }
        free(dst);
    }
    assert(found==5 && bg_dep.hit_sectors==299);
    bg_dep_clear();
    assert(!bg_dep_read(858,g_FileTable[858].startSector,17,NULL));
    /* Failed optional prefetch must not disturb the primary map cache. */
    unsigned actual=d.sectors;
    d.sectors=1;
    bg_dep_load(&d,prefix,BG_DEP_BYTES);
    assert(!bg_dep.count && bg_dep.skipped==19);
    d.sectors=actual;
    assert(!PsxDisc_ReadDataSector(&d,lo,d.scratch));
    bg_dep_clear();
    unsigned dr=KEY('D','R',' ',' ');
    assert(!bg_short_range(KEY('H','U',' ',' '),&lo,&hi));
    assert(!bg_short_range(KEY('S','C',' ',' '),&lo,&hi));
    assert(bg_short_range(dr,&lo,&hi)==17 && lo==0x1022 && hi==0x120f);
    assert(!PsxDisc_CacheRange(&d,lo,hi-lo));
    bg_dep_load(&d,dr,BG_DEP_BYTES);
    assert(bg_dep.count==4 && !bg_dep.skipped);
    unsigned ids[]={224,228,229,235,236,239,240};
    uint8_t expected[2048],got[2048];
    PsxDisc uncached={.file=d.file,.sectors=d.sectors};
    unsigned hits=d.cache_hits;
    for(unsigned i=0;i<sizeof(ids)/sizeof(*ids);i++) {
        const s_FileInfo *f=&g_FileTable[ids[i]];
        for(unsigned j=0;j<(f->blockCount+7)/8;j++) {
            assert(!PsxDisc_ReadDataSector(&uncached,f->startSector+j,expected));
            assert(!PsxDisc_ReadDataSector(&d,f->startSector+j,got));
            assert(!memcmp(expected,got,2048));
            assert(++hits==d.cache_hits);
        }
    }
    item_preload(&d,1);
    assert(!item_pages.raw);
    item_preload(&d,256*1024);
    assert(item_pages.bytes==111*2352);
    uint8_t atlas[17*2048];
    uncached.sequential_position_valid=0;
    for(unsigned id=1508;id<=1514;id++) {
        const s_FileInfo *f=&g_FileTable[id];
        unsigned n=(f->blockCount+7)/8;
        assert(!item_read(id,f->startSector+1,n,atlas));
        assert(!item_read(id,f->startSector,n+1,atlas));
        assert(item_read(id,f->startSector,n,atlas));
        for(unsigned j=0;j<n;j++) {
            assert(!PsxDisc_ReadDataSector(&uncached,f->startSector+j,expected));
            assert(!memcmp(atlas+j*2048,expected,2048));
        }
    }
    item_preload(&d,0);
    assert(item_pages.hits==7);
    item_clear();
    assert(!item_read(1514,g_FileTable[1514].startSector,9,atlas));
    bg_dep_clear();
    puts("PASS DR 17 chunks, 7 stall IDs, 4 material deps, 111 item sectors, budget, cache lifetime");
    PsxDisc_Close(&d);
    puts("PASS 19 TIM files, 299 sectors including padding, 5 stall IDs, bounds, budget and fallback");
}
