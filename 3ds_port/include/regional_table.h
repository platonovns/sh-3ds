#ifndef SH_3DS_REGIONAL_TABLE_H
#define SH_3DS_REGIONAL_TABLE_H
#include <stdint.h>
/* Canonical USA file IDs; the result belongs to the selected disc. A missing
 * file is an error, never a request to read the corresponding USA sector. */
typedef enum { SH_TABLE_USA, SH_TABLE_EUR, SH_TABLE_JPN } ShTableRegion;
typedef struct { uint32_t lba, bytes; } ShRegionalFile;
unsigned sh_regional_table_count(void);
int sh_regional_table_resolve(ShTableRegion region, unsigned id, ShRegionalFile *out);
/* PAL disc language: 0 English, 1 German, 2 French, 3 Spanish, 4 Italian. */
int sh_regional_table_resolve_language(ShTableRegion region, unsigned id,
                                       unsigned language, ShRegionalFile *out);
#endif
