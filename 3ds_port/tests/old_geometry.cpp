// Compile against the game's actual GTE with SH_3DS_PORT, without SDK hooks.
#include <cstdio>
#include <cstring>
#include <ctime>
#include <cassert>
#define OLD_GEOMETRY_TEST
#include "../stage11a_b/PsyX_GTE.cpp"

static unsigned seed=0x218301;
static unsigned next32() { seed=1664525u*seed+1013904223u; return seed; }
static void reference(DVECTOR *xy,short *z,int n) {
    for(int i=0;i<n;i+=3) {
        for(int j=0;j<3;j++) {
            VX(j)=xy[i+j].vx; VY(j)=xy[i+j].vy; VZ(j)=z[i+j];
        }
        GTE_operator(0x0280030);
        for(int j=0;j<3;j++) {
            auto &s=gteRegs.CP2D.p[12+j];
            xy[i+j].vx=s.sw.l; xy[i+j].vy=s.sw.h;
            z[i+j]=gteRegs.CP2D.p[17+j].sw.l;
        }
    }
}
static void candidate(DVECTOR *xy,short *z,int n) {
    old_project_prefix(xy,z,n-6);
    reference(xy+n-6,z+n-6,6);
}
static void actor_nct(const signed char *src,int *out,int n)
{
    for(int i=0;i<n;i+=3) {
        for(int j=0;j<3;j++) {
            VX(j)=int(src[(i+j)*4])*32;
            VY(j)=int(src[(i+j)*4+1])*32;
            VZ(j)=int(src[(i+j)*4+2])*32;
        }
        GTE_operator(0x0D80420);
        out[i]=C2_RGB0;out[i+1]=C2_RGB1;out[i+2]=C2_RGB2;
    }
}

static void actor_lighting()
{
    signed char normals[4*99];
    int a[110],b[110];
    for(int k=0;k<20000;k++) {
        for(int j=0;j<32;j++) {
            gteRegs.CP2C.p[j].sd=next32();gteRegs.CP2D.p[j].sd=next32();
        }
        for(auto &c:normals)c=(signed char)(next32()>>24);
        C2_L21=C2_L22=C2_L23=C2_L31=C2_L32=C2_L33=0;
        if(k%2) {
            C2_RBK=next32()%2048; C2_GBK=next32()%2048; C2_BBK=next32()%2048;
            C2_LR1=next32()%4097; C2_LG1=next32()%4097; C2_LB1=next32()%4097;
            C2_L11=short(next32())>>3;
            C2_L12=short(next32())>>3;
            C2_L13=short(next32())>>3;
        }
        const int offset=k%11,n=4+k%96,prefix=(n-1)/3*3;
        if(k%7==0)C2_L33=1;
        memset(a,0x55,sizeof(a));memset(b,0x55,sizeof(b));
        auto start=gteRegs;
        actor_nct(normals,a+offset,n);
        auto expected=gteRegs;
        gteRegs=start;
        int skip=old_actor_normals(normals,b+offset,prefix);
        assert(skip==(k%7==0?0:prefix));
        if(skip) {
            int all[110];
            const int count=(n+2)/3*3;
            assert(old_actor_normals(normals,all,count)==count);
            assert(!memcmp(a+offset,all,count*sizeof(int)));
        }
        actor_nct(normals+skip*4,b+offset+skip,n-skip);
        assert(!memcmp(a,b,sizeof(a)));
        assert(!memcmp(&expected,&gteRegs,sizeof(expected)));
    }
    puts("20000 actor NCT meshes, packed colours, offsets, fallback and registers OK");
}

// Equivalent to PsyCross MTC2 for plain registers 12, 14 and 13.
#undef gte_ldsxy3
#undef gte_nclip
#define gte_ldsxy3(x,y,z) do { C2_SXY0=(x); C2_SXY2=(z); C2_SXY1=(y); } while (0)
#define gte_nclip() GTE_operator(0x01400006)
#include "../include/old_actor_clip.h"

