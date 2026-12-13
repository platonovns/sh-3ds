#pragma once
#include <stdint.h>
#include <string.h>

// PS1 37.8 kHz stereo XA sectors are a multiple of six source frames.
// The seven phases are aligned to the original 29-tap ZigZag filter.
// Nine Q15 taps per phase fitted to its complex frequency response
// (50 Hz grid, weights 1 through 14 kHz, .1 to 16.5 kHz, .01 above).
// Same DC gain 29700/32768 on every phase. Max sum of absolute taps
// 53544 keeps both signed dot products and rounding within 32 bits.
struct OldXaBlock {
    // At the first six-frame boundary the oldest tap needs sample -15.
    // Use 16 stereo frames for alignment and to cover the prior sector.
    int16_t data[32+4032];
    void reset(){memset(data,0,32*sizeof(*data));}
    int16_t *input(){return data+32;}
    static int16_t finish(int v) {
        v=(v+16384)>>15;
        return static_cast<int16_t>(v < -32768 ? -32768 : v > 32767 ? 32767 : v);
    }
    unsigned convert(int16_t *out) {
        static constexpr int16_t h[7][9]={
            {-290,1040,-2742,9150,26305,-5736,2672,-1223,524},
            {54,189,-926,3553,29490,-4121,2027,-1044,478},
            {287,-509,795,-994,30542,-994,795,-509,287},
            {478,-1044,2027,-4121,29490,3553,-926,189,54},
            {524,-1223,2672,-5736,26305,9150,-2742,1040,-290},
            {468,-1162,2674,-5826,21552,15177,-4390,1751,-544},
            {-544,1751,-4390,15177,21552,-5826,2674,-1162,468}
        };
        static constexpr unsigned delay[7]={12,11,10,9,8,7,7};
        for(unsigned n=0;n<2016;n+=6) {
            for(unsigned p=0;p<7;p++) {
                const int16_t *q=input()+2*(int(n)+5-int(delay[p]));
                int l=0,r=0;
                for(int k=0;k<9;k++) {
                    l+=q[-2*k]*h[p][k];
                    r+=q[1-2*k]*h[p][k];
                }
                *out++=finish(l);*out++=finish(r);
            }
        }
        memcpy(data,data+4032,32*sizeof(*data));
        return 2352;
    }
};
