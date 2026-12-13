"""Compare ordered draw payloads from the actual boot and opening ARM code."""
import os, sys, struct, hashlib
from pathlib import Path
from unicorn.arm_const import UC_ARM_REG_SP
os.environ["SH_GAME_ELF"]=str(Path("silenthill_game.elf").resolve())
os.environ["SH_STAGE9_REGRESSION"]="1"
sys.path.insert(0,"tools")
import run_arm_game as game
game.runtime.ROOT=Path(sys.argv[1])

class Opening(game.GameRunner):
    def __init__(self,mode):
        super().__init__()
        self.digest=hashlib.sha256()
        for name in ("game_audio_lock","game_audio_unlock","game_xa_lock","game_xa_unlock"):
            if name in game.symbols: self.bridge(name,lambda *_: self.ret())
        if "__syscall_getreent" in game.symbols:
            self.bridge("__syscall_getreent",lambda *_: self.ret(0x20004000))
        self.bridge("game_fmv_play",lambda *_: self.ret(1))
        for flag in ("old_light","old_geometry"):
            self.uc.mem_write(game.symbols[flag],struct.pack("<I",mode))

    def draw(self,ptr,count,page,clut):
        self.digest.update(struct.pack("<III",count,page,clut))
        self.digest.update(self.uc.mem_read(self.uc.reg_read(UC_ARM_REG_SP),8))
        self.digest.update(self.uc.mem_read(ptr,count*36))
        super().draw(ptr,count,page,clut)

for mode in ((0,1) if __name__=="__main__" else ()):
    r=Opening(mode)
    result=game.run(r)
    if result["exception"] or result["invalid"] or result["failure"] or r.scene_frame is None or r.frames<r.scene_frame+3:
        raise RuntimeError(result)
    counts=[int.from_bytes(r.uc.mem_read(game.symbols[k],4),"little") for k in ("old_vertices","old_lights")]
    summary=(r.frames,r.draw_count,r.digest.hexdigest())
    print(mode,counts,summary,flush=True)
    if not mode: before=summary
    else: assert before==summary and sum(counts)>0
