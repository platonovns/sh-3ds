/* SPDX-License-Identifier: GPL-3.0-or-later
 * Retail subset of SlickAmogus font_region.c and lang_text.c. */
#include "game.h"
#include "bodyprog/bodyprog.h"
#include "bodyprog/text/text_draw.h"
#include "game3ds.h"
#include "sh_disc.h"
#include "font_region.h"
#include "pc_kanji.h"
#include <string.h>

extern PsxVram *game3ds_canonical;
extern s_MapOverlayHdr *g_pMapOverlayHeader;
extern void Gfx_StringLightGreyColorPatch(unsigned char,unsigned char,unsigned char);

/* The upstream kanji atlas writes tightly packed 4bpp cells and a CLUT. */
void GR_CopyVRAM(unsigned short *src,int x,int y,int w,int h,int dx,int dy)
{
    PsxRect r={dx,dy,w,h};
    if (x || y || dx<0 || dy<0 || w<=0 || h<=0 || dx+w>1024 || dy+h>512) game3ds_halt(456,"Kanji atlas bounds",dx);
    game3ds_gpu_dirty_rect(dx,dy,w,h);
    if (psx_vram_load(game3ds_canonical,r,src,w*h*2))
        game3ds_halt(456,"Kanji atlas upload",dy);
}

static const unsigned char s_GlyphWidths_USA[84] = {
    3,  7,  7,  11, 11, 4,  10, 4,  6,  10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 4,  4,
    10, 11, 10, 8,  13, 12, 12, 12, 13, 11, 11, 13, 12, 9,  9,  12, 12, 13, 12, 13, 11,
    13, 12, 10, 11, 13, 12, 12, 12, 11, 12, 6,  4,  6,  8,  0,  3,  9,  10, 9,  9,  9,
    7,  11, 11, 6,  6,  10, 6,  13, 11, 10, 11, 10, 8,  8,  7,  10, 10, 12, 10, 10, 9
};

/* EUR: cells 0-83 identical to US; 84-119 accents, extracted from the
 * decrypted SLES-01514 BODYPROG at 0x8002689C (widths 0 = unused cells and
 * the zero-advance combining marks 114/119). */
static const unsigned char s_GlyphWidths_EUR[120] = {
    3,  7,  7,  11, 11, 4,  10, 4,  6,  10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 4,  4,
    10, 11, 10, 8,  13, 12, 12, 12, 13, 11, 11, 13, 12, 9,  9,  12, 12, 13, 12, 13, 11,
    13, 12, 10, 11, 13, 12, 12, 12, 11, 12, 6,  4,  6,  8,  0,  3,  9,  10, 9,  9,  9,
    7,  11, 11, 6,  6,  10, 6,  13, 11, 10, 11, 10, 8,  8,  7,  10, 10, 12, 10, 10, 9,
    11, 9,  9,  9,  9,  9,  0,  0,  9,  9,  9,  9,  9,  6,  6,  6,  6,  0,  11, 10,
    10, 10, 10, 10, 11, 0,  10, 10, 10, 10, 0,  8,  7,  12, 12, 0
};

static const s_FontLayout s_FontLayout_USA    = { 84,  240, 1, 0x10, 0x7FD3, 30, s_GlyphWidths_USA };
static const s_FontLayout s_FontLayout_EUR    = { 120, 128, 6, 0x0C, 0x3FF3, 31, s_GlyphWidths_EUR };
const s_FontLayout *g_FontLayout=&s_FontLayout_USA;
int g_PcMapMsgLineMax=FONT_12X16_LINE_COUNT_MAX;
void Game3ds_RegionalFont(void)
{
    if (g_GameRegion!=Region_EUR) return;
    g_FontLayout=&s_FontLayout_EUR;
    g_PcMapMsgLineMax=10;
    g_Font16AtlasImg=(s_FsImageDesc){{0,12},0,128,816,255};
    g_TitleImg=(s_FsImageDesc){{0,14},0,0,224,15};
    Gfx_StringLightGreyColorPatch(64,64,64);
    for (int i=0;i<3;i++) {
        D_800AE4DC[i].field_8+=128; D_800AE4DC[i].field_A+=128;
        D_800AE4DC[i].field_9-=128; D_800AE4DC[i].field_B-=128;
    }
    g_InventoryKeyItemTextureImg.clutX=912; g_InventoryKeyItemTextureImg.clutY=480;
    g_FirstAidKitItemTextureImg.clutX=928; g_FirstAidKitItemTextureImg.clutY=480;
    D_800A9074.clutX=896; D_800A9074.clutY=480;
    D_800A907C.clutX=896; D_800A907C.clutY=488;
}