static void actor_clipping()
{
    DVECTOR xy[256];
    unsigned char face[256][4];
    bool accepted[256],skip[256];
    unsigned operations=0;
    for (int k=0;k<20000;k++) {
        for (auto &v:xy) {
            v.vx=short(next32()>>16)>>(k%2?5:0);
            v.vy=short(next32()>>16)>>(k%2?5:0);
        }
        for (int j=0;j<32;j++) {
            gteRegs.CP2C.p[j].sd=next32();gteRegs.CP2D.p[j].sd=next32();
        }
        auto start=gteRegs;
        auto initialMac=m_mac0;
        auto initialSf=m_sf;
        const int n=k%256;
        for (int i=0;i<n;++i) {
            auto &v=face[i];
            for (auto &j:v)j=next32()>>24;
            if (i%2)v[3]=255;
            if (i%9==0)v[1]=v[2];
            skip[i]=(k%13==0 || i%11==8);
            if (skip[i])continue;
            auto load=[&](unsigned j,unsigned a) {
                gteRegs.CP2D.p[j].sw.l=xy[a].vx;
                gteRegs.CP2D.p[j].sw.h=xy[a].vy;
            };
            load(12,v[0]);load(13,v[1]);load(14,v[2]);
            gte_nclip();++operations;
            accepted[i]=(int)C2_MAC0>0;
            if (!accepted[i] && v[3]!=255) {
                load(12,v[3]);gte_nclip();++operations;
                accepted[i]=(int)C2_MAC0<0;
            }
        }
        auto expected=gteRegs;
        auto finalMac=m_mac0;
        auto finalSf=m_sf;
        gteRegs=start;m_mac0=initialMac;m_sf=initialSf;
        OldActorClip last={};
        for (int i=0;i<n;++i)
            if (!skip[i])assert(old_actor_front(xy,face[i],&last)==accepted[i]);
        old_actor_finish(xy,&last);
        assert(!memcmp(&expected,&gteRegs,sizeof(expected)));
        assert(finalMac==m_mac0 && finalSf==m_sf);
    }
    printf("20000 actor meshes, %u NCLIPs, winding, GTE and internal state OK\n",operations);
}

#include "../include/old_bone_matrix.h"

static void bone_reference(const MATRIX &in, MATRIX &out)
{
    for(int col=0; col<3; ++col) {
        C2_IR1=in.m[0][col]; C2_IR2=in.m[1][col]; C2_IR3=in.m[2][col];
        GTE_operator(0x049e012);
        out.m[0][col]=C2_IR1; out.m[1][col]=C2_IR2; out.m[2][col]=C2_IR3;
    }
}

static void bone_tail(const MATRIX &in, MATRIX &out)
{
    C2_IR1=in.t[0]; C2_IR2=in.t[1]; C2_IR3=in.t[2];
    GTE_operator(0x0498012);
    out.t[0]=C2_MAC1; out.t[1]=C2_MAC2; out.t[2]=C2_MAC3;
}

static void bone_matrices()
{
    const unsigned saved=seed;
    for(int i=0;i<50000;i++) {
        MATRIX a={},b={},ref,out;
        for(int j=0;j<32;j++) {
            gteRegs.CP2C.p[j].sd=next32();gteRegs.CP2D.p[j].sd=next32();
        }
        for(int r=0;r<3;r++) {
            b.t[r]=int(next32());
            for(int c=0;c<3;c++) {
                int shift=i%4;
                a.m[r][c]=i<2?-32768:short(next32())>>shift;
                b.m[r][c]=i<2?(i?32767:-32768):short(next32())>>shift;
            }
        }
        C2_R11=a.m[0][0]; C2_R12=a.m[0][1]; C2_R13=a.m[0][2];
        C2_R21=a.m[1][0]; C2_R22=a.m[1][1]; C2_R23=a.m[1][2];
        C2_R31=a.m[2][0]; C2_R32=a.m[2][1]; C2_R33=a.m[2][2];
        memset(&ref,0x55,sizeof(ref));
        memset(&out,0x55,sizeof(out));
        auto before=gteRegs;
        bone_reference(b,ref);
        bone_tail(b,ref);
        auto after=gteRegs;
        auto mac=m_mac3;
        gteRegs=before;
        old_bone_rotation(&a,&b,&out);
        bone_tail(b,out);
        assert(!memcmp(&ref,&out,sizeof(ref)));
        assert(!memcmp(&after,&gteRegs,sizeof(after)) && mac==m_mac3);
    }
    seed=saved;
    puts("PASS 50000 Q12 bone rotations, saturation and GTE state after RTIRTR");
}

