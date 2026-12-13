import subprocess as sp, tempfile, hashlib
from pathlib import Path
audio=Path('../pc_port/PsyCross/src/audio')
with tempfile.TemporaryDirectory() as td:
 d=Path(td)
 oracle=Path('tests/stage11a_spu_oracle.cpp').read_text()
 spans=oracle.split('int main()')[0]+(Path("tests/old_spu_spans.inc").read_text())
 for name,src in [('spans',spans),('oracle',oracle),('silent',oracle.split('int main()')[0]+Path('tests/stage11a_tracefix_targeted.inc').read_text())]:
  (d/'case.cpp').write_text(src)
  results=[]
  for mode in (0,1,2):
   (d/'stubs.cpp').write_text("""
#include <cstdio>
extern "C" unsigned game_spu_silent_fast_enabled(){return 1;}
extern "C" void game_spu_silent_fast_observe(unsigned,unsigned,unsigned,unsigned){}
extern "C" void old_spu_mixer(unsigned);
extern "C" void old_spu_counts(unsigned*,unsigned*);
extern "C" void old_spu_span_counts(unsigned*,unsigned*);
struct Test {
Test(){old_spu_mixer(MODE);}
~Test(){unsigned a,b;old_spu_counts(&a,&b);unsigned c,d;old_spu_span_counts(&c,&d);fprintf(stderr,"%u %u %u %u",a,b,c,d);}
} test;
""")
   sp.run(['g++','-std=c++17','-O2','-fwrapv','-DSH_STAGE11A_TRACEFIX=1','-DMODE='+str(mode),'-Istage11a_b','-Iinclude','-I'+str(audio),'-I../pc_port/PsyCross/include','-I../pc_port/PsyCross/include/psx','stage11a_b/PsyX_SPUCore.cpp',audio/'PsyX_SPUReverb.cpp',d/'case.cpp',d/'stubs.cpp','tests/stage9_core_stubs.cpp','-o',d/'case'],check=True)
   with (d/'out').open('wb') as out:
    run=sp.run([d/'case'],stdout=out,stderr=sp.PIPE,check=True)
   with (d/'out').open('rb') as raw: digest=hashlib.file_digest(raw,'sha256').hexdigest()
   hits=list(map(int,run.stderr.split()))
   print(name,mode,digest,hits)
   if mode:assert hits[1 if name=='silent' else 0]>0
   if mode==2:assert hits[2]==hits[0] and hits[3]>0
   results.append(digest)
  assert results[0]==results[1]==results[2]
