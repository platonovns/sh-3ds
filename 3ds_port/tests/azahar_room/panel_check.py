"""Check both title and FMV scanout on Azahar's side-by-side screenshots."""
import argparse
import json
from pathlib import Path
import numpy as np
from stereo_check import pair


def check(folder):
    meta = json.loads((folder/"results.json").read_text())
    strength = meta["stereo"]/100 if meta["final"]["game3ds_is_new"] else 0
    front = int(6*strength+.5)
    rear = int(4*strength+.5)
    status = dict(build=meta["build"], name=folder.name, expected=[front,-rear])
    for state, name in [(7,"title"), (9,"movie")]:
        if state==9 and not meta["new_game"]:
            continue
        frames, lit = 0, 0
        for path in sorted(folder.glob(f"*state-{state}.png")):
            l,r = pair(path)
            if l.std() < 3 or l[:,60:340].std() < 3:
                continue
            x = 40+(front+1)//2
            # Pixel-for-pixel equality after cancelling the foreground parallax.
            if not np.array_equal(l[:,x:x+320],r[:,x-front:x-front+320]):
                raise ValueError(f"{path}: centre mismatch")
            frames += 1
            if not strength and not np.array_equal(l,r):
                raise ValueError(f"{path}: unexpected mono disparity")
            for start in (2,368):
                a = l[:,start:start+26]
                b = r[:,start+rear:start+rear+26]
                if a.mean()<4:
                    continue
                lit += 1
                if np.abs(a-b).mean() > .2:
                    raise ValueError(f"{path}: edge mismatch")
                if rear and np.abs(a-b).mean()>=np.abs(a-r[:,start:start+26]).mean():
                    raise ValueError(f"{path}: flat glow")
        if not frames or not lit:
            raise ValueError(f"{name}: no usable frames")
        status[name] = dict(frames=frames, edges=lit)
    if meta["new_game"]:
        movie=dict(line.split("=",1) for line in (folder/"fmv_last.txt").read_text().splitlines() if "=" in line)
        status["playback"]={k:int(movie[k]) for k in ("file","limit","shown","dropped","error","underflows")}
        if movie["error"]!="0" or movie["result"]!="0" or movie["limit"]!=movie["shown"] or movie["underflows"]!="0":
            raise ValueError(f"playback: {movie}")
    return status


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folders",type=Path,nargs="+")
    for folder in parser.parse_args().folders:
        print(json.dumps(check(folder)))
