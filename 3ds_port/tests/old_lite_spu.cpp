// Host-only differential exercise for Old SPU modes 2 and 3. No game assets.
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <vector>
#define private public
#include "PsyX_SPUCore.h"
#undef private
extern "C" unsigned game_spu_silent_fast_enabled(){return 1;}
extern "C" void game_spu_silent_fast_observe(unsigned,unsigned,unsigned,unsigned){}
extern "C" void old_spu_mixer(unsigned);
extern "C" unsigned old_spu_quarter_voices();
extern "C" unsigned old_spu_eighth_voices();
extern "C" unsigned old_spu_changing_voices();
extern "C" void old_spu_lite_counts(unsigned*,unsigned*);
using PsyX::SPUCore;
using PsyX::EnvPhase;
constexpr double tau=6.283185307179586;
static unsigned seed=0x441001u;
static unsigned rnd(){return seed=1664525u*seed+1013904223u;}

static void tone(SPUCore& s,int vi,unsigned cycles,unsigned step,int volume)
{
    // One looping 560-sample low-predictor ADPCM bank per voice.
    auto& v=s.m_voices[vi];
    v.curAddr=v.repeatAddr=0x2000+vi*512;
    v.attr.pitch=step;v.attr.sr=127;v.attr.rr=15;
    v.attr.volume={(short)volume,(short)(volume*3/4)};
    v.envLevel=24000;v.envPhase=EnvPhase::Sustain;
    for(int b=0;b<20;b++) {
        unsigned char* raw=s.m_ram+v.curAddr+b*16;
        raw[0]=0;raw[1]=b==19?3:b==0?4:0;
        for(int i=0;i<28;i++) {
            const int a=std::lround(7*std::sin(tau*cycles*(28*b+i)/560.));
            if(i%2)raw[2+i/2]|=(a&15)<<4;
            else raw[2+i/2]=a&15;
        }
    }
}
static void prepare(SPUCore& s,int count,bool wet)
{
    s.SetMasterVolume(0x3fff,0x3fff);
    if(wet) {
        SpuReverbAttr r{};r.mask=~0u;r.mode=1;r.depth={0x2000,0x2000};
        s.SetReverbModeParam(r);s.SetReverbMasterEnable(true);
        s.SetVoiceReverbSend(0x555555,true);
    }
    for(int i=0;i<count;i++)tone(s,i,2+2*i,0x400+(i*0x153)%0xc01,0x3000/count);
}

static void sameState(const SPUCore& a,const SPUCore& b)
{
    // All voices are zero-initialized, including padding. The FIR and
    // working area can intentionally differ when wet sends are active.
    for(int i=0;i<24;i++)if(std::memcmp(&a.m_voices[i],&b.m_voices[i],sizeof(a.m_voices[i]))) {
        std::fprintf(stderr,"voice state drift %d\n",i);
        std::abort();
    }
    assert(a.GetEndxFlags()==b.GetEndxFlags());
    assert(a.m_cdQueue.size()==b.m_cdQueue.size() && a.nativeCdNonzero==b.nativeCdNonzero);
    assert(a.m_noiseLevel==b.m_noiseLevel && a.m_noiseCount==b.m_noiseCount);
    assert(a.m_reverb.m_currentAddress==b.m_reverb.m_currentAddress);
    assert(a.m_reverb.m_resamplePos==b.m_reverb.m_resamplePos);
}