int Font_MapChar(unsigned int charCode,s_GlyphEmit emits[2])
{
    const s_FontLayout *layout=g_FontLayout;
    int cell;
    if (charCode<0x80) cell=(int)charCode-GLYPH_TABLE_ASCII_OFFSET;
    else if (layout==&s_FontLayout_USA || charCode>255) return 0;
    else {
        /* Retail EUR accent scheme (from the SLES BODYPROG text drawer):
         * a few cp1252/legacy pre-remaps, direct Latin-1 lowercase cells at
         * byte-0x8B, and two-emission combining marks for uppercase. */
        switch (charCode)
        {
            case 0x96: cell = '-' - GLYPH_TABLE_ASCII_OFFSET; break; /* en dash */
            case 0x9C: cell = 118; break;                           /* oe ligature */
            case 0xA1: cell = 116; break;                           /* inverted ! */
            case 0xBF: cell = 115; break;                           /* inverted ? */
            case 0xC7: cell = 117; break;                           /* C cedilla */

            default:
                if (charCode >= 0xDF && charCode != 0xFD)
                {
                    cell = (int)charCode - 0x8B;
                }
                else if (charCode >= 0xC0)
                {
                    /* 0xFD (y-acute) rides this path too — retail quirk:
                     * it degrades to diaeresis mark + '*' like the
                     * unsupported uppercase accents. */
                    /* Uppercase accent: zero-advance mark above, then the base
                     * letter (only A-acute/E-acute/A-O-U-diaeresis have real
                     * bases; the rest degrade to '*' exactly like retail). */
                    int base;

                    switch (charCode)
                    {
                        case 0xC1:
                        case 0xC4: base = 'A' - GLYPH_TABLE_ASCII_OFFSET; break;
                        case 0xC9: base = 'E' - GLYPH_TABLE_ASCII_OFFSET; break;
                        case 0xD6: base = 'O' - GLYPH_TABLE_ASCII_OFFSET; break;
                        case 0xDC: base = 'U' - GLYPH_TABLE_ASCII_OFFSET; break;
                        default:   base = '*' - GLYPH_TABLE_ASCII_OFFSET; break;
                    }

                    emits[0].cell    = (charCode == 0xC1 || charCode == 0xC9) ? 119 : 114;
                    emits[0].dy      = -3;
                    emits[0].advance = 0;
                    emits[1].cell    = base;
                    emits[1].dy      = 0;
                    emits[1].advance = layout->glyphWidths[base];
                    return 2;
                }
                else
                {
                    cell = (int)charCode - GLYPH_TABLE_ASCII_OFFSET; /* Retail arithmetic for 0x80-0xBF. */
                }
                break;
        }
    }

    if (cell < 0 || cell >= layout->glyphCount)
    {
        return 0;
    }

    emits[0].cell    = cell;
    emits[0].dy      = 0;
    emits[0].advance = layout->glyphWidths[cell];
    return 1;
}

/* PAL split-page exceptions: a few messages one US entry wide are split into
 * several sequential pages in some languages (probe-verified indices; US
 * index space, langs 1=de 2=fr 3=es 4=it). Parts are joined with ~N so the
 * compiled map code's US indices still resolve; a join too tall for one
 * rendered page keeps the disc's own page breaks instead (~P — see the join
 * loop). Before that, an over-cap message could not be dismissed at all. */
typedef struct {
    unsigned char mapIdx;
    unsigned char lang;
    unsigned char usIdx;
    unsigned char parts;
} s_LangMsgSplit;

static const s_LangMsgSplit s_MsgSplits[] = {
    { MapIdx_MAP1_S01, 1, 23, 2 }, /* DE: piano poem title + page 1 */
    { MapIdx_MAP1_S01, 2, 23, 2 }, /* FR: same */
    { MapIdx_MAP1_S01, 4, 23, 3 }, /* IT: poem page 1 in three parts */
    { MapIdx_MAP1_S01, 4, 24, 2 }, /* IT: poem page 2 */
    { MapIdx_MAP1_S01, 4, 25, 2 }, /* IT: poem page 3 */
    { MapIdx_MAP1_S03, 3, 22, 2 }, /* ES: poltergeist note */
    { MapIdx_MAP5_S02, 4, 43, 2 }, /* IT: Norman's delivery note */
};

/* NTSC-J: US->JAP message index mapping for the maps whose tables differ. */
#include "../../pc_port/src/lang_jpn_msgmap.inc"

/* Translate one PAL map message to the US dialect:
 *   {X...}  -> ~X...  (single-letter codes E/D/H/M get a ' ' pad — the US
 *                      parser always consumes one arg byte after the letter)
 *   '\n'    -> "~N "  (US newline code; PAL uses the literal byte)
 *   '\t'    -> dropped (both parsers skip tabs; PAL uses them as indent art)
 *   ' '     -> '_'    (US space stand-in)
 *   >=0x80  -> raw    (Latin-1 accents; resolved by the region font layout)
 * Returns the advanced dst (past the NUL). */