static void bone_lighting()
{
    const unsigned saved=seed;
    for(int i=0;i<50000;i++) {
        MATRIX m={};
        for(auto &row:m.m)for(auto &v:row)v=short(next32())>>(i%4);
        C2_R11=m.m[0][0]; C2_R12=m.m[1][0]; C2_R13=m.m[2][0];
        C2_R21=m.m[0][1]; C2_R22=m.m[1][1]; C2_R23=m.m[2][1];
        C2_R31=m.m[0][2]; C2_R32=m.m[1][2]; C2_R33=m.m[2][2];
        SVECTOR dir={},l={},p={};
        dir.vx=short(next32());dir.vy=short(next32());dir.vz=short(next32());
        int x=int(next32()),y=int(next32()),z=int(next32());
        short gain=short(next32());
        old_bone_light(&m,gain,&dir,x,y,z,&l,&p);
        VX(0)=dir.vx; VY(0)=dir.vy; VZ(0)=dir.vz;
        GTE_operator(0x0486012);C2_IR0=gain;
        GTE_operator(0x198003d);
        assert(C2_IR1==l.vx && C2_IR2==l.vy && C2_IR3==l.vz);
        VX(0)=short(x); VY(0)=short(y); VZ(0)=short(z);
        GTE_operator(0x0486012);
        assert(C2_IR1==p.vx && C2_IR2==p.vy && C2_IR3==p.vz);
        C2_H=short(next32());C2_OFX=next32();C2_OFY=next32();
        C2_TRX=m.t[0]=short(x);C2_TRY=m.t[1]=short(y);C2_TRZ=m.t[2]=z%99000;
        DVECTOR xy;
        int depth=old_bone_origin(&m,&xy);
        VX(0)=VY(0)=VZ(0)=0;
        GTE_operator(0x0180001);
        assert(depth==C2_SZ3 && xy.vx==gteRegs.CP2D.p[14].sw.l && xy.vy==gteRegs.CP2D.p[14].sw.h);
    }
    seed=saved;
    puts("PASS 50000 transposed light transforms, gain, origin and fog depth");
}

static void bone_cones()
{
    const unsigned saved=seed;
    for(int k=0;k<200000;k++) {
        SVECTOR p={};
        short m[3][3]={};
        p.vx=k<3?-32768:short(next32())>>(k%16);
        p.vy=k<3?32767:short(next32())>>(k%16);
        p.vz=k<3?0:short(next32())>>(k%16);
        int length=k<3?k:int(next32()%56760);
        if(k%41==7)length=-length;
        if(k%13==9)length=1;
        const int d=length?length:1;
        C2_R11=m[0][0]=short(next32());C2_R12=m[0][1]=short(next32());C2_R13=m[0][2]=short(next32());
        C2_R21=short(-4096*p.vx/d);C2_R22=short(-4096*p.vy/d);C2_R23=short(-4096*p.vz/d);
        C2_R31=VX(0)=short(-p.vx);C2_R32=VY(0)=short(-p.vy);C2_R33=VZ(0)=short(-p.vz);
        C2_TRX=C2_TRY=C2_TRZ=0;
        C2_H=16;C2_OFX=C2_OFY=-1024*65536;
        C2_DQA=short(next32());C2_DQB=(k&1)?0:int(next32());
        GTE_operator(0x0180001);
        C2_OFX=13339999;C2_OFY=-12345678;C2_H=256;
        DVECTOR xy;
        int dp=old_bone_cone(m,&p,length,&xy);
        assert(dp==C2_IR0 && xy.vx==C2_SX2+1024 && xy.vy==C2_SY2+1024);
        assert(m[1][0]==C2_R21 && m[1][1]==C2_R22 && m[1][2]==C2_R23);
        assert(m[2][0]==C2_R31 && m[2][1]==C2_R32 && m[2][2]==C2_R33);
        assert(C2_H==256 && C2_OFX==(13339999&~65535) && C2_OFY==(-12345678&~65535));
    }
    seed=saved;
    puts("PASS 200000 exact cone projections, Q12 normalization and camera restore");
}