static void stress(int mode)
{
    for(int scenario=0;scenario<10;scenario++) {
        SPUCore a;
        prepare(a,24,scenario%2);
        // Loop, End+Mute, every header filter, partial blocks, PMON and
        // dynamic envelopes, including register rewrites on mode switches.
        for(int i=0;i<24;i++) {
            auto& v=a.m_voices[i];
            for(int j=0;j<20;j++) {
                auto p=a.m_ram+v.curAddr+j*16;
                p[0]=rnd()>>16;
                if(j==6 && i%4==0)p[1]=1;
            }
        }
        SPUCore b=a;
        for(int n=0;n<200;n++) {
            unsigned mask=rnd()&rnd()&rnd()&0xffffff;
            const int i=rnd()%24;
            unsigned step=rnd()&0x1fff;
            for(auto s : {&a,&b}) {
                s->SetVoicePitchModEnable(0xffffff,false);s->SetVoicePitchModEnable(mask,true);
                s->SetVoiceNoiseMode(0xffffff,false);s->SetVoiceNoiseMode(mask>>7,true);
                s->SetVoicePitch(i,step);
                s->SetCdAudioEnable(true);s->SetCdVolume(0x4000,0x2000);
                s->SetCdAudioReverb(scenario&1);
                if(n%7==0)s->SetKey(SPU_ON,1u<<i);
                if(n%11==0)s->SetKey(SPU_OFF,1u<<i);
            }
            const unsigned sizes[]={1,15,16,27,28,29,30,224,230,511,512,512,512,513};
            const unsigned frames=sizes[n%14];
            for(unsigned k=0;k<frames;k++) {
                int16_t l=rnd()>>16,r=rnd()>>16;
                if(mode<7 || n%4==0) {
                    a.PushCdStereoFrame(l,r);b.PushCdStereoFrame(l,r);
                }
            }
            int16_t pcm[1026],candidate[1026];
            old_spu_mixer(2);a.RenderFrames(pcm,frames);
            old_spu_mixer(n%9==0?2:mode);b.RenderFrames(candidate,frames);
            sameState(a,b);
            if(mode==3 && !(scenario%2)) {
                assert(!std::memcmp(a.m_ram,b.m_ram,sizeof(a.m_ram)));
                for(unsigned f=0;f<frames;f++)
                    if(f==0 || (f&1) || frames<16 || (frames&1) || n%9==0)
                        assert(pcm[f*2]==candidate[f*2] && pcm[f*2+1]==candidate[f*2+1]);
            }
        }
    }
    // XA only must never be resampled by the experimental direct bus.
    SPUCore a,b;
    for(auto s:{&a,&b}) {
        prepare(*s,0,true);s->SetCdAudioEnable(true);
        s->SetCdAudioReverb(true);s->SetCdVolume(0x6000,0x3000);
    }
    for(int k=0;k<128;k++) {
        int16_t aout[1024],bout[1024];
        for(int i=0;i<512;i++) {
            short l=rnd()>>16,r=rnd()>>16;
            a.PushCdStereoFrame(l,r);b.PushCdStereoFrame(l,r);
        }
        old_spu_mixer(2);a.RenderFrames(aout,512);
        old_spu_mixer(mode);b.RenderFrames(bout,512);
        assert(!std::memcmp(aout,bout,sizeof(aout)));
        sameState(a,b);
    }
    std::puts("PASS 2000 mixed control/candidate blocks and 65536 XA-only frames");
}

