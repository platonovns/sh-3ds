#include "sh_disc.h"
#ifdef SH_3DS_GAME
#include "game_io.h"
#endif
#if defined(SH_3DS_GAME) || defined(SH_3DS_REGIONAL_DIAG)
#include "regional_table.h"
#endif
#include <string.h>
#include "disc_gate.h"
#define SH_IDENTITY_ONLY
#include "disc_reference.h"

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int ShDisc_ReadBytes(PsxDisc *d, uint32_t lba, uint32_t off, void *out, uint32_t bytes)
{
    if (!d || !d->file || (!out && bytes) || (uint64_t)lba * 2048 + off + bytes > (uint64_t)d->sectors * 2048) return PD_RANGE;
    uint8_t sector[2048], *p = out;
    lba += off / 2048; off %= 2048;
    while (bytes) {
        int result = PsxDisc_ReadDataSector(d, lba++, sector);
        if (result != PD_OK) return result;
        uint32_t n = 2048 - off;
        if (n > bytes) n = bytes;
        memcpy(p, sector + off, n);
#ifdef SH_3DS_GAME
        game_io_data(n);
#endif
        p += n; bytes -= n; off = 0;
    }
    return PD_OK;
}

int ShDisc_Checksum(PsxDisc *d, uint32_t lba, uint32_t off, uint32_t bytes, uint32_t *crc)
{
    if (!crc) return PD_RANGE;
    uint8_t data[2048];
    uint32_t sum = 0;
    while (bytes) {
        uint32_t n = bytes > sizeof(data) ? sizeof(data) : bytes;
        int r = ShDisc_ReadBytes(d, lba, off, data, n);
        if (r != PD_OK) return r;
        sum = PsxDisc_Crc32(sum, data, n);
        bytes -= n; off += n;
    }
    *crc = sum;
    return PD_OK;
}

static int record(PsxDisc *d, const uint8_t *r, ShDiscFile *out)
{
    uint32_t lba = le32(r + 2), bytes = le32(r + 10);
    if (r[1] || r[26] || r[27] || (r[25] & 0x80) ||
        r[2] != r[9] || r[3] != r[8] || r[4] != r[7] || r[5] != r[6] ||
        r[10] != r[17] || r[11] != r[16] || r[12] != r[15] || r[13] != r[14] ||
        (uint64_t)lba * 2048 + bytes > (uint64_t)d->sectors * 2048) return PD_FORMAT;
    *out = (ShDiscFile){lba, bytes};
    return PD_OK;
}

int ShDisc_FindIso(PsxDisc *d, const char *path, ShDiscFile *out)
{
    if (!d || !path || !out) return PD_RANGE;
    uint8_t sector[2048];
    int r = PsxDisc_ReadDataSector(d, 16, sector);
    if (r != PD_OK) return r;
    if (memcmp(sector, "\1CD001\1", 7) || sector[156] < 34) return PD_FORMAT;
    ShDiscFile dir;
    r = record(d, sector + 156, &dir);
    if (r != PD_OK) return r;
    if (!strncmp(path, "cdrom:", 6)) path += 6;
    while (*path == '\\' || *path == '/') ++path;
    for (unsigned depth = 0; depth < 8 && *path; ++depth) {
        const char *end = path;
        while (*end && *end != '\\' && *end != '/') ++end;
        size_t len = (size_t)(end - path);
        if (!len || len > 64 || dir.bytes > 1024 * 1024) return PD_FORMAT;
        int found = 0;
        for (uint32_t off = 0; off < dir.bytes && !found; off += 2048) {
            r = PsxDisc_ReadDataSector(d, dir.lba + off / 2048, sector);
            if (r != PD_OK) return r;
            uint32_t limit = dir.bytes - off < 2048 ? dir.bytes - off : 2048;
            for (uint32_t pos = 0; pos < limit && sector[pos]; ) {
                const uint8_t *e = sector + pos;
                uint32_t n = e[0];
                if (n < 34 || pos + n > limit || 33u + e[32] > n) return PD_FORMAT;
                if (e[32] == len && !memcmp(e + 33, path, len)) {
                    if ((*end && !(e[25] & 2)) || (!*end && (e[25] & 2))) return PD_FORMAT;
                    r = record(d, e, &dir);
                    if (r != PD_OK) return r;
                    found = 1; break;
                }
                pos += n;
            }
        }
        if (!found) return PD_NOT_FOUND;
        if (!*end) { *out = dir; return PD_OK; }
        path = end + 1;
    }
    return PD_FORMAT;
}

