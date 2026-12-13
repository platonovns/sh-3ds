#include "game_feedback.h"
#include "texture_layout.h"
#include "psx_game_pixel.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    const uint32_t colors[]={0,0x7f7f7f,0x808080,0xffffff,0x3d807f,0x010203,0x00ff80,0x120034,0xffff0000};
    GameFeedbackDecode d={0};unsigned checked=0;
    for(unsigned c=0;c<sizeof(colors)/sizeof(colors[0]);c++) {
        game_feedback_decode_init(&d,colors[c]);game_feedback_decode_init(&d,colors[c]);
        for(unsigned w=0;w<65536;w++) {
            uint16_t mod=game_feedback_modulate(w,colors[c]&255,(colors[c]>>8)&255,colors[c]>>16);
            uint8_t rgba[4];psx_game_pixel(mod,rgba);uint32_t original;memcpy(&original,rgba,4);
            assert(game_feedback_decode_pixel(&d,w)==original);checked++;
        }
    }
    static uint16_t src[400*240];
    static uint32_t tiled[512*256];
    for(unsigned i=0;i<400*240;i++)src[i]=(uint16_t)i;
    game_feedback_decode_init(&d,0x808080);
    assert(!game_feedback_layer(GAME_FEEDBACK_PAGE,0x404040));
    assert(!game_feedback_layer(GAME_FEEDBACK_TARGET,0x7f7f7f));
    assert(game_feedback_layer(GAME_FEEDBACK_TARGET,0x202020));
    assert(game_feedback_layer(GAME_FEEDBACK_TARGET,0x404040));
    assert(!game_feedback_tiles(tiled,src,400,241));
    assert(!game_feedback_tiles(tiled,src,399,224));
    for(unsigned h=224;h<=240;h+=16) {
        memset(tiled,0xbb,sizeof(tiled));
        assert(game_feedback_tiles(tiled,src,400,h));
        for(unsigned y=0;y<256;y++)for(unsigned x=0;x<512;x++) {
            uint32_t pixel=(x<400 && y<h)?game_feedback_decode_pixel(&d,src[400*y+x]):0;
            assert(tiled[texture3ds_offset(512,256,x,y)/4]==__builtin_bswap32(pixel));
        }
    }
    puts("PASS: direct PICA tiles, both page heights, RGB5, STP and zero padding");
    printf("PASS: %u exact RGB5 feedback/STP/zero combinations; 127/128 appearance unchanged\n",checked);
}