static void compare(int count,bool wet,unsigned cycles,unsigned step) {
    SPUCore a;
    if(count==1){prepare(a,0,wet);tone(a,0,cycles,step,0x3000);}
    else prepare(a,count,wet);
    SPUCore b=a;
    double energy=0,newEnergy=0,err=0,inphase[2]={},quad[2]={};
    const double radians=tau*cycles*step/4096.0/560.0;
    unsigned bb,vv,bb2,vv2;
    old_spu_lite_counts(&bb,&vv);
    for(unsigned n=0;n<90;n++) {
        int16_t pcm[2][1024];
        old_spu_mixer(2);a.RenderFrames(pcm[0],512);
        old_spu_mixer(3);b.RenderFrames(pcm[1],512);
        sameState(a,b);
        for(unsigned i=0;i<1024;i++) {
            double x=pcm[0][i],y=pcm[1][i];
            energy+=x*x;newEnergy+=y*y;err+=(x-y)*(x-y);
            if(count==1 && !(i%2)) {
                double theta=radians*(n*512+i/2);
                for(unsigned k=0;k<2;k++){
                    inphase[k]+=pcm[k][i]*std::sin(theta);
                    quad[k]+=pcm[k][i]*std::cos(theta);
                }
            }
        }
    }
    old_spu_lite_counts(&bb2,&vv2);
    double db=10*std::log10(newEnergy/energy);
    double phase=std::remainder(std::atan2(quad[1],inphase[1])-std::atan2(quad[0],inphase[0]),tau);
    std::printf("%d voices wet%d %.1f Hz level %+.4f dB phase %+.5f rad SNR %.2f dB half %u/%u\n",
                  count,wet,radians*44100/tau,db,phase,10*std::log10(energy/err),vv2-vv,count*(bb2-bb));
    if(cycles>=165)assert(vv2==vv && !err);
    if(cycles<=32 || count>1)assert(vv2>vv && (vv2-vv)*10>=count*(bb2-bb)*9);
    if(cycles<=32 || count>1)assert(std::abs(db)<0.2 && std::abs(phase)<0.01);
}
static double bench(int count,int mode) {
    SPUCore a;prepare(a,count,true);
    int16_t pcm[1024];
    old_spu_mixer(mode);
    for(int n=0;n<8;n++)a.RenderFrames(pcm,512);
    auto start=std::chrono::steady_clock::now();
    for(int n=0;n<500;n++)a.RenderFrames(pcm,512);
    return std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/500;
}
#if defined(SH_EXPECT_ROOM) && !defined(SH_SPU_ROOM_SPECIALIZATION)
#error Expected the private Room reverb header
#endif
#ifdef SH_SPU_ROOM_SPECIALIZATION
#include "old_room_spu.inc"
#endif
#ifdef SH_SPU_ROOM_GROUP
extern "C" unsigned old_spu_group_frames();
extern "C" unsigned old_spu_octet_frames();
static void reflectionTest()
{
    // One 4-clock pulse per channel, wet output only. Exercise a full
    // second of work-area wrapping, then check the tail has decayed.
    for(int side=0;side<2;side++) {
        SPUCore a;prepare(a,0,true);SPUCore b=a;
        double original=0,candidate=0,tail=0;
        int first=-1,fast=-1;
        for(int i=0;i<44100;i+=4) {
            int l=!i && !side?24000:0,r=!i && side?24000:0;
            int32_t x[4],y[4];
            b.m_reverb.ProcessRoomGroup(b.m_ram,sizeof(b.m_ram),l,r,x,y);
            for(int j=0;j<4;j++) {
                int32_t u,v;
                a.m_reverb.ProcessRoomLite(a.m_ram,sizeof(a.m_ram),l,r,&u,&v);
                original+=double(u)*u+double(v)*v;
                double e=double(x[j])*x[j]+double(y[j])*y[j];
                candidate+=e;
                if(i>40000)tail+=e;
                if(first<0 && (std::abs(u)>8 || std::abs(v)>8))first=i+j;
                if(fast<0 && (std::abs(x[j])>8 || std::abs(y[j])>8))fast=i+j;
            }
            assert(a.m_reverb.m_currentAddress==b.m_reverb.m_currentAddress);
            assert(a.m_reverb.m_resamplePos==b.m_reverb.m_resamplePos);
        }
        std::printf("Room pulse %d: onset %d/%d, wet energy %+.2f dB, late fraction %.6f\n",
                    side,first,fast,10*std::log10(candidate/original),tail/candidate);
        assert(first>=0 && fast>=0 && std::abs(first-fast)<=8);
        assert(candidate>0 && tail<candidate*0.01);
    }
}
static void reflectionOctet()
{
    // One 8-clock pulse per channel, wet output only. Exercise a full
    // second of work-area wrapping, then check the tail has decayed.
    for(int side=0;side<2;side++) {
        SPUCore a;prepare(a,0,true);SPUCore b=a;
        double original=0,candidate=0,tail=0;
        int first=-1,fast=-1;
        for(int i=0;i<44100;i+=8) {
            int l=!i && !side?24000:0,r=!i && side?24000:0;
            int32_t x[8],y[8];
            b.m_reverb.ProcessRoomEight(b.m_ram,sizeof(b.m_ram),l,r,x,y);
            for(int j=0;j<8;j++) {
                int32_t u,v;
                a.m_reverb.ProcessRoomLite(a.m_ram,sizeof(a.m_ram),l,r,&u,&v);
                original+=double(u)*u+double(v)*v;
                double e=double(x[j])*x[j]+double(y[j])*y[j];
                candidate+=e;
                if(i>40000)tail+=e;
                if(first<0 && (std::abs(u)>8 || std::abs(v)>8))first=i+j;
                if(fast<0 && (std::abs(x[j])>8 || std::abs(y[j])>8))fast=i+j;
            }
            assert(a.m_reverb.m_currentAddress==b.m_reverb.m_currentAddress);
            assert(a.m_reverb.m_resamplePos==b.m_reverb.m_resamplePos);
        }
        std::printf("Room8 pulse %d: onset %d/%d, wet energy %+.2f dB, late fraction %.6f\n",
                    side,first,fast,10*std::log10(candidate/original),tail/candidate);
        assert(first>=0 && fast>=0 && std::abs(first-fast)<=8);
        assert(candidate>0 && tail<candidate*0.01 && std::abs(10*std::log10(candidate/original))<4.0);
    }
}
static void groupHandoff(int mode)
{
    SPUCore a;
    prepare(a,10,true);
    old_spu_mixer(mode);
    int16_t pcm[1024],ref[1024];
    unsigned before=old_spu_group_frames();
    const unsigned octets=old_spu_octet_frames();
    for(unsigned n=0;n<40;n++)a.RenderFrames(pcm,512);
    assert(old_spu_octet_frames()-octets==(mode==9 ? 40u*512 : 0u));
    assert(old_spu_group_frames()==before+40*512);
    // Compare each fallback to mode 7 starting with the same live tail.
    for(unsigned reason=0;reason<7;reason++) {
        SPUCore x=a;
        if(reason==0) {
            x.SetCdAudioEnable(true);x.SetCdAudioReverb(true);
            x.SetCdVolume(0x7000,0x6000);
            for(unsigned i=0;i<512;i++)x.PushCdStereoFrame(i*24,-int(i)*15);
        }
        if(reason==1)x.m_reverb.SetRegisterRaw(0,0x3f3f);
        if(reason==2)x.SetVoiceNoiseMode(1,true);
        if(reason==3)x.RenderFrames(pcm,1);
        if(reason==4)x.m_reverb.SetBaseAddress(0xfe00);
        if(reason==6)x.SetMute(1);
        const unsigned n=reason==5?511:512;
        SPUCore y=x;
        before=old_spu_group_frames();
        old_spu_mixer(7);x.RenderFrames(ref,n);
        old_spu_mixer(mode);y.RenderFrames(pcm,n);
        assert(old_spu_group_frames()==before);
        sameState(x,y);
        assert(!std::memcmp(pcm,ref,n*2*sizeof(int16_t)));
        assert(!std::memcmp(x.m_ram,y.m_ram,sizeof(x.m_ram)));
    }
    std::puts("PASS live tail handoff: XA, registers, noise, phase, base, odd length");
}
static void bankTest(int mode)
{
    for(bool wet:{false,true}) {
        SPUCore a;prepare(a,10,wet);SPUCore b=a;
        unsigned before=old_spu_group_frames();
        double energy=0,newEnergy=0,error=0;
        for(int i=0;i<512;i++) {
            // Patch a looping bank in place, including the predictor header.
            if(i%17==0) {
                unsigned addr=0x2000+(i%10)*512;
                a.m_ram[addr]=b.m_ram[addr]=((i%5)<<4)|4;
                a.m_ram[addr+15]=b.m_ram[addr+15]=rnd()>>16;
            }
            int16_t pcm[1024],candidate[1024];
            unsigned frames=128u<<(i%3);
            old_spu_mixer(7);a.RenderFrames(pcm,frames);
            old_spu_mixer(mode);b.RenderFrames(candidate,frames);
            sameState(a,b);
            for(unsigned j=0;j<2*frames;j++) {
                double d=double(pcm[j])-candidate[j];
                energy+=double(pcm[j])*pcm[j];error+=d*d;
                newEnergy+=double(candidate[j])*candidate[j];
            }
        }
        unsigned fast=old_spu_group_frames()-before;
        if(!wet)assert(error==0);
        else {
            assert(fast>0);
            double db=10*std::log10(newEnergy/energy);
            std::printf("Room 7/%d: %.2f dB SNR, %+.3f dB, %u groups\n",
                        mode,10*std::log10(energy/error),db,fast/(mode==8?4:8));
            assert(std::abs(db)<1.0 && energy>error*10);
        }
    }
}
#endif
int main() {
#ifdef SH_SPU_ROOM_SPECIALIZATION
    roomTest();
#endif
    stress(3);
    stress(5);
    stress(6);
    stress(7);
    stress(8);
    stress(9);
#ifdef SH_SPU_ROOM_GROUP
    for(int mode : {8,9}){bankTest(mode);groupHandoff(mode);}
    reflectionTest();reflectionOctet();
    for(unsigned rate=0;rate<64;rate++) {
        SPUCore a;prepare(a,2,true);
        a.m_noiseCount=rnd();a.m_noiseClock=rate;
        SPUCore b=a;
        for(unsigned n=0;n<40;n++) {
            int16_t l[1024],r[1024];
            unsigned frames=4*((rnd()%128)+1);
            old_spu_mixer(7);a.RenderFrames(l,frames);
            old_spu_mixer(9);b.RenderFrames(r,frames);
            sameState(a,b);
        }
    }
    puts("PASS shared noise counters and 4/8 alignment transitions");
#endif
    unsigned changed=old_spu_changing_voices();
    for(int count:{6,10,20}) {
        SPUCore a;prepare(a,count,true);SPUCore b=a;
        double energy=0,error=0;
        for(int i=0;i<300;i++) {
            int16_t pcm[1024],candidate[1024];
            unsigned frames=128u<<(i%3);
            int k=i%count;
            for(auto s:{&a,&b}) {
                auto& v=s->m_voices[k];
                v.envPhase=EnvPhase::Release;v.envLevel=21000;v.attr.rr=13;
                if(i%11==0)v.blockLoopEnd=v.forceReleaseOnBlockEnd=true;
            }
            old_spu_mixer(6);a.RenderFrames(pcm,frames);
            old_spu_mixer(7);b.RenderFrames(candidate,frames);
            sameState(a,b);
            for(unsigned j=0;j<2*frames;j++) {
                double d=double(pcm[j])-candidate[j];
                energy+=double(pcm[j])*pcm[j];error+=d*d;
            }
        }
        std::printf("Release voices=%d SNR %.2f dB\n",count,10*std::log10(energy/error));
        assert(energy>error*100);
    }
    for(int count:{6,10,20}) {
        SPUCore a;prepare(a,count,true);SPUCore b=a;
        unsigned before=old_spu_eighth_voices();
        double energy=0,error=0,level=0;
        for(int i=0;i<128;i++) {
            int16_t pcm[1024],candidate[1024];
            unsigned frames=128u<<(i%3);
            old_spu_mixer(6);a.RenderFrames(pcm,frames);
            old_spu_mixer(7);b.RenderFrames(candidate,frames);
            sameState(a,b);
            for(unsigned j=0;j<2*frames;j++) {
                double d=double(pcm[j])-candidate[j];
                energy+=double(pcm[j])*pcm[j];error+=d*d;
                level+=double(candidate[j])*candidate[j];
            }
        }
        assert(old_spu_changing_voices()>changed);
        const unsigned bass=old_spu_eighth_voices()-before;
        assert(bass && bass<=128u*count && energy>error*250 && std::abs(10*std::log10(level/energy))<0.25);
        std::vector<double> t[2];
        for(int i=0;i<9;i++)for(int k=0;k<2;k++) {
            int m=k^(i&1);t[m].push_back(bench(count,6+m));
        }
        for(auto& row:t)std::sort(row.begin(),row.end());
        std::printf("mode 6/7 voices=%d SNR %.2f dB level %+.4f dB bass %u/%d host median us/block %.2f / %.2f\n",
            count,10*std::log10(energy/error),10*std::log10(level/energy),bass,128*count,t[0][4],t[1][4]);
    }
    for(int count:{6,10,20}) {
        SPUCore a;prepare(a,count,true);SPUCore b=a;
        unsigned before=old_spu_quarter_voices();
        double energy=0,error=0,level=0;
        for(int i=0;i<128;i++) {
            int16_t pcm[1024],candidate[1024];
            unsigned frames=(i&1)?256:512;
            old_spu_mixer(4);a.RenderFrames(pcm,frames);
            old_spu_mixer(6);b.RenderFrames(candidate,frames);
            sameState(a,b);
            for(unsigned j=0;j<2*frames;j++) {
                double d=double(pcm[j])-candidate[j];
                energy+=double(pcm[j])*pcm[j];error+=d*d;
                level+=double(candidate[j])*candidate[j];
            }
        }
        const unsigned quarter=old_spu_quarter_voices()-before;
        const double snr=10*std::log10(energy/error),db=10*std::log10(level/energy);
        std::vector<double> t[2];
        for(int i=0;i<7;i++)for(int k=0;k<2;k++) {
            int m=k^(i&1);t[m].push_back(bench(count,4+2*m));
        }
        for(auto& row:t)std::sort(row.begin(),row.end());
        std::printf("mode 4/6 voices=%d SNR %.2f dB level %+.4f dB quarter %u/%d host median us/block %.2f / %.2f\n",
            count,snr,db,quarter,128*count,t[0][3],t[1][3]);
        assert(quarter && snr>25 && std::abs(db)<0.25);
    }
    for(int count:{6,10,20}) {
        SPUCore a;prepare(a,count,true);SPUCore b=a;
        double energy=0,error=0;
        for(int i=0;i<96;i++) {
            int16_t pcm[1024],candidate[1024];
            old_spu_mixer(4);a.RenderFrames(pcm,512);
            old_spu_mixer(5);b.RenderFrames(candidate,512);
            sameState(a,b);
            for(int j=0;j<1024;j++) {
                double d=double(pcm[j])-candidate[j];
                energy+=double(pcm[j])*pcm[j];error+=d*d;
            }
        }
        assert(energy>error*100000);
        std::printf("mode 4/5 voices=%d SNR %.2f dB host us/block %.2f / %.2f\n",count,
            10*std::log10(energy/error),bench(count,4),bench(count,5));
    }
    for(unsigned i:{2,6,14,32,55,80,120,165,200})compare(1,false,i,0x1000);
    compare(10,false,0,0);compare(10,true,0,0);
    for(int count:{6,10,20}) {
        std::vector<double> t[2];
        for(int i=0;i<7;i++)for(int k=0;k<2;k++) {
            int m=k^(i&1);
            t[m].push_back(bench(count,2+m));
        }
        for(auto& row:t)std::sort(row.begin(),row.end());
        std::printf("host-only median us/block voices=%d mode2=%.2f mode3=%.2f\n",count,t[0][3],t[1][3]);
    }
}
