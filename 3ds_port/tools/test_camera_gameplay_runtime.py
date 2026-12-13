"""ARM diagnostic: real player update, animation and swept collision in MAP2.

The separate development ELF provides an initial scene; no diagnostic ELF is
published. Camera choice, pad and the initial pose are fixture inputs. World
positions and combat state are observed from the actual game each frame.
"""
import json,math,os,struct,time
from pathlib import Path
from unicorn.arm_const import UC_ARM_REG_PC

path=Path(__file__).with_name('test_stage10_cafe_combat_runtime.py')
ns={'__file__':str(path),'__name__':'camera_runtime'}
exec(compile(path.read_text().split('r=CombatRunner();run=')[0],str(path),'exec'),ns)
game=ns['game']; p=game.port

class Movement(ns['CombatRunner']):
    def __init__(self):
        super().__init__();self.ready=0;self.phase='boot';self.case={};self.age=0;self.rows=[]
        if '__syscall_getreent' in game.symbols:
            self.bridge('__syscall_getreent',lambda *_:self.ret(0x20006000))
        self.bridge('game3ds_read_analog',self.analog)
        raw=struct.unpack('<30I',self.uc.mem_read(game.symbols['stage10_reload_fields'],120))
        self.reload_fields=list(zip(raw[::2],raw[1::2]))
    def fopen(self,path,mode,*args):
        name=bytes(self.uc.mem_read(path,256)).split(b'\0')[0].decode()
        if name not in ('sdmc:/3ds/silenthill/sh1.bin','sdmc:/3ds/silenthill/sh1.cue'):
            self.ret(0);return
        return super().fopen(path,mode,*args)
    def analog(self,cx,cy,rx,ry):
        values=(0,0,0,0) if self.phase=='boot' else self.case.get('analog',(0,0,0,0))
        if self.phase!='boot' and self.case.get('hold') and self.age>=30:values=(0,0,0,0)
        for addr,value in zip((cx,cy,rx,ry),values):self.uc.mem_write(addr,struct.pack('<i',value))
        self.ret()
    def read_pad(self,*_):
        if self.state!=11:return game.GameRunner.read_pad(self)
        if self.phase=='boot':self.ret((2|(1<<3)) if self.ticks%20<2 else 0)
        else:
            held=self.case.get('keys',0)
            if self.case.get('fire') and self.age%20<3:held|=2
            self.ret(held)
    def tick(self,*_):
        self.ticks+=1
        row=[int.from_bytes(self.uc.mem_read(game.symbols['g_SysWork']+a,n),'little',signed=True) for a,n in self.fields]
        if self.phase=='boot':
            if row[0]==0 and self.map==10:
                self.uc.mem_write(game.symbols['camera_mode'],struct.pack('<I',3))
                self.uc.mem_write(game.symbols['control_mode'],struct.pack('<I',1))
                camera_live=int.from_bytes(self.uc.mem_read(game.symbols['alt_active'],4),'little')
                self.ready=self.ready+1 if camera_live else 0
            else:self.ready=0
            if self.ready==10:
                self.file_state={h:(f.name,f.tell()) for h,f in self.handles.items()}
                self.stopped=True;self.uc.emu_stop()
        else:
            self.age+=1
            a,n=self.reload_fields[3]
            self.rows.append(dict(age=self.age,sys=row[0],x=row[13],z=row[14],yaw=row[15],
                state=row[3],lower=int.from_bytes(self.uc.mem_read(game.symbols['g_SysWork']+a,n),'little'),
                camera=int.from_bytes(self.uc.mem_read(game.symbols['alt_yaw'],4),'little',signed=True),
                pitch=int.from_bytes(self.uc.mem_read(game.symbols['alt_pitch'],4),'little',signed=True),
                dt=int.from_bytes(self.uc.mem_read(game.symbols['g_DeltaTime'],4),'little',signed=True),
                aim=row[21],ammo=row[17]))
            if self.age>=self.case.get('frames',75):self.stopped=True;self.uc.emu_stop()
    def vblank(self,*_):
        self.frames+=1;self.title_age=self.title_age+1 if self.state==7 else 0;self.ret()

r=Movement();boot=game.run(r,seconds=240)
assert r.ready==10 and not any(boot[k] for k in ('failure','invalid','exception')),boot
regions=[(start,bytes(r.uc.mem_read(start,end-start+1))) for start,end,_ in r.uc.mem_regions()]
context=r.uc.context_save();baseline_frames=r.frames;baseline_ticks=r.ticks
directions={'forward':(0,156),'back':(0,-156),'left':(-156,0),'right':(156,0),
            'diagonal_fr':(110,110),'diagonal_fl':(-110,110),
            'diagonal_br':(110,-110),'diagonal_bl':(-110,-110)}
cases=[]
cases.append(dict(name='original_tank_forward',camera=0,control=0,keys=1<<6,
                  analog=(0,0,0,0),expect=(0,156)))
for camera in (1,2,3):
    for aiming in (False,True):
        for name,(x,z) in directions.items():
            cases.append(dict(name=f'{camera}_{"aim" if aiming else "free"}_{name}',camera=camera,
                keys=(1<<15) if aiming else 0,analog=(x,z,0,0),expect=(x,z)))