int main() {
    bone_cones();
    bone_lighting();
    bone_matrices();
    DVECTOR a[99],b[99]; short za[99],zb[99];
    unsigned vertices=0;
    for(int k=0;k<20000;k++) {
        for(int j=0;j<32;j++) {
            gteRegs.CP2C.p[j].sd=next32(); gteRegs.CP2D.p[j].sd=next32();
        }
        if(k%3) {
            C2_TRX=short(next32()); C2_TRY=short(next32()); C2_TRZ=next32()%64000;
            C2_H=k%2?256:16; C2_OFX=200<<16; C2_OFY=120<<16;
        }
        int n=9+3*(k%31);
        for(int j=0;j<n;j++) {
            a[j].vx=short(next32()>>8); a[j].vy=short(next32()>>8); za[j]=short(next32()>>8);
        }
        memcpy(b,a,n*sizeof(*a)); memcpy(zb,za,n*sizeof(*za));
        auto start=gteRegs;
        reference(a,za,n); auto expected=gteRegs;
        gteRegs=start;
        candidate(b,zb,n);
        assert(!memcmp(a,b,n*sizeof(*a)) && !memcmp(za,zb,n*sizeof(*za)));
        assert(!memcmp(&expected,&gteRegs,sizeof(expected)));
        DVECTOR actor[99]; short actorZ[99];
        // Repeat from fresh model-space data, including the padded lanes.
        for(int j=0;j<n;j++) {
            b[j].vx=short(next32()); b[j].vy=short(next32()); zb[j]=short(next32());
        }
        memcpy(a,b,n*sizeof(*a)); memcpy(za,zb,n*sizeof(*za));
        gteRegs=start; reference(a,za,n); expected=gteRegs;
        gteRegs=start;
        old_actor_project(b,zb,actor,actorZ,n-3);
        memcpy(actor+n-3,b+n-3,3*sizeof(*b));
        memcpy(actorZ+n-3,zb+n-3,3*sizeof(*zb));
        reference(actor+n-3,actorZ+n-3,3);
        assert(!memcmp(a,actor,n*sizeof(*a)) && !memcmp(za,actorZ,n*sizeof(*za)));
        assert(!memcmp(&expected,&gteRegs,sizeof(expected)));
        gteRegs=start;
        old_actor_project(b,zb,actor,actorZ,n);
        assert(!memcmp(a,actor,n*sizeof(*a)) && !memcmp(za,actorZ,n*sizeof(*za)));
        vertices+=n;
    }
    actor_clipping();
    actor_lighting();
    printf("%u vertices, 20000 register snapshots OK\n",vertices);
    for(int k=0;k<200000;k++) {
        C2_TRX=C2_TRY=C2_TRZ=0;
        C2_OFX=C2_OFY=-1024*65536; C2_H=16;
        C2_DQA=short(next32()); C2_DQB=next32();
        C2_R11=short(next32()); C2_R12=short(next32()); C2_R13=short(next32());
        C2_R21=short(next32()); C2_R22=short(next32()); C2_R23=short(next32());
        int shift=k%16;
        C2_R31=VX(0)=short(next32()>>8)>>shift;
        C2_R32=VY(0)=short(next32()>>8)>>shift;
        C2_R33=VZ(0)=short(next32()>>8)>>shift;
        int base=int(next32()%80), ceiling=next32()%256;
        GTE_operator(0x0180001);
        int u=C2_SX2+1024,v=C2_SY2+1024,d=C2_IR0;
        int a=((u*v+v*(d>>4))>>5)-16;
        int b0=(u>>1)+(d>>2);
        int expected=(a<0?0:a)+base+(b0>48?48:b0);
        assert(old_light_value(VX(0),VY(0),VZ(0),base,ceiling)==(expected>ceiling?ceiling:expected));
    }
    puts("200000 light samples OK");
    C2_OFX=C2_OFY=-1024*65536; C2_H=16;
    C2_DQA=-64; C2_DQB=4096*4096; C2_TRX=C2_TRY=C2_TRZ=0;
    C2_R11=C2_R22=4096; C2_R12=C2_R13=C2_R21=C2_R23=0;
    for(int fast=0;fast<2;fast++) {
        unsigned sum=0; clock_t begin=clock();
        for(int i=0;i<5000000;i++) {
            int x=(i&2047)-1024,y=((i*33)&2047)-1024,z=1024+(i&4095);
            if(fast) sum+=old_light_value(x,y,z,8,255);
            else {
                C2_R31=VX(0)=x; C2_R32=VY(0)=y; C2_R33=VZ(0)=z;
                GTE_operator(0x0180001);
                int u=C2_SX2+1024,v=C2_SY2+1024,d=C2_IR0;
                int a=((u*v+v*(d>>4))>>5)-16;
                int b0=(u>>1)+(d>>2);
                int l=(a<0?0:a)+8+(b0>48?48:b0);
                sum+=l>255?255:l;
            }
        }
        printf("light fast=%d ms=%.2f checksum=%u\n",fast,1000.*(clock()-begin)/CLOCKS_PER_SEC,sum);
    }
    C2_R11=C2_R22=C2_R33=4096;
    C2_OFX=200<<16; C2_OFY=120<<16; C2_R12=C2_R13=C2_R21=C2_R23=C2_R31=C2_R32=0;
    C2_TRX=C2_TRY=0; C2_TRZ=3000; C2_H=256;
    for(int i=0;i<99;i++) {
        a[i].vx=i*15-720; a[i].vy=i*7-300; za[i]=i*23;
    }
    for(int n=9;n<=99;n+=45) for(int fast=0;fast<2;fast++) {
        unsigned sum=0; clock_t begin=clock();
        for(int r=0;r<50000;r++) {
            memcpy(b,a,n*sizeof(*a)); memcpy(zb,za,n*sizeof(*za));
            (fast?candidate:reference)(b,zb,n);
            sum+=b[r%n].vx;
        }
        printf("n=%d fast=%d ms=%.2f checksum=%u\n",n,fast,1000.*(clock()-begin)/CLOCKS_PER_SEC,sum);
    }
}