int ShDisc_Init(ShDisc *s, PsxDisc *d)
{
    if (!s || !d || !d->file) return PD_RANGE;
    memset(s, 0, sizeof(*s)); s->disc = d;
    strcpy(s->detected, "unknown image");
    ShDiscFile exe = {0, 0};
#if defined(SH_3DS_GAME) || defined(SH_3DS_REGIONAL_DIAG)
    /* Full EXE CRC protects the table layout. The first BODYPROG sector
     * distinguishes Japanese 1.1 and 1.2 even with identical boot EXEs. */
    static const struct {
        const char *path, *label;
        uint32_t exe_crc, body_crc, image_bytes, base, blend, keys;
        unsigned region, revision;
    } profiles[] = {
        {"SLUS_007.07;1","USA SLUS-00707 v1.1",0x1c2b2258,0x5702840d,SH_DISC_BYTES,0x800c9578,0x80044ca4,0x4994,SH_TABLE_USA,1},
        {"SLUS_007.07;1","USA SLUS-00707 v1.0",0xa39b885a,0x9b622821,616518000,0x800c9148,0x80044b6c,0x4988,SH_TABLE_USA,0},
        {"SLPM_861.92;1","Japan SLPM-86192 v1.0",0xbea51c41,0x961603ad,616503888,0x800cbaa8,0x800449d8,0x46b4,SH_TABLE_JPN,0},
        {"SLPM_861.92;1","Japan SLPM-86192 v1.1",0xcda3466c,0x5a8fb35c,616506240,0x800cbbd0,0x80044a7c,0x46c0,SH_TABLE_JPN,1},
        {"SLPM_861.92;1","Japan SLPM-86192 v1.1 FIX",0x53fe3525,0x5a8fb35c,616506240,0x800cbbd0,0x80044a7c,0x46c0,SH_TABLE_JPN,1},
        {"SLPM_861.92;1","Japan SLPM-86192 v1.2",0xcda3466c,0x0dcb74be,616506240,0x800cbbd0,0x80044a7c,0x46c0,SH_TABLE_JPN,2},
        {"SLES_015.14;1","PAL SLES-01514 v1.0",0xf30f458a,0xd13f2d57,634877712,0x800cb370,0x800446e8,0x353c,SH_TABLE_EUR,0}
    };
    uint32_t exe_crc=0, body_crc=0;
    for (unsigned i=0; i<sizeof(profiles)/sizeof(profiles[0]); ++i) {
        const typeof(*profiles) *p=&profiles[i];
        if (d->image_bytes!=p->image_bytes) continue;
        strcpy(s->detected,"Unknown or damaged game revision");
        if (!exe.bytes) {
            if (ShDisc_FindIso(d,p->path,&exe)!=PD_OK ||
                exe.bytes!=(p->region==SH_TABLE_EUR?83968u:81920u) || exe.lba!=24 ||
                ShDisc_Checksum(d,exe.lba,0,exe.bytes,&exe_crc)!=PD_OK ||
                ShDisc_Checksum(d,p->region==SH_TABLE_EUR?208:207,0,2048,&body_crc)!=PD_OK)
                return PD_UNSUPPORTED;
        }
        if (p->exe_crc!=exe_crc || p->body_crc!=body_crc) continue;
        uint8_t address[4];
        if (ShDisc_ReadBytes(d,exe.lba,0x800,address,4)!=PD_OK || le32(address)!=p->base)
            return PD_UNSUPPORTED;
        s->region=p->region;
        s->revision=p->revision;
        s->anim_blend=p->blend;
        s->keyframe_offset=p->keys;
        s->overlay_link_base=le32(address);
        s->table_offset=p->region==SH_TABLE_EUR?47356:(p->region==SH_TABLE_USA && !p->revision?47184:47388);
        if (p->region==SH_TABLE_USA && p->revision==1) break;
        strcpy(s->detected,p->label);
        s->supported=1;
        return PD_OK;
    }
    if (!s->overlay_link_base) return PD_UNSUPPORTED;
#else
    if (ShDisc_FindIso(d,"SLUS_007.07;1",&exe)!=PD_OK) return PD_UNSUPPORTED;
#endif
    if (d->image_bytes != SH_DISC_BYTES || exe.lba != SH_EXE_LBA || exe.bytes != SH_EXE_BYTES)
        return PD_UNSUPPORTED;
    for (unsigned i = 0; i < sizeof(sh_identity)/sizeof(sh_identity[0]); ++i) {
        const DiscReference *ref = &sh_identity[i];
        uint32_t crc = 0;
        int r = ShDisc_Checksum(d, ref->lba, 0, ref->bytes, &crc);
        s->identity_actual[s->identity_count++] = crc;
        if (r != PD_OK || crc != ref->crc) {
            s->failed_identity = 100 + i; s->expected = ref->crc; s->actual = crc;
            return PD_UNSUPPORTED;
        }
    }
    uint32_t crc = 0;
    int table_status = ShDisc_Checksum(d, SH_EXE_LBA, SH_TABLE_OFFSET, 2074u * 12, &crc);
    s->identity_actual[s->identity_count++] = crc;
    if (table_status != PD_OK || crc != SH_TABLE_CRC) {
        s->failed_identity = 104; s->expected = SH_TABLE_CRC; s->actual = crc;
        return PD_UNSUPPORTED;
    }
    strcpy(s->detected, "USA SLUS-00707 v1.1");
    s->overlay_link_base = 0x800c9578;
    s->supported = 1;
    return PD_OK;
}

