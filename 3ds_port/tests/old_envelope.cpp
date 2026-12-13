// Host differential test, from 3ds_port:
// audio=../pc_port/PsyCross/src/audio
// g++ -std=c++17 -O2 -fwrapv -Istage11a_b -Iinclude -I"$audio" -I"$audio/../../include" -I"$audio/../../include/psx" stage11a_b/PsyX_SPUCore.cpp "$audio/PsyX_SPUReverb.cpp" tests/old_envelope.cpp tests/stage9_core_stubs.cpp -o /tmp/envtest
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>
#define private public
#include "PsyX_SPUCore.h"
#undef private
namespace PsyX {
#include "OldEnvelope.inc"
}
using namespace PsyX;
static SPUCore core;
static unsigned seed=0x5ca1ab1e;
static unsigned rnd(){seed=1664525u*seed+1013904223u;return seed>>8;}
static unsigned total,batched;
static void check(SPUVoiceState& voice,OldEnvelope& env,unsigned ticks)
{
    SPUVoiceState ref=voice;
    for(unsigned i=0;i<ticks;i++)core.StepAdsr(ref);
    if(env.advance(voice,ticks))++batched;
    else for(unsigned i=0;i<ticks;i++)core.StepAdsr(voice);
    ++total;
    assert(voice.envCounter==ref.envCounter);
    assert(voice.envLevel==ref.envLevel);
    assert(voice.envPhase==ref.envPhase);
}
int main()
{
    const int level[]={0,1,7,2047,2048,4095,4096,0x5fff,0x6000,0x6001,0x7ffe,0x7fff,0x8000};
    for(int phase=0;phase<=4;phase++)for(unsigned rate=0;rate<128;rate++)
    for(int mode=0;mode<4;mode++)for(int l:level)
    for(unsigned counter:{0u,1u,0x3fffu,0x4000u,0x7ffdu,0x7ffeu,0x7fffu})
    for(unsigned ticks=1;ticks<=8;ticks++) {
        OldEnvelope env;
        SPUVoiceState v{};
        v.attr.ar=v.attr.sr=rate;
        v.attr.dr=rate&15;v.attr.rr=rate&31;v.attr.sl=rnd()&15;
        v.attr.a_mode=v.attr.r_mode=mode&1;v.attr.s_mode=mode;
        v.envPhase=EnvPhase(phase);v.envCounter=counter;v.envLevel=l;
        check(v,env,ticks);
        check(v,env,1+(rnd()&7));
        v.envPhase=EnvPhase::Release;v.envLevel=0;v.envCounter=0;
        check(v,env,1+(rnd()&7));
    }
    for(unsigned i=0;i<10000;i++){
        OldEnvelope env;
        SPUVoiceState v{};
        v.attr.ar=rnd()&127;v.attr.sr=rnd()&127;
        v.attr.dr=rnd()&15;v.attr.rr=rnd()&31;v.attr.sl=rnd()&15;
        v.attr.a_mode=rnd()&1;v.attr.r_mode=rnd()&1;v.attr.s_mode=rnd()&3;
        v.envPhase=EnvPhase::Attack;v.envCounter=rnd()&32767;v.envLevel=rnd()&32767;
        for(unsigned j=0;j<128;j++)check(v,env,1+(rnd()&7));
    }
    assert(batched>total*9/10);
    std::printf("PASS %u ADSR spans (1..8 ticks), %u batched, %u boundary fallbacks\n",total,batched,total-batched);
}
