"""Build the real Options room with each supplied BIN/CUE, without a GPU."""
from pathlib import Path
import subprocess
import sys
import tempfile

port = Path(__file__).resolve().parents[1]
source = (port / "source/text_room.inc").read_text().split("static bool pv_row(")[0]
driver = r'''
#include "sh_disc.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
typedef void Render3dsTexture;
static ShDisc sh;
int stage4_fs_presentation_read(uint32_t id,void **out,uint32_t *size) {
    ShDiscFile f;
    if(ShDisc_Resolve(&sh,id,&f) || !f.bytes || f.bytes>1024*1024)return -1;
    *size=f.bytes;
    *out=malloc(f.bytes);
    assert(*out);
    return ShDisc_Read(&sh,&f,0,*out,*size);
}
''' + source + r'''
int main(int argc,char **argv) {
    assert(argc>=3 && argc%2==1);
    PvRaster *r=malloc(sizeof(*r));
    assert(r);
    for(int i=1;i<argc;i+=2){
        PsxDisc disc;
        assert(!PsxDisc_Open(&disc,argv[i],argv[i+1]));
        assert(!ShDisc_Init(&sh,&disc));
        assert(pv_load_room());
        uint32_t previous=0;
        for(int eye=-1;eye<=1;eye++){
            assert(pv_render_room(r,eye));
            unsigned visible=0;
            for(int y=0;y<PV_H;y++)for(int x=0;x<PV_W;x++)visible+=!!r->rgb[y][x];
            assert(visible>PV_W*PV_H*99/100);
            uint32_t crc=PsxDisc_Crc32(0,r->rgb,sizeof(r->rgb));
            assert(crc!=previous);
            previous=crc;
        }
        pv_room.files[0].size=400;
        assert(!pv_render_room(r,0));
        for(unsigned j=0;j<4;j++)free(pv_room.files[j].data);
        PsxDisc_Close(&disc);
        printf("%s PASS\n",sh.detected);
    }
    free(r);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / "test.c").write_text(driver)
    subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-Werror", "-Iinclude",
                    "-DSH_3DS_REGIONAL_DIAG", "-fsanitize=address,undefined",
                    path/"test.c", "source/psx_disc.c", "source/sh_disc.c",
                    "source/regional_table.c", "-o", path/"test"], cwd=port, check=True)
    subprocess.run([path/"test", *sys.argv[1:]], check=True)