int ShDisc_Resolve(ShDisc *s, uint32_t id, ShDiscFile *out)
{
    if (!s || !s->supported || !out || id >= 2074) return PD_RANGE;
#if defined(SH_3DS_GAME) || defined(SH_3DS_REGIONAL_DIAG)
    if (s->region == SH_TABLE_EUR || (s->region == SH_TABLE_JPN && s->revision)) {
        ShRegionalFile f;
        if (!sh_regional_table_resolve_language(s->region,id,s->language,&f)) return PD_NOT_FOUND;
        if ((uint64_t)f.lba*2048+f.bytes > (uint64_t)s->disc->sectors*2048) return PD_RANGE;
        *out=(ShDiscFile){f.lba,f.bytes};
        return PD_OK;
    }
    /* Retail USA 1.0 omits B_KONAMI and two SAFE backups, then adds
     * VIN/KONAMI.BIN. All other packed name/path/type keys match. */
    if (s->region==SH_TABLE_USA && !s->revision) {
        if (id==460 || id==1070) return PD_NOT_FOUND;
        if (id==4) id=1992;
        else id-=(id>4)+(id>460)+(id>1070)-(id>=1995);
    }
    uint32_t offset=s->table_offset;
#else
    uint32_t offset=SH_TABLE_OFFSET;
#endif
    uint8_t entry[12];
    int r=ShDisc_ReadBytes(s->disc,SH_EXE_LBA,offset+id*12,entry,sizeof(entry));
    if (r!=PD_OK) return r;
    uint32_t word = le32(entry);
    ShDiscFile f = {word & 0x7ffffu, ((word >> 19) & 0xfffu) * 256u};
    if ((uint64_t)f.lba * 2048 + f.bytes > (uint64_t)s->disc->sectors * 2048) return PD_RANGE;
    *out = f;
    return PD_OK;
}

int ShDisc_Read(ShDisc *s, const ShDiscFile *f, uint32_t off, void *out, uint32_t bytes)
{
    if (!s || !s->supported || !f || off > f->bytes || bytes > f->bytes - off) return PD_RANGE;
    return ShDisc_ReadBytes(s->disc, f->lba, off, out, bytes);
}

#if defined(SH_3DS_GAME) || defined(SH_3DS_REGIONAL_DIAG)
/* ARM code is resident. Only bind the data it addresses via native_map_data.ld
 * and *.native.ld. The variable length message list separates two independent
 * sections. Disc addresses are never cast to ARM pointers. */
/* MAP7_S03 particle scripts are consumed by Map7_ParticleScriptPointer.
 * Its input is a PSX address in the resident ARM overlay's emulated RAM.
 * Validate the three roots and the next_4 of each 12-byte script node.
 * The two arrays and the target offsets match all retail language variants. */