for camera in (1,2,3):
    cases.append(dict(name=f'{camera}_aim_fire_right',camera=camera,keys=1<<15,fire=True,
                      analog=(156,0,0,0),expect=(156,0)))
    cases.append(dict(name=f'{camera}_free_run_forward',camera=camera,keys=1<<11,
                      analog=(0,156,0,0),expect=(0,156)))
for camera in (1,2,3):
    cases.append(dict(name=f'{camera}_look_hold',camera=camera,keys=0,hold=True,frames=1000,
                      analog=(0,0,0,-156),expect=(0,0)))
results=[]
for case in cases:
    only=os.environ.get('SH_CAMERA_CASE')
    if only and not any(part in case['name'] for part in only.split(',')):continue
    for start,data in regions:r.uc.mem_write(start,data)
    r.uc.context_restore(context)
    r.handles={h:open(name,'rb') for h,(name,pos) in r.file_state.items()}
    for h,(name,pos) in r.file_state.items():r.handles[h].seek(pos)
    r.phase='case';r.case=case;r.age=0;r.rows=[];r.frames=baseline_frames;r.ticks=baseline_ticks;r.stopped=False
    for name,value in (('control_mode',case.get('control',1)),('camera_mode',case['camera']),('alt_seed',0)):
        r.uc.mem_write(game.symbols[name],struct.pack('<I',value))
    for index,value in ((13,0),(14,265*4096)):
        a,n=r.fields[index];r.uc.mem_write(game.symbols['g_SysWork']+a,struct.pack('<i',value))
    a,n=r.fields[15];r.uc.mem_write(game.symbols['g_SysWork']+a,struct.pack('<h',2048))
    start=time.monotonic();error=None
    try:
        while not r.stopped and time.monotonic()-start<(360 if case.get('hold') else 180):
            r.uc.emu_start(r.uc.reg_read(UC_ARM_REG_PC),0x30000000,timeout=30_000_000,count=200_000_000)
    except Exception as exc:error=repr(exc)
    for f in r.handles.values():f.close()
    assert r.rows,(case,error,r.failure,r.invalid)
    first,last=r.rows[0],r.rows[-1];dx=last['x']-first['x'];dz=last['z']-first['z']
    # Compare against the camera actually published after its initialization,
    # rather than assuming that the room-entry transition has kept a fixture yaw.
    theta=(2048 if case.get('control')==0 else r.rows[min(20,len(r.rows)-1)]['camera'])*(2*math.pi/4096)
    sx,sz=case['expect']
    ex=math.cos(theta)*sx+math.sin(theta)*sz
    ez=-math.sin(theta)*sx+math.cos(theta)*sz
    denom=math.hypot(dx,dz)*math.hypot(ex,ez)
    alignment=(dx*ex+dz*ez)/denom if denom else 0
    result=dict(case=case['name'],delta=[dx,dz],alignment=alignment,frames=r.age,
                aim_seen=any(row['aim'] for row in r.rows),ammo_start=first['ammo'],ammo_end=last['ammo'],
                camera_start=first['camera'],camera_settled=r.rows[20]['camera'],camera_end=last['camera'],
                pitch_after_input=r.rows[min(40,len(r.rows)-1)]['pitch'],pitch_end=last['pitch'],
                held_seconds=sum(row['dt'] for row in r.rows[40:])/4096,
                trace=[r.rows[i] for i in (0,5,10,20,40,74)],error=error,failure=r.failure,invalid=r.invalid)
    results.append(result);print(json.dumps(result),flush=True)
    output='camera-gameplay-runtime-selected.json' if only else 'camera-gameplay-runtime.json'
    (p/'build'/output).write_text(json.dumps(results,indent=2)+'\n')
    assert not error and not r.failure and not r.invalid and r.age==case.get('frames',75),result
    if case.get('hold'):
        assert result['held_seconds']>=15 and result['pitch_after_input']!=0 and result['pitch_after_input']==result['pitch_end'],result
        continue
    assert math.hypot(dx,dz)>512 and alignment>.75,result
    if case.get('keys',0)&(1<<15):assert result['aim_seen'],result
    if case['camera']==3:assert result['camera_settled']==result['camera_end'],result
    if case['camera']==3 or case.get('keys',0)&(1<<15):
        assert abs(((last['yaw']-last['camera']+2048)&4095)-2048)<=24,result
    if case.get('fire'):assert result['ammo_end']<result['ammo_start'],result
if not os.environ.get('SH_CAMERA_CASE'):
    indexed={r['case']:r for r in results}
    for camera in (1,2,3):
        for state in ('free','aim'):
            base=indexed[f'{camera}_{state}_forward']['delta']
            base_dist=math.hypot(*base)
            for direction in ('fr','fl','br','bl'):
                diagonal=indexed[f'{camera}_{state}_diagonal_{direction}']['delta']
                assert math.hypot(*diagonal)<=base_dist+1,(camera,state,direction,base,diagonal)
        run=indexed[f'{camera}_free_run_forward']['delta']
        walk=indexed[f'{camera}_free_forward']['delta']
        assert math.hypot(*run)>math.hypot(*walk)*1.2,(camera,walk,run)
print('PASS: selected actual-world movement cases')
