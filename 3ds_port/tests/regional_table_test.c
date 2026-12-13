#include "regional_table.h"
#include <assert.h>
#include <stdio.h>
int main(void)
{
    unsigned n = sh_regional_table_count(), missing = 0;
    ShRegionalFile a, b;
    assert(n == 2074);
    assert(!sh_regional_table_resolve(SH_TABLE_USA, n, &a));
    assert(!sh_regional_table_resolve((ShTableRegion)99, 0, &a));
    assert(!sh_regional_table_resolve(SH_TABLE_USA, 0, NULL));
    for (unsigned i = 0; i < n; ++i) {
        assert(sh_regional_table_resolve(SH_TABLE_USA, i, &a));
        assert(sh_regional_table_resolve(SH_TABLE_JPN, i, &b));
        if (!sh_regional_table_resolve(SH_TABLE_EUR, i, &b)) ++missing;
    }
    assert(sh_regional_table_resolve(SH_TABLE_EUR, 0, &b));
    assert(b.lba == 0x41 && b.bytes == 303 * 256);
    assert(sh_regional_table_resolve_language(SH_TABLE_EUR, 1949, 1, &b));
    assert(b.lba == 0x8f74 && b.bytes == 151 * 256);
    assert(sh_regional_table_resolve_language(SH_TABLE_EUR, 1995, 1, &b));
    assert(b.lba == 0x9d0b && b.bytes == 422 * 256);
    assert(sh_regional_table_resolve_language(SH_TABLE_EUR, 1995, 2, &b));
    assert(b.lba == 0xa3dc && b.bytes == 422 * 256);
    assert(!sh_regional_table_resolve_language(SH_TABLE_EUR, 0, 5, &b));
    printf("PASS: %u USA/JPN entries; %u PAL entries explicitly absent\n", n, missing);
    return 0;
}
