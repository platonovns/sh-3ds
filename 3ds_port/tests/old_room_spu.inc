// Included from old_lite_spu.cpp against the generated private 3DS reverb.
extern "C" unsigned old_spu_room_blocks();
static void roomTest()
{
    SPUCore a,b;
    prepare(a,10,true);b=a;
    unsigned accelerated=0;
    for(int n=0;n<1500;n++) {
        const int mode=n<500 ? 1 : (n/17)%10;
        SpuReverbAttr r{};
        r.mask=SPU_REV_DEPTHL|SPU_REV_DEPTHR;
        if(!n || n%17==0)r.mask|=SPU_REV_MODE;
        r.mode=mode;r.depth={(short)(rnd()>>16),(short)(rnd()>>16)};
        for(auto s:{&a,&b}) {
            s->SetReverbModeParam(r);
            s->SetReverbMasterEnable(n%5!=0);
            s->SetCdAudioEnable(true);
            s->SetCdVolume(0x7000,0x6000);
            s->SetCdAudioReverb(true);
            if(n%101==0)s->ClearReverbWorkArea();
            // The requested algorithm must be bypassed for custom registers
            // and modified work area even if the high-level mode says Room.
            if(n==200)s->m_reverb.SetRegisterRaw(0,0x3f3f);
            if(n==276)s->m_reverb.SetBaseAddress(0xfe00);
        }
        const unsigned sizes[]={1,2,27,64,127,221,511,512,512,512,513};
        const unsigned frames=sizes[n%11];
        for(unsigned i=0;i<frames;i++) {
            short l=rnd()>>16, right=rnd()>>16;
            if(n==0){l=32767;right=-32768;}
            a.PushCdStereoFrame(l,right);b.PushCdStereoFrame(l,right);
        }
        int16_t pcm[1026],candidate[1026];
        old_spu_mixer(3);a.RenderFrames(pcm,frames);
        unsigned previous=old_spu_room_blocks();
        int request=n%19?4:3;
        old_spu_mixer(request);b.RenderFrames(candidate,frames);
        unsigned fast=old_spu_room_blocks()-previous;
        if((b.m_reverbAttr.mode&255)!=1 || n==200 || n==276 || request!=4)assert(!fast);
        accelerated+=fast;
        sameState(a,b);
        assert(!std::memcmp(pcm,candidate,frames*2*sizeof(int16_t)));
        assert(!std::memcmp(a.m_ram,b.m_ram,sizeof(a.m_ram)));
        assert(!std::memcmp(a.m_reverb.m_downsampleBuffer,b.m_reverb.m_downsampleBuffer,
                            sizeof(a.m_reverb.m_downsampleBuffer)));
        assert(!std::memcmp(a.m_reverb.m_upsampleBuffer,b.m_reverb.m_upsampleBuffer,
                            sizeof(a.m_reverb.m_upsampleBuffer)));
    }
    assert(accelerated>400);
    std::printf("PASS 1500 reverb blocks, %u specialized, exact PCM/RAM/FIR history\n",accelerated);
    for(int count:{0,6,10,20}) {
        std::vector<double> t[2];
        for(int i=0;i<11;i++)for(int k=0;k<2;k++) {
            int m=k^(i&1);
            t[m].push_back(bench(count,3+m));
        }
        for(auto& row:t)std::sort(row.begin(),row.end());
        std::printf("Host median us/block voices=%d mode3=%.2f mode4=%.2f\n",count,t[0][5],t[1][5]);
    }
}
