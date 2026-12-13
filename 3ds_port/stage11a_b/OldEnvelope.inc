// Cache rate decoding only for one voice within one MixSteadyBus call.
// No register writes can interleave with it. End+Mute may enter Release
// between calls, so inspect the phase again even within the same block.
struct OldEnvelope {
    EnvPhase phase=EnvPhase::Off;
    int delta=0;
    unsigned inc=0,shift=0;
    bool exponential=false;

    void bind(const SPUVoiceState& v)
    {
        phase=v.envPhase;
        unsigned rate;
        bool down;
        switch(phase) {
        case EnvPhase::Attack:
            rate=v.attr.ar&127;down=false;exponential=v.attr.a_mode!=0;break;
        case EnvPhase::Sustain:
            rate=v.attr.sr&127;down=(v.attr.s_mode&2)!=0;exponential=(v.attr.s_mode&1)!=0;break;
        case EnvPhase::Decay:
            rate=(v.attr.dr&15)*4;down=true;exponential=true;break;
        case EnvPhase::Release:
            rate=(v.attr.rr&31)*4;down=true;exponential=v.attr.r_mode!=0;break;
        default: inc=0;return;
        }
        shift=rate>>2;
        int magnitude=7-(rate&3);
        delta=(down ? -magnitude-1 : magnitude)*(1<<((shift<11)?11-shift:0));
        inc=0x8000u>>((shift>11)?shift-11:0);
        // No step field in Release. The all-ones value there is 31.
        if(!inc && rate!=127 && !(phase==EnvPhase::Release && shift==31))inc=1;
    }

    // True commits every tick. False commits none, allowing the scalar
    // stepper to handle a phase or exponential-rate boundary exactly.
    bool advance(SPUVoiceState& v,unsigned ticks)
    {
        if(phase!=v.envPhase)bind(v);
        if(v.envCounter>=0x8000u || unsigned(v.envLevel)>0x8000u)return false;
        if(!inc || !ticks)return true;
        int level=v.envLevel;
        unsigned add=inc;
        int step=delta;
        if(exponential && step>0 && level>0x6000) {
            if(shift<10)step/=4;
            else if(shift==10){step/=2;add/=2;}
            else if(add>1){add/=4;if(!add)add=1;}
        }
        unsigned end=v.envCounter+ticks*add;
        unsigned events=end>>15;
        if(events) {
            if(step<0) {
                if(exponential) {
                    // Exact truncation towards zero for the negative product,
                    // retaining StepGenericEnvelope's minimum one-unit decay.
                    while(events-- && level>0) {
                        int drop=(-step*level)>>15;
                        level-=drop?drop:1;
                    }
                } else {
                    level+=step*int(events);
                    if(level<0)level=0;
                }
                if(phase==EnvPhase::Decay && level<=(int(v.attr.sl)+1)*0x800)return false;
            } else {
                level+=step*int(events);
                if(phase==EnvPhase::Attack && level>=0x7fff)return false;
                if(exponential && v.envLevel<=0x6000 && level>0x6000)return false;
                if(level>0x7fff)level=0x7fff;
            }
            v.envLevel=level;
        }
        v.envCounter=end&0x7fff;
        return true;
    }
};
