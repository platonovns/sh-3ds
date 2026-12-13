"""Validate run.py --text-preview --stereo 100 on a disposable Old or New profile."""
import json
import sys
from pathlib import Path
import numpy as np
from stereo_check import pair, match

def check(folder):
    run=json.loads((folder/"results.json").read_text())
    assert run["completed"] and run["stereo"]==100
    new=run["final"]["game3ds_is_new"]
    shifts=[]
    for n in (1,2,3):
        l,r=pair(folder/f"preview-{n}.png")
        assert min(l[:160].std(),r[:160].std())>8, "Missing room"
        if not new:
            assert np.array_equal(l,r)
        elif n==1:
            disparities=[x for x,y in match(l,r) if not y]
            assert len(disparities)>20 and len(set(disparities))>=3
        mask=[eye[177:195,80:320].min(axis=2)>190 for eye in (l,r)]
        assert mask[0].sum()>65
        score,dx=max((np.count_nonzero(mask[0]&np.roll(mask[1],x,axis=1)),x) for x in range(-10,11))
        assert score>=.98*mask[0].sum()
        shifts.append(dx)
    assert shifts==[0,0,-4 if new else 0], shifts
    print(run["build"],"New" if new else "Old","preview PASS",shifts)

if __name__=="__main__":
    for name in sys.argv[1:]:
        check(Path(name))
