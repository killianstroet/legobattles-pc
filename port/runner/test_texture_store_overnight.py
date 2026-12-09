"""Owned-copy validation; native input and explicitly recorded lobby test aids.

No changes to Claude's game logic. Use the held debug sockets from the driver.
Private save backups and raw observations stay under sweep/rb-sol, never git.
"""
import hashlib
import csv
import ctypes as ct
from ctypes import wintypes as wt
import json
from pathlib import Path
import shutil
import re
import struct
import subprocess
import time
from test_texture_store_lifecycle import Lifecycle, NAMES


def read(d, addr, size):
    return bytes.fromhex(d.req(dict(cmd='read_mem',addr=addr,len=size))['hex'])


def u32(d, addr):
    return int.from_bytes(read(d,addr,4),'little')


class Overnight(Lifecycle):
    def validate(self):
        pass # each study reports its observations; no automatic pass from missing actions

    def host_setup(self,ds):
        import coop_sweep as cs
        self.ds=ds
        cs.taps(ds[0],cs.HOST[:-1])
        ds[0].shot(self.out/'rules-host-B.png','B')
        print('Host rules controller ready:',self.out/'control.json',flush=True)
        deadline=time.monotonic()+600
        control=self.out/'control.json';reply=self.out/'control-reply.json'
        while time.monotonic()<deadline:
            if not control.exists():time.sleep(.1);continue
            a=json.loads(control.read_text(encoding='utf-8'));control.unlink()
            if a['op']=='continue-host':break
            self.action(a);reply.write_text(json.dumps(dict(ok=True,action=a)),encoding='utf-8')
        else:raise TimeoutError('Host rules setup')
        cs.taps(ds[0],cs.HOST[-1:])

    def capture(self,tag):
        super().capture(tag)
        if tag=='second-lobby' and self.args.study=='save':self.switch_pairing(2)

    def switch_pairing(self,pairing):
        # Use the existing ImGui Teams box through the runner's SDL-input API.
        # Fixed initial client height 384, normal font. Record all events and
        # require the host's normal rule page to arrive on every joiner.
        d=self.ds[0];events=[]
        def event(action,**kw):
            r=d.req(dict(cmd='frontend_input',action=action,**kw));events.append(dict(action=action,reply=r,**kw));assert r.get('ok'),r
        event('click',x=120,y=358,down=True);time.sleep(.15);event('click',x=120,y=358,down=False);time.sleep(.5)
        y=284+17*pairing
        event('click',x=110,y=y,down=True);time.sleep(.15);event('click',x=110,y=y,down=False)
        state=self.native_pairing_state()
        self.records.append(dict(op='teams-ui',pairing=pairing,events=events,native=state));self.save()
        assert state['host']['host_choice']==pairing,('Teams UI selection did not take',state)
        self.wait(lambda:all('teams rule received from instance 0: pairing '+str(pairing) in self.text(n) for n in NAMES[1:]),15)

    def native_pairing_state(self):
        # Read-only host-symbol probe. Validate every PID's executable before
        # opening it; never write or suspend the process. ASLR is resolved from
        # its module record and symbol RVAs from the exact owned executable.
        if not hasattr(self,'_pairing_rvas'):
            binary=(self.args.binary or Path(__file__).resolve().parent/'build/nds_runner.exe').resolve()
            assert binary.is_relative_to(Path(__file__).resolve().parent/'build')
            with binary.open('rb') as f:
                dos=f.read(64);f.seek(struct.unpack_from('<I',dos,60)[0]+24);optional=f.read(32)
            assert struct.unpack_from('<H',optional)[0]==0x20b
            imagebase=struct.unpack_from('<Q',optional,24)[0]
            symbols=subprocess.check_output(['C:/msys64/ucrt64/bin/nm.exe','-C',str(binary)],text=True)
            self._pairing_rvas={key:int(re.search(r'(?m)^([0-9a-fA-F]+) [bd] .*::'+symbol+r'$',symbols)[1],16)-imagebase
                for key,symbol in [('host_choice','g_four_pairing_host'),('received','g_teams_recv')]}
        class Module(ct.Structure):
            _fields_=[('size',wt.DWORD),('module_id',wt.DWORD),('pid',wt.DWORD),('global_usage',wt.DWORD),('process_usage',wt.DWORD),
                ('base',ct.c_void_p),('bytes',wt.DWORD),('handle',ct.c_void_p),('name',wt.WCHAR*256),('path',wt.WCHAR*260)]
        k=ct.WinDLL('kernel32',use_last_error=True)
        k.CreateToolhelp32Snapshot.argtypes=[wt.DWORD,wt.DWORD];k.CreateToolhelp32Snapshot.restype=wt.HANDLE
        k.Module32FirstW.argtypes=[wt.HANDLE,ct.POINTER(Module)];k.Module32FirstW.restype=wt.BOOL
        k.OpenProcess.argtypes=[wt.DWORD,wt.BOOL,wt.DWORD];k.OpenProcess.restype=wt.HANDLE
        k.ReadProcessMemory.argtypes=[wt.HANDLE,ct.c_void_p,ct.c_void_p,ct.c_size_t,ct.POINTER(ct.c_size_t)];k.ReadProcessMemory.restype=wt.BOOL
        k.CloseHandle.argtypes=[wt.HANDLE]
        result={}
        for name,p in zip(NAMES,self.procs):
            snapshot=k.CreateToolhelp32Snapshot(0x18,p.pid);m=Module();m.size=ct.sizeof(m)
            try:assert k.Module32FirstW(snapshot,ct.byref(m))
            finally:k.CloseHandle(snapshot)
            assert Path(m.path).resolve()==(self.rb/name/'LegoBattles.exe').resolve(),m.path
            handle=k.OpenProcess(0x1010,False,p.pid);assert handle
            try:
                row={}
                for key,rva in self._pairing_rvas.items():
                    value=ct.c_int();got=ct.c_size_t()
                    assert k.ReadProcessMemory(handle,m.base+rva,ct.byref(value),4,ct.byref(got)) and got.value==4
                    row[key]=value.value
                result[name]=row
            finally:k.CloseHandle(handle)
        return result

    def private_saves(self, tag):
        dest=self.out/('saves-'+tag);dest.mkdir(exist_ok=False)
        data={}
        for name in NAMES:
            p=self.rb/name/'saves/LEGO Battles.sav';shutil.copy2(p,dest/(name+'.sav'))
            data[name]=dict(bytes=p.stat().st_size,sha256=hashlib.sha256(p.read_bytes()).hexdigest())
        self.records.append(dict(op='save-backup',tag=tag,files=data));self.save()

    def lobby_setup(self,ds):
        self.ds=ds
        self.private_saves('before')
        self.observe('lobby-before',entities=False)

    def army_setup(self,ds):
        self.ds=ds
        if not self.args.factions:return
        ids=[int(x,0) for x in self.args.factions.split(',')]
        assert len(ids)==4 and len(set(ids))==4 and all(124<=x<=129 for x in ids)
        self.records.append(dict(op='native-seat-army-test-aid-armed',ids=ids,
                                 boundary='020F512C from 020F5394; before record+23 read at 020F5398'));self.save()
        self.observe('army-choice',entities=False)

    def snapshot(self,tag):
        if not self.args.slots:return super().snapshot(tag)
        rows={name:dict(store=self.status(d),pool=self.pool(d)) for name,d in zip(NAMES,self.ds)}
        for r in rows.values():
            s=r['store'];assert not s['failed']
            owned={v['sheet'] for v in s['sheets']}
            assert all(v['key']==0 for v in r['pool']['sheets'] if v['sheet'] in owned)
        (self.out/(tag+'-memory.json')).write_text(json.dumps(rows,indent=2),encoding='utf-8')
        return rows

    def teams(self,d):
        pool=u32(d,0x0215540C)
        if not 0x02000000<=pool<0x02400000:return []
        arr,n=u32(d,pool+8),u32(d,pool+12)
        if n>8:return []
        rows=[]
        for j in range(n):
            t=u32(d,arr+4*j);b=read(d,t,0xb0)
            def val(o):return int.from_bytes(b[o:o+4],'little')
            allies=read(d,val(0x50),val(0x54)) if val(0x54)<=16 else b''
            rows.append(dict(pointer=t,player=val(0x10),handle=b[0x14],colour=val(0x64),
                             result=val(0x9c),bricks=val(0x90),allies=list(allies),
                             factions=[u32(d,val(0x70)+4*k) for k in range(min(val(0x74),8))]))
        return rows

    def entities(self,d):
        pool=u32(d,0x02155028)
        if not 0x02000000<=pool<0x02400000:return []
        arr,n=u32(d,pool+8),u32(d,pool+12);assert n<4096
        rows=[]
        for i in range(n):
            e=u32(d,arr+4*i)
            if not 0x02000000<=e<0x02400000:continue
            b=read(d,e,0x234)
            def val(o):return int.from_bytes(b[o:o+4],'little')
            bp=val(0xe0);rec=u32(d,bp+4) if 0x02000000<=bp<0x02400000 else 0
            bid=int.from_bytes(read(d,rec+4,2),'little') if 0x02000000<=rec<0x02400000 else None
            rows.append(dict(slot=i,pointer=e,vt=val(0),handle=(i<<8)|b[0xdd],owner=b[0xe4],bp=bid,
                x=val(0xec),y=val(0xf0),tile=[b[0x128],b[0x129]],hp=int.from_bytes(b[0x1a0:0x1a2],'little'),
                active=b[0x227],current=val(0xf4),pending=val(0xf8)))
        return rows

    def fog(self,d):
        holder=u32(d,0x021569E4)
        if not 0x02000000<=holder<0x02400000:return None
        result={}
        for name,off in [('explored',0x10),('visible',0x14)]:
            desc=u32(d,holder+off)
            if not 0x02000000<=desc<0x02400000:continue
            b=read(d,desc,0x18)
            stride=int.from_bytes(b[4:8],'little');w=int.from_bytes(b[8:12],'little');h=int.from_bytes(b[12:16],'little')
            if not(0<w<=256 and 0<h<=256 and stride==(w+7)//8):continue
            rowtab=int.from_bytes(b[0x14:0x18],'little')
            data=b''.join(read(d,u32(d,rowtab+4*y),stride) for y in range(h))
            result[name]=dict(width=w,height=h,set_bits=sum(x.bit_count() for x in data),sha256=hashlib.sha256(data).hexdigest(),bits=data.hex())
        return result

    def observe(self,tag,entities=True):
        rows={}
        for name,d in zip(NAMES,self.ds):
            stats=read(d,0x02156D44,0x24)
            mission_bit_count=u32(d,0x02154E1C)
            saved=(self.rb/name/'saves/LEGO Battles.sav').read_bytes()
            def bits(start,n):
                value=0
                for k in range(start,start+n):value=(value<<1)|((saved[k//8]>>(7-k%8))&1)
                return value
            # SaveGame writes 220 profile/custom-army bits, N mission bits,
            # padded to a whole byte; then A8340's 32-bit field and twelve
            # 16-bit fields before +20. These are separate container streams.
            bitpos=0x1f*8+((220+mission_bit_count+7)//8)*8+224
            file_counters=[bits(bitpos,16),bits(bitpos+16,16)] if bitpos+32<=len(saved)*8 else None
            sim=u32(d,0x021553D8)
            rows[name]=dict(wins=int.from_bytes(stats[0x20:0x22],'little'),
                wins_3plus=int.from_bytes(stats[0x22:0x24],'little'),
                mission_bit_count=mission_bit_count,file_online_counters=file_counters,file_counter_bit=bitpos,
                tick=u32(d,sim+0x8b4) if 0x02000000<=sim<0x02400000 else None,
                lobby=read(d,0x023F9520,4*0x2c).hex(),teams=self.teams(d),
                ranks=[read(d,0x0215720C+0xa4*p,1)[0] for p in range(4)],
                result_header=read(d,0x021571E4,0x20).hex(),win_flags=read(d,0x02157494,6).hex(),
                texture=self.status(d),frontend=d.req(dict(cmd='frontend_stats')))
            if self.args.study=='field':rows[name]['fog']=self.fog(d)
            rules=u32(d,0x02150A70)
            if 0x02000000<=rules<0x02400000:rows[name]['rule_flags']=read(d,rules,0x21).hex()
            if entities:rows[name]['entities']=self.entities(d)
        (self.out/(tag+'-observation.json')).write_text(json.dumps(rows,indent=2),encoding='utf-8')
        self.records.append(dict(op='observe',tag=tag));self.save()
        print('Observed',tag,[(n,r['wins'],r['wins_3plus'],r['tick']) for n,r in rows.items()],flush=True)
        return rows

    def action(self,a):
        op=a['op'];tag=a.get('tag',op)
        if op=='actions':
            for sub in a['actions']:
                if not self.action(sub):return False
        elif op=='native-pairing':
            state=self.native_pairing_state();self.records.append(dict(op=op,native=state));print(state,flush=True)
        elif op=='observe':self.observe(tag,a.get('entities',True))
        elif op=='save-backup':self.private_saves(tag)
        elif op=='perf-begin':self.driver['perf_begin'](self.ds)
        elif op=='perf-end':self.driver['perf_end'](self.ds)
        elif op=='drive':
            assert a['copy'] in NAMES
            self.driver['drive'](a['copy'],a['lines'])
        elif op=='rpc':
            assert a['copy'] in NAMES
            assert a['request']['cmd'] in ('frontend_input','frontend_input_stats','watch','watch_range','watch_clear','texture_store')
            reply=self.ds[NAMES.index(a['copy'])].req(a['request'])
            (self.out/(tag+'-rpc.json')).write_text(json.dumps(reply,indent=2),encoding='utf-8')
        elif op=='teams-ui':self.switch_pairing(a['pairing'])
        elif op=='wait-tick':
            target=a['tick'];d=self.ds[0]
            self.wait(lambda:u32(d,u32(d,0x021553D8)+0x8b4)>=target,a.get('timeout',180))
        elif op=='score':
            # A score factory can run under the connection-ended dialog.
            # A second Ok is harmless on the score's blank centre and avoids
            # treating an allocated score object as a visibly reached screen.
            super().action(a)
            for d in self.ds:d.tap(128,172)
            time.sleep(3);self.capture(tag+'-confirmed')
        elif op=='end':
            self.ends+=1
            self.wait(lambda:all(self.text(n).count('2v2 match over: winners mask ')>=self.ends for n in NAMES),a.get('timeout',90))
            masks=[int(re.findall(r'2v2 match over: winners mask ([0-9A-F]+)',self.text(n))[-1],16) for n in NAMES]
            expected=a.get('mask',5 if self.args.study=='save' and self.ends==2 else 3)
            self.records.append(dict(op='winner-masks',tag=tag,masks=masks));self.save()
            assert masks==[expected]*4,(expected,masks)
            time.sleep(3);self.capture(tag)
        else:return super().action(a)
        self.records.append(dict(action=a,at=time.time()));self.save();print('Completed',a,flush=True)
        return True

    def run(self,ds,procs):
        self.ds,self.procs=ds,procs
        if self.args.follow_heroes:
            for owner,name in enumerate(NAMES):self.driver['drive'](name,[f'owner {owner}','camhold hero'])
            self.records.append(dict(op='camera-aid',kind='existing owner/camhold hero'));self.save()
        time.sleep(3)
        initial=self.snapshot('initial');self.capture('initial');observed=self.observe('initial')
        if self.args.factions:
            docs=Path(__file__).resolve().parents[2]/'docs/data'
            units={r['name']:int(r['index']) for r in csv.DictReader((docs/'entities.tsv').open(encoding='utf-8'),delimiter='\t')}
            armies={int(r['index']):r for r in csv.DictReader((docs/'factions.tsv').open(encoding='utf-8'),delimiter='\t')}
            for r in observed.values():
                for owner,faction in enumerate(map(int,self.args.factions.split(','))):
                    bps={e['bp'] for e in r['entities'] if e['owner']==owner}
                    assert units[armies[faction]['Hero']] in bps and units[armies[faction]['Builder']] in bps,(owner,faction,bps)
        self.expected=[(initial[n]['store']['owners'],initial[n]['store']['current_bytes']) for n in NAMES]
        if self.args.study in ('mixed','sdk'):
            # Ordinary serialized creations, not direct entity writes. Nearby
            # opposing ranged units exercise native projectile/effect drawing.
            other=units[armies[int(self.args.factions.split(',')[1])]['Ranged']] if self.args.factions else 4
            for name,line in [('host','spawn 4 0 16 13'),('guest',f'spawn {other} 1 20 13'),('host','spawn 6 0 16 15')]:
                self.driver['drive'](name,[line]);time.sleep(2)
            self.capture('native-effects')
        if self.args.study in ('mixed','performance','sdk'):
            self.driver['perf_begin'](ds)
            end=time.monotonic()+self.args.minutes*60;n=0
            while time.monotonic()<end:
                self.move(n);n+=1;time.sleep(12)
            self.driver['perf_end'](ds)
            self.snapshot('final');self.observe('final');self.capture('final');return
        # Reuse the same control-file protocol as step 4. Plans may record
        # snapshots/counters between normal input, eliminations and score UI.
        control=self.out/'control.json';reply=self.out/'control-reply.json'
        plan=json.loads(Path(self.args.plan).read_text(encoding='utf-8')) if self.args.plan else None
        print('Overnight controller ready:',control,flush=True)
        deadline=time.monotonic()+7200
        while time.monotonic()<deadline:
            if plan is not None:
                if not plan:break
                a=plan.pop(0)
            elif control.exists():a=json.loads(control.read_text(encoding='utf-8'));control.unlink()
            else:time.sleep(.1);continue
            try:
                more=self.action(a);reply.write_text(json.dumps(dict(ok=True,action=a)),encoding='utf-8')
            except Exception as error:
                reply.write_text(json.dumps(dict(ok=False,action=a,error=str(error))),encoding='utf-8');raise
            if not more:break
        else:raise TimeoutError('Overnight controller deadline')
