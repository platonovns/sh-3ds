"""Run complete mesh functions from the linked 3DS ELF on synthetic inputs."""
import os, random, struct, subprocess
from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_BLOCK
from unicorn.arm_const import (UC_ARM_REG_R0, UC_ARM_REG_SP, UC_ARM_REG_LR,
    UC_ARM_REG_PC, UC_ARM_REG_C1_C0_2, UC_ARM_REG_FPEXC, UC_CPU_ARM_1176)

elf = "silenthill_game.elf"
data = open(elf, "rb").read()
nm = subprocess.check_output([os.environ["DEVKITARM"]+"/bin/arm-none-eabi-nm",elf],text=True)
sym = {s[2]:int(s[0],16) for line in nm.splitlines() if len(s:=line.split())==3}
uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
uc.ctl_set_cpu_model(UC_CPU_ARM_1176)
uc.reg_write(UC_ARM_REG_C1_C0_2,0xf00000)
uc.reg_write(UC_ARM_REG_FPEXC,0x40000000)
uc.mem_map(0x100000,0xf00000)
uc.mem_map(0x20000000,0x40000)
ph = struct.unpack_from("<I",data,28)[0]
size,n = struct.unpack_from("<HH",data,42)
for i in range(n):
    typ,off,addr,_,length = struct.unpack_from("<5I",data,ph+i*size)
    if typ==1: uc.mem_write(addr,data[off:off+length])

rng=random.Random(2301)
def put(at,fmt,*values):
    uc.mem_write(at,struct.pack("<"+fmt,*values))

mesh,sd,mat,sp,end=0x20000000,0x20001000,0x20003000,0x2003f000,0x2003ff00
env=sym["g_WorldEnvWork"]
gte=sym["gteRegs"]+128  # Skip CP0, then CP2D and CP2C are 128 bytes each.
put(env+3,"B",192)
put(env+20,"i",14)
put(env+32,"i",400)
uc.mem_write(env+204,bytes(range(128)))
put(mesh+16,"I",mesh+128)
put(sp,"I",mat+64)
put(mat+64,"hhhh",32,-44,170,0)
def block(uc,address,size,user):
    global instructions
    instructions+=size//4

uc.hook_add(UC_HOOK_BLOCK,block)
if os.getenv("AB_TIMERS"):
    # Deterministic clock for checking instrumentation only. No timing claims.
    from unicorn import UC_HOOK_CODE
    from unicorn.arm_const import UC_ARM_REG_R1
    clock=0
    def tick(uc,address,size,user):
        global clock
        clock+=1
        uc.reg_write(UC_ARM_REG_R0,clock)
        uc.reg_write(UC_ARM_REG_R1,0)
        uc.reg_write(UC_ARM_REG_PC,uc.reg_read(UC_ARM_REG_LR))
    put(sym["game_prof_enabled"],"I",1)
    uc.hook_add(UC_HOOK_CODE,tick,begin=sym["game3ds_ticks"],end=sym["game3ds_ticks"])
for light in (False,True):
    entry=sym["func_80057658" if light else "func_80057B7C"]
    totals=[0,0]
    hits=0
    for case in range(160):
        count=9+case%72
        offset=case%6
        put(mesh+1,"BB",count,20)
        put(env+1,"B",case%2)
        for j in range(20):
            put(mesh+128+4*j,"bbbB",rng.randint(-127,127),rng.randint(-127,127),rng.randint(-127,127),1+case%3)
        put(mat,"10h3i",4096,0,0,0,4096,0,0,0,4096,0,case,12,2400)
        uc.mem_write(sd,rng.randbytes(4096))
        for j in range(96):
            put(sd+4*j,"hh",rng.randint(-1600,1600),rng.randint(-1600,1600))
            put(sd+1068+2*j,"h",rng.randint(-1200,1200))
        uc.mem_write(sd+2580,bytes(range(90)))
        initial=bytes(uc.mem_read(sd,4096))
        for mode in range(2):
            uc.mem_write(sd,initial)
            uc.mem_write(gte,bytes(256))
            put(gte+128+96,"iiIii",200<<16,120<<16,256,-64,4096*4096)
            for k in ("old_geometry","old_light"): put(sym[k],"I",mode)
            counter=sym["old_lights" if light else "old_vertices"]
            put(counter,"I",0)
            for i,arg in enumerate((mesh,offset,sd,mat)): uc.reg_write(UC_ARM_REG_R0+i,arg)
            uc.reg_write(UC_ARM_REG_SP,sp)
            uc.reg_write(UC_ARM_REG_LR,end)
            instructions=0
            uc.emu_start(entry,end,count=2000000)
            assert uc.reg_read(UC_ARM_REG_PC)==end
            totals[mode]+=instructions
            out=bytes(uc.mem_read(sd,4096))+bytes(uc.mem_read(gte,256))
            if mode:
                hits+=struct.unpack("<I",uc.mem_read(counter,4))[0]
                assert out==expected,(case,light,[i for i in range(len(out)) if out[i]!=expected[i]][:15])
            else:
                assert not any(uc.mem_read(counter,4))
                expected=out
    if os.getenv("AB_TIMERS"):
        dt=struct.unpack("<I",uc.mem_read(sym["extra_ticks"]+4*int(light),4))[0]
        assert dt==320,dt
        print("Timer fired for all 320 calls, including both modes")
    assert hits
    print("light",light,"pairs",160,"hits",hits,"ARM block instructions",totals)