static char* TranslateMapMsg(char* dst, const unsigned char* src, int isFinalPart)
{
    for (; *src != '\0'; src++)
    {
        unsigned char c = *src;

        if (c == '{')
        {
            int  codeLen   = 0;
            char codeFirst = 0;

            *dst++ = '~';
            for (src++; *src != '\0' && *src != '}'; src++)
            {
                if (codeLen == 0)
                    codeFirst = (char)*src;
                *dst++ = (char)*src;
                codeLen++;
            }
            if (*src == '\0')
                break;
            if (codeLen == 1)
                *dst++ = ' ';
            /* The US ~J parsers scan FORWARD for a space/tab after the
             * closing ')' (both the width pre-pass and the already-timed
             * draw path) — without one they run off the string. US data
             * always has a tab there; emit one (tabs are skipped everywhere
             * else). */
            if (codeFirst == 'J')
                *dst++ = '\t';
        }
        else if (c == '\n')
        {
            *dst++ = '~';
            *dst++ = 'N';
            *dst++ = ' ';
        }
        else if (c == '\t')
        {
            /* skip */
        }
        else if (c == ' ')
        {
            *dst++ = '_';
        }
        else
        {
            *dst++ = (char)c;
        }
    }

    (void)isFinalPart;
    *dst++ = '\0';
    return dst;
}

/* Count rendered lines (1 + ~N codes). */
static int MsgLineCount(const char* msg)
{
    int lines = 1;
    for (; *msg; msg++)
    {
        if (msg[0] == '~' && msg[1] == 'N')
            lines++;
    }
    return lines;
}

static int SplitPartsFor(int mapIdx, int usIdx, unsigned language)
{
    int i;
    for (i = 0; i < (int)(sizeof(s_MsgSplits) / sizeof(s_MsgSplits[0])); i++)
    {
        if (s_MsgSplits[i].mapIdx == mapIdx && s_MsgSplits[i].lang == language &&
            s_MsgSplits[i].usIdx == usIdx)
        {
            return s_MsgSplits[i].parts;
        }
    }
    return 1;
}

/* No pointers into the disc buffer survive a second map/stream load. */
static char pool[65536];
static const char *messages[176];
static s_MapOverlayHdr localized;
static unsigned read32(const unsigned char *p)
{
    unsigned v;
    memcpy(&v,p,4);
    return v;
}

void Game3ds_MapMessages(const ShDisc *disc,unsigned map,const unsigned char *data,unsigned bytes)
{
    if (disc->region==Region_USA) return;
    if (bytes<64) game3ds_halt(456,"Short map overlay",map);
    unsigned base=disc->overlay_link_base,table=read32(data+0x34)-base;
    unsigned offsets[184],count=0;
    if (bytes<64 || table>bytes-4 || !g_pMapOverlayHeader)
        game3ds_halt(456,"Message table bounds",map);
    while (count<184 && table<=bytes-4) {
        unsigned off=read32(data+table)-base;
        if (!off || off>=bytes) break;
        offsets[count++]=off;
        table+=4;
    }
    if (count<4) game3ds_halt(456,"Invalid message count",map);
    localized=*g_pMapOverlayHeader;
    const short *indices=NULL;
    unsigned limit=count;
    char *out=pool;
    unsigned src=0;
    if (disc->region==Region_JPN) {
        Pc_KanjiAtlasReset();
        for (unsigned i=0;i<sizeof(s_JpnMsgMaps)/sizeof(*s_JpnMsgMaps);i++)
            if ((unsigned)s_JpnMsgMaps[i].mapIdx==map) {
                indices=s_JpnMsgMaps[i].map;
                limit=s_JpnMsgMaps[i].count;
                break;
            }
    }
    for (unsigned i=0;i<176;i++) {
        messages[i]="";
        int parts=1;
        if (disc->region==Region_JPN) {
            if (i>=limit) continue;
            if (indices && indices[i]<0) {
                if (localized.mapMessages) messages[i]=localized.mapMessages[i];
                continue;
            }
            src=indices?(unsigned)indices[i]:i;
        } else parts=i==2?2:SplitPartsFor(map,i,disc->language);
        if (src>=count) continue;
        messages[i]=out;
        char *seams[3]={0};
        for (int part=0;part<parts && src<count;part++,src++) {
            const unsigned char *p=data+offsets[src];
            const unsigned char *term=memchr(p,0,bytes-offsets[src]);
            if (!term || 3*(term-p)+8>pool+sizeof(pool)-out)
                game3ds_halt(456,"Invalid map string",src);
            if (part) {
                seams[part-1]=--out;
                memcpy(out,"~N ",3);
                out+=3;
            }
            if (disc->region==Region_EUR) out=TranslateMapMsg(out,p,part+1==parts);
            else { size_t n=term-p+1; memcpy(out,p,n); out+=n; }
        }
        if (parts>1 && MsgLineCount(messages[i])>g_PcMapMsgLineMax)
            for (int j=0;j<parts-1;j++) if (seams[j]) seams[j][1]=MAP_MSG_CODE_PAGE;
    }
    localized.mapMessages=messages;
    g_pMapOverlayHeader=&localized;
    Pc_MapMsgPageReset();
}
