"""Run from 3ds_port. No ROM, physical GPU, emulator or production SD required."""
import os
from pathlib import Path
import subprocess as sp
import tempfile

port=Path(__file__).resolve().parents[1]
gpu=(port/'source/game_gpu.c').read_text()
def function(name):
    start=gpu.index('int '+name+'(')
    return gpu[start:gpu.index('\n}',start)+2]

with tempfile.TemporaryDirectory() as out:
    tmp=Path(out)
    bodies=[function('ClearImage'),function('StoreImage'),function('MoveImage')]
    bodies.append(next(s for s in gpu.splitlines() if s.startswith('int StoreImage2(')))
    (tmp/'old_gpu_bodies.inc').write_text('\n'.join(bodies)+'\n')
    game=(port/'source/main_game.c').read_text()
    (tmp/'old_window.inc').write_text(game[game.index('static void include_uv('):game.index('static Render3dsTexture *texture_for(')])
    cmd=[os.getenv('CC','gcc'),'-O2','-Wall','-Wextra','-Werror','-Wno-misleading-indentation',
         '-fwrapv','-ffunction-sections','-fdata-sections','-Iinclude','-Isource','-I'+str(tmp),
         'tests/old_feedback_test.c','source/psx_vram.c','source/game_texture_decode.c','-Wl,--gc-sections','-o',str(tmp/'test')]
    if os.getenv('SAN'):
        cmd+=['-fsanitize=address,undefined','-fno-sanitize-recover=all','-fno-omit-frame-pointer']
    for flags in ([],['-DTEST_OLD_TIMERS']):
        sp.run(cmd+flags,cwd=port,check=True)
        sp.run([tmp/'test'],check=True)
