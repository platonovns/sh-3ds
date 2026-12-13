"""Use the existing ARM opening fixture to count work at each world width."""
from pathlib import Path
import sys
import struct
from collections import Counter
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0
import old_opening as base

class Width(base.Opening):
    def __init__(self,classic):
        super().__init__(1)
        self.work=Counter()
        self.uc.mem_write(base.game.symbols["game3ds_classic_view"],struct.pack("<I",classic))
        for name in ("func_80057B7C","Gfx_MeshDraw","func_80057658","DrawOTag","doCOP2"):
            address=base.game.symbols[name]
            self.uc.hook_add(UC_HOOK_CODE,self.width_hook(name),begin=address,end=address)
    def width_hook(self,name):
        def hit(uc,pc,size,user):
            if self.state!=11:return
            ptr=uc.reg_read(UC_ARM_REG_R0)
            if name=="doCOP2":
                op=ptr&63
                if op in (1,6,48):self.work[{1:"RTPS",6:"NCLIP",48:"RTPT"}[op]]+=1
                return
            self.work[name]+=1
            if name=="func_80057B7C":self.work["input_vertices"]+=uc.mem_read(ptr+1,1)[0]
            if name=="Gfx_MeshDraw":self.work["input_primitives"]+=uc.mem_read(ptr,1)[0]
        return hit
    def draw(self,ptr,count,page,clut):
        if self.state==11:
            self.work["submitted"]+=1
            self.work["submitted_vertices"]+=count
        super().draw(ptr,count,page,clut)

for classic in (0,1):
    r=Width(classic)
    result=base.game.run(r,seconds=400)
    assert r.scene_frame is not None and r.frames>=r.scene_frame+3 and not result["exception"] and not result["failure"],result
    print(classic,r.frames,r.work,flush=True)
