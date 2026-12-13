/* Map tags cover the IPD files, but their LM materials may name TIMs from
 * another map. Discover these only from the already validated map cache.
 * Keep optional ranges separate from the primary map and STREAM.BIN. */
enum { BG_DEP_MAX=24, BG_DEP_BYTES=768*1024 };
static struct {
    struct { unsigned file, lba, sectors; uint8_t *raw; } entry[BG_DEP_MAX];
    unsigned count, bytes, hits, hit_sectors, skipped, prefix;
    uint64_t ticks;
} bg_dep;

/* Streaming maps with two-letter tags own a TAG_GLB.PLM. Bound their
 * range by the matching TAGxxxx.IPD names, so DR cannot pull in DRU.
 * Other two-letter interiors can be several MiB and remain on demand. */
static int bg_short_ipd(const s_FileInfo *f,unsigned prefix)
{
    return f->type==FileType_Ipd && (f->name0123&4095)==prefix && !(f->name4567>>12);
}
static unsigned bg_short_range(unsigned prefix,unsigned *lo,unsigned *hi)
{
    unsigned count=0,glb=0;
    *lo=UINT32_MAX;*hi=0;
    for(unsigned i=0;i<FS_FILE_COUNT;i++) {
        const s_FileInfo *f=&g_FileTable[i];
        if(f->pathIdx!=2 || !f->blockCount)continue;
        if(f->type==FileType_Plm && f->name0123==(prefix|(('_'-32u)<<12)|(('G'-32u)<<18)) &&
           f->name4567==(('L'-32u)|(('B'-32u)<<6)))glb=1;
        if(!bg_short_ipd(f,prefix))continue;
        unsigned end=f->startSector+(f->blockCount+7)/8;
        if(f->startSector<*lo)*lo=f->startSector;
        if(end>*hi)*hi=end;
        count++;
    }
    return glb && count && *hi-*lo<=(1536u*1024)/PSX_RAW_BYTES ? count:0;
}

/* GameFs_MapItemsModelLoad selects TIM01..06 and TIM07. Keep the adjacent
 * atlas pages across overlay changes. Preload at most once per mount except
 * when memory pressure evicts the pages. Original CdRead remains authoritative. */
static struct {
    uint8_t *raw;
    unsigned lba,bytes,hits;
    uint64_t ticks;
} item_pages;
static void item_clear(void)
{
    free(item_pages.raw);
    memset(&item_pages,0,sizeof(item_pages));
}
static void item_preload(PsxDisc *d,unsigned budget)
{
    if(item_pages.raw)return;
    unsigned first=g_FileTable[FILE_ITEM_TIM01_TIM].startSector,end=first;
    for(unsigned i=FILE_ITEM_TIM01_TIM;i<=FILE_ITEM_TIM07_TIM;i++) {
        const s_FileInfo *f=&g_FileTable[i];
        if(f->type!=FileType_Tim || f->pathIdx!=4 || f->startSector!=end || !f->blockCount)return;
        end+=(f->blockCount+7)/8;
    }
    unsigned n=end-first,bytes=n*PSX_RAW_BYTES;
    unsigned resident=d->cache_bytes+d->extra_bytes+bg_dep.bytes;
    if(bytes>256u*1024 || bytes>budget || resident+bytes>16u*1024*1024)return;
    uint64_t start=game3ds_ticks();
    PsxDisc view={.file=d->file,.sectors=d->sectors};
    d->sequential_position_valid=0;
    int rc=PsxDisc_CacheRange(&view,first,n);
    if(resident+view.cache_peak_bytes>d->cache_peak_bytes)d->cache_peak_bytes=resident+view.cache_peak_bytes;
    if(rc==PD_OK)for(unsigned j=0;j<n;j++)
        if(view.raw_cache[j*PSX_RAW_BYTES+18]&0x20){rc=PD_FORM2;break;}
    item_pages.ticks=game3ds_ticks()-start;
    if(rc!=PD_OK){free(view.raw_cache);return;}
    item_pages.raw=view.raw_cache;
    item_pages.lba=first;
    item_pages.bytes=bytes;
}
static int item_read(unsigned id,unsigned lba,unsigned sectors,void *data)
{
    if(!item_pages.raw || id<FILE_ITEM_TIM01_TIM || id>FILE_ITEM_TIM07_TIM)return 0;
    const s_FileInfo *f=&g_FileTable[id];
    if(f->startSector!=lba || (unsigned)(f->blockCount+7)/8!=sectors ||
       lba<item_pages.lba || lba-item_pages.lba+sectors>item_pages.bytes/PSX_RAW_BYTES)return 0;
    for(unsigned j=0;j<sectors;j++)
        memcpy((uint8_t*)data+j*PSX_DATA_BYTES,item_pages.raw+(lba-item_pages.lba+j)*PSX_RAW_BYTES+24,PSX_DATA_BYTES);
    item_pages.hits++;
    return 1;
}

static void bg_dep_clear(void)
{
    for(unsigned i=0;i<bg_dep.count;i++)free(bg_dep.entry[i].raw);
    memset(&bg_dep,0,sizeof(bg_dep));
}

/* Read an unaligned field in a MODE2/Form1 payload, including crossings
 * between raw sectors. Never chase pointers outside the IPD file. */