static int bind_particle_scripts(uint8_t *data,uint32_t anim,uint32_t base,uint32_t dest)
{
    static const struct { unsigned first, count; } groups[] = {
        {0x20ec,27}, {0x2470,45}
    };
    for (unsigned i=0;i<3;i++)
        if (le32(data+0x18b8+4*i)!=base+anim+0x2154+0x48*i) return PD_FORMAT;
    for (unsigned g=0;g<2;g++) {
        for (unsigned i=0;i<groups[g].count;i++) {
            uint8_t *p=data+anim+groups[g].first+12*i;
            uint32_t off=le32(p)-base-anim;
            if ((off&3) || off<0x1f78 || off>0x2688-12) return PD_FORMAT;
        }
    }
    for (unsigned g=0;g<3;g++) {
        unsigned count=g<2?groups[g].count:3;
        for (unsigned i=0;i<count;i++) {
            uint8_t *p=data+(g<2?anim+groups[g].first+12*i:0x18b8+4*i);
            uint32_t v=dest+(le32(p)-base-anim);
            for (unsigned j=0;j<4;j++) p[j]=(uint8_t)(v>>(j*8));
        }
    }
    return PD_OK;
}

int ShDisc_BindMap(const ShDisc *s,unsigned map,uint8_t *data,uint32_t bytes,uint32_t capacity)
{
    static const struct { uint32_t anim,msg,tail,size; } layout[] = {
#include "regional_overlay_layout.inc"
    };
    if (!s || !s->supported || !data || map>=sizeof(layout)/sizeof(layout[0]) ||
        bytes<64 || bytes>capacity) return PD_RANGE;
    const typeof(*layout) *dst=&layout[map];
    uint32_t base=s->overlay_link_base;
    uint32_t anim=le32(data+0x3c)-base, msg=le32(data+0x34)-base, end=msg;
    if ((anim|msg)&3 || anim<64 || anim>=msg || msg>bytes-4 ||
        dst->size>capacity || msg-anim<dst->msg-dst->anim ||
        msg-anim!=dst->msg-dst->anim+(s->region==SH_TABLE_EUR && map==8?4u:0u))
        return PD_FORMAT;
    while (end<=bytes-4 && le32(data+end)-base<bytes) end+=4;
    /* MAP1_S05 places the header's 0x28 field before the message list. */
    if (end==msg || (map!=8 && end!=le32(data+0x28)-base) ||
        end-msg>2048 || le32(data+msg)-base<64) return PD_FORMAT;
    int resident=s->region==SH_TABLE_USA && s->revision==1;
    if (resident && (anim!=dst->anim || msg!=dst->msg || end!=dst->tail)) return PD_FORMAT;
    if (map==42 && (anim<0x18c4 || bind_particle_scripts(data,anim,base,0x800c9578u+dst->anim)))
        return PD_FORMAT;
    if (resident) return PD_OK;
    /* Native aliases before the animation block move independently of it.
     * Preserve them before sliding either of the two larger ranges. */
    static const struct {
        unsigned map, target, length, japan, pal[5];
    } early[] = {
        {20,0x1de4,12, 0x1d9c,{0x1d54,0x1eac,0x1e4c,0x1e3c,0x1dc4}},
        {37,0x2eac,188,0x2e4c,{0x2db0,0x2f64,0x2ec8,0x2e60,0x2e5c}},
        {40,0x321c,12, 0x2ff4,{0x302c,0x336c,0x329c,0x32ec,0x31cc}},
        {41,0x43cc,12, 0x4124,{0x40cc,0x458c,0x447c,0x44b4,0x4354}}
    };
    uint8_t saved[188];
    unsigned target=0,length=0;
    for (unsigned i=0;i<sizeof(early)/sizeof(early[0]);i++) {
        const typeof(*early) *p=&early[i];
        if (p->map!=map) continue;
        if (s->language>=5) return PD_RANGE;
        unsigned src=s->region==SH_TABLE_EUR?p->pal[s->language]:
                     s->region==SH_TABLE_JPN?p->japan:p->target;
        length=p->length;
        target=p->target;
        if (src+length>anim || target+length>dst->anim) return PD_FORMAT;
        memcpy(saved,data+src,length);
        break;
    }
    uint32_t n=dst->size-dst->tail;
    if (n>bytes-end) n=bytes-end;
    /* Order moves so the first cannot clobber the second's input. */
    if (dst->tail>=end) memmove(data+dst->tail,data+end,n);
    memmove(data+dst->anim,data+anim,dst->msg-dst->anim);
    if (dst->tail<end) memmove(data+dst->tail,data+end,n);
    memset(data+dst->tail+n,0,dst->size-dst->tail-n);
    if (length) memcpy(data+target,saved,length);
    return PD_OK;
}
#endif
