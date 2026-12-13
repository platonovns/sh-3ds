/* Region table mapping based on Fs_InitFileTableForRegion in SlickAmogus's
 * PC port. Keep the canonical IDs independent of the disc region. */
#include "regional_table.h"
#include <stddef.h>
typedef struct {
    uint32_t sector : 19, blocks : 12;
    uint32_t path : 4, name0 : 24;
    uint32_t name1 : 24, type : 4;
} Entry;
_Static_assert(sizeof(Entry) == 12, "disc entry layout mismatch");
#define FA2N(c) (((uint8_t)(c) - 0x20) & 0x3f)
#define FNP(a,b,c,d) (FA2N(a) | (FA2N(b)<<6) | (FA2N(c)<<12) | (FA2N(d)<<18))
#define FN(a,b,c,d,e,f,g,h) FNP(a,b,c,d), FNP(e,f,g,h)
static const Entry usa[] = {
#include "../../src/main/filetable.c.USA.inc"
};
static const Entry eur[] = {
#include "../../src/main/filetable.c.EUR.inc"
};
static const Entry jpn[] = {
#include "../../src/main/filetable.c.JAP1.inc"
};
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
_Static_assert(COUNT(usa) == COUNT(jpn), "canonical table size mismatch");
unsigned sh_regional_table_count(void) { return (unsigned)COUNT(usa); }
int sh_regional_table_resolve_language(ShTableRegion region, unsigned id, unsigned language, ShRegionalFile *out)
{
    const Entry *u, *e = NULL;
    if (!out || id >= COUNT(usa) || language > 4) return 0;
    u = &usa[id];
    if (region == SH_TABLE_USA) e = u;
    else if (region == SH_TABLE_JPN) {
        e = &jpn[id];
        if (e->name0 != u->name0 || e->name1 != u->name1 ||
            e->type != u->type || e->path != u->path) return 0;
    } else if (region == SH_TABLE_EUR) {
        static const uint8_t paths[] = {0,1,2,3,4,5,6,7,8,9,14};
        static const uint8_t tips[] = {'E'-32,'G'-32,'R'-32,'S'-32,'T'-32};
        uint32_t name1 = u->name1;
        unsigned path;
        if (u->path >= COUNT(paths)) return 0;
        path = paths[u->path];
        if (u->path == 9 && (u->name0 & 0x3ffff) == (FNP('M','A','P',' ') & 0x3ffff) &&
            (u->name1 & 0xfff) == (FNP('_','S',' ',' ') & 0xfff)) {
            name1 = (name1 & ~(0x3fu << 12)) | ((0x10u + language) << 12);
            path = 9 + language;
        } else if (u->path == 8 && u->name0 == FNP('T','I','P','S') &&
                   (u->name1 & 0xfff) == (FNP('_','E',' ',' ') & 0xfff)) {
            name1 = (name1 & ~(0x3fu << 6)) | ((uint32_t)tips[language] << 6);
        }
        for (size_t i = 0; i < COUNT(eur); ++i) {
            const Entry *candidate = &eur[i];
            if (candidate->path == path && candidate->name0 == u->name0 &&
                candidate->name1 == name1 && candidate->type == u->type) {
                e = candidate; break;
            }
        }
        /* PC retains the English binding when a translated entry is absent. */
        if (!e && language && (name1 != u->name1 || path != paths[u->path]))
            return sh_regional_table_resolve_language(region, id, 0, out);
    }
    if (!e) return 0;
    out->lba = e->sector; out->bytes = e->blocks * 256u;
    return 1;
}
int sh_regional_table_resolve(ShTableRegion region, unsigned id, ShRegionalFile *out)
{
    return sh_regional_table_resolve_language(region, id, 0, out);
}