static int bg_field(const PsxDisc *d,const s_FileInfo *ipd,unsigned offset,void *out,unsigned n)
{
    unsigned bytes=ipd->blockCount*256u;
    if(offset>bytes || n>bytes-offset || ipd->startSector<d->cache_lba || !d->raw_cache)return 0;
    uint8_t *dst=out;
    while(n) {
        unsigned sector=ipd->startSector-d->cache_lba+offset/PSX_DATA_BYTES;
        unsigned pos=offset%PSX_DATA_BYTES,span=PSX_DATA_BYTES-pos;
        if(sector>=d->cache_sectors)return 0;
        const uint8_t *raw=d->raw_cache+(size_t)sector*PSX_RAW_BYTES;
        if(raw[18]&0x20)return 0;
        if(span>n)span=n;
        memcpy(dst,raw+24+pos,span);
        offset+=span;dst+=span;n-=span;
    }
    return 1;
}

static void bg_collect(const PsxDisc *d,const s_FileInfo *ipd,uint8_t *wanted)
{
    uint32_t lm,rel;
    uint8_t head[4];
    unsigned bytes=ipd->blockCount*256u;
    if(!bg_field(d,ipd,4,&lm,4) || lm>bytes ||
       !bg_field(d,ipd,lm,head,4) || head[0]!='0' || head[1]!=6 ||
       !bg_field(d,ipd,lm+4,&rel,4) || rel>bytes-lm ||
       head[3]>(bytes-lm-rel)/24)return;
    for(unsigned i=0;i<head[3];i++) {
        uint8_t name[8];
        if(!bg_field(d,ipd,lm+rel+i*24,name,8))return;
        unsigned key[2]={0,0};
        unsigned k=0;
        for(;k<8 && name[k];k++) {
            if(name[k]<32 || name[k]>95)break;
            key[k/4]|=(name[k]-32u)<<(6*(k%4));
        }
        if(!k || (k<8 && name[k]) || (key[0]&0x3ffff)==bg_dep.prefix)continue;
        for(unsigned id=0;id<FS_FILE_COUNT;id++) {
            const s_FileInfo *f=&g_FileTable[id];
            if(f->pathIdx==2 && f->type==FileType_Tim && f->blockCount &&
               f->name0123==key[0] && f->name4567==key[1]) {
                wanted[id]=1;
                break;
            }
        }
    }
}

static void bg_dep_load(PsxDisc *d,unsigned prefix,unsigned budget)
{
    if(bg_dep.count && bg_dep.prefix==prefix)return;
    bg_dep_clear();
    bg_dep.prefix=prefix;
    uint64_t start=game3ds_ticks();
    static uint8_t wanted[FS_FILE_COUNT];
    memset(wanted,0,sizeof(wanted));
    for(unsigned id=0;id<FS_FILE_COUNT;id++) {
        const s_FileInfo *f=&g_FileTable[id];
        if(f->pathIdx==2 && f->type==FileType_Ipd &&
           (prefix<4096?bg_short_ipd(f,prefix):(f->name0123&0x3ffff)==prefix))
            bg_collect(d,f,wanted);
    }
    unsigned resident=d->cache_bytes+d->extra_bytes+item_pages.bytes;
    if(budget>BG_DEP_BYTES)budget=BG_DEP_BYTES;
    for(unsigned id=0;id<FS_FILE_COUNT;id++)if(wanted[id]) {
        const s_FileInfo *f=&g_FileTable[id];
        unsigned lba=f->startSector,n=(f->blockCount+7)/8,bytes=n*PSX_RAW_BYTES;
        if(lba>=d->cache_lba && lba+n<=d->cache_lba+d->cache_sectors)continue;
        if(bg_dep.count==BG_DEP_MAX || bytes>budget-bg_dep.bytes ||
           resident+bg_dep.bytes+bytes>16u*1024*1024) {
            bg_dep.skipped++;
            continue;
        }
        /* Private, non-owning transport. CacheRange performs one bulk
         * read per <=32 sectors and checks every sync, MSF and subheader. */
        PsxDisc view={.file=d->file,.sectors=d->sectors};
        d->sequential_position_valid=0;
        int rc=PsxDisc_CacheRange(&view,lba,n);
        unsigned peak=resident+bg_dep.bytes+view.cache_peak_bytes;
        if(peak>d->cache_peak_bytes)d->cache_peak_bytes=peak;
        if(rc==PD_OK)for(unsigned j=0;j<n;j++)
            if(view.raw_cache[j*PSX_RAW_BYTES+18]&0x20){rc=PD_FORM2;break;}
        if(rc!=PD_OK){free(view.raw_cache);bg_dep.skipped++;continue;}
        unsigned i=bg_dep.count++;
        bg_dep.entry[i].file=id;
        bg_dep.entry[i].lba=lba;
        bg_dep.entry[i].sectors=n;
        bg_dep.entry[i].raw=view.raw_cache;
        bg_dep.bytes+=bytes;
    }
    bg_dep.ticks=game3ds_ticks()-start;
}

static int bg_dep_read(unsigned id,unsigned lba,unsigned sectors,void *data)
{
    for(unsigned i=0;i<bg_dep.count;i++) {
        if(id!=bg_dep.entry[i].file || lba!=bg_dep.entry[i].lba ||
           sectors!=bg_dep.entry[i].sectors)continue;
        for(unsigned j=0;j<sectors;j++)
            memcpy((uint8_t*)data+j*PSX_DATA_BYTES,bg_dep.entry[i].raw+j*PSX_RAW_BYTES+24,PSX_DATA_BYTES);
        bg_dep.hits++;
        bg_dep.hit_sectors+=sectors;
        return 1;
    }
    return 0;
}
