// Re-enter after a partial block with different phase, rate, counter and
// pitch. Alternate looping and End+Mute to interrupt flat envelopes.
int main()
{
    static const unsigned pitches[]={0,1,0x7ff,0xfff,0x1000,0x1001,0x3fff,0xffff};
    static const unsigned lengths[]={1,2,6,7,27,28,29,53,128,511,512};
    for(unsigned scenario=0;scenario<16;++scenario) {
        PsyX::SPUCore s;
        seed=0x53505500+scenario;
        for(unsigned i=0x2000;i<0x6000;++i)s.m_ram[i]=random32()>>24;
        s.SetMasterVolume(0x3fff,0x3000);
        s.SetVoiceReverbSend(0x555555,true);
        for(unsigned i=0;i<24;++i) {
            auto& v=s.m_voices[i];
            unsigned addr=0x2000+i*256;
            v.curAddr=v.repeatAddr=addr;
            for(unsigned j=0;j<16;++j)
                s.m_ram[addr+16*j+1]=j==0?4:j==15?((i+scenario)%2?1:3):0;
            v.attr.volume={(short)random32(),(short)random32()};
            v.attr.volmode.left=v.attr.volmode.right=SPU_VOICE_DIRECT16;
        }
        for(unsigned step=0;step<33;++step) {
            for(unsigned i=0;i<24;++i) {
                auto& v=s.m_voices[i];
                v.attr.pitch=pitches[(i+step+scenario)%8];
                v.envPhase=i%3?PsyX::EnvPhase::Sustain:PsyX::EnvPhase::Release;
                v.envCounter=(step%3==0)?0x7fff:random32()&0x7fff;
                v.envLevel=i%4==0?0:i%4==1?32767:random32()&32767;
                v.attr.sr=(step*7+i+scenario)&127;
                v.attr.s_mode=(scenario+i)&3;
                v.attr.rr=(step+i)&31;
                v.attr.r_mode=scenario&1;
            }
            int16_t pcm[1024]={};
            s.RenderFrames(pcm,lengths[step%11]);
            bytes(pcm,sizeof(pcm));
            snapshot(s);
        }
    }
}
