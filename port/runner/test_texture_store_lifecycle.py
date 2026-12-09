"""Lifecycle operations on the four held rb-sol debug connections only."""
import json
import re
import time
from pathlib import Path

NAMES=('host','guest','third','fourth')

class Lifecycle:
    def __init__(self, project, out, rb, args, driver):
        self.project,self.out,self.rb,self.args,self.driver=project,out,rb,args,driver
        self.records=[]
        self.expected=None
        self.ends=0
        self.scores=0

    def text(self,name):
        return (self.out/(name+'.log')).read_text(encoding='utf-8',errors='replace')

    def save(self):
        (self.out/'lifecycle.json').write_text(json.dumps(self.records,indent=2),encoding='utf-8')

    def validate(self):
        actions=[r['action']['op'] for r in self.records if 'action' in r]
        if self.args.lifecycle=='pause':
            assert actions.count('pause')==actions.count('resume')==2,'Two complete pause cycles required'
        elif self.args.lifecycle=='end':
            expected=1 if self.args.legacy_runner else 2
            assert actions.count('end')==actions.count('score')==expected,'Incomplete match/score lifecycle'
            if expected==2:assert actions.count('lobby')==1,'Second match must use the same processes'
        if not self.args.legacy_runner and self.args.lifecycle!='pool':
            assert actions.count('backend')==1,'Backend refusal must be exercised'

    def statuses(self):
        return [self.status(d) for d in self.ds]

    def status(self,d):
        if self.args.legacy_runner:
            return dict(enabled=False,owners=0,raw=0,current_bytes=0,live=0,versions=0,leases=0)
        return d.req({'cmd':'texture_store'})

    def wait(self, predicate, seconds=45):
        end=time.monotonic()+seconds
        while time.monotonic()<end:
            if not all(p.poll() is None for p in self.procs):raise RuntimeError('An owned game exited')
            result=predicate()
            if result:return result
            time.sleep(.25)
        raise TimeoutError('Lifecycle condition did not become true')

    def capture(self, tag):
        for name,d in zip(NAMES,self.ds):
            for engine in ('A','B'):d.shot(self.out/(tag+'-'+name+'-'+engine+'.png'),engine)

    def pool(self,d):
        def rd(a,n=4):return bytes.fromhex(d.req({'cmd':'read_mem','addr':a,'len':n})['hex'])
        def u(a):return int.from_bytes(rd(a),'little')
        capacity,compressed=u(0x0215CFE8),u(0x0215CFEC)
        assert capacity==0x80000 and compressed==0,(capacity,compressed)
        node=u(0x0215CFDC);seen=set();blocks=[]
        while node:
            assert 0x02000000<=node<0x02400000 and node not in seen and len(seen)<4096
            seen.add(node);b=rd(node,16)
            blocks.append(dict(address=int.from_bytes(b[:4],'little'),size=int.from_bytes(b[4:8],'little')))
            node=int.from_bytes(b[12:16],'little')
        assert not u(0x0215CFE0),'Unexpected compressed free list'
        mgr=u(0x02151DD8)
        ptrs=rd(mgr+4,51*4)+rd(0x023FB000+51*4,(250-51)*4)
        sheets=[];by_ptr={}
        for slot in range(250):
            sh=int.from_bytes(ptrs[slot*4:slot*4+4],'little')
            if not 0x02000000<=sh<0x02400000:continue
            if sh in by_ptr:by_ptr[sh]['aliases'].append(slot);continue
            b=rd(sh,0x90)
            row=dict(sheet=sh,slot=slot,aliases=[slot],kind=int.from_bytes(b[12:16],'little'),
                     loaded=b[8],key=int.from_bytes(b[0x58:0x5c],'little'),
                     size=int.from_bytes(b[0x60:0x64],'little'),busy=list(b[0x89:0x8c]),
                     job=int.from_bytes(b[0x8c:0x90],'little'))
            sheets.append(row);by_ptr[sh]=row
        free=sum(b['size'] for b in blocks)
        ordered=sorted(blocks,key=lambda b:b['address'])
        assert free<=capacity and all(b['size']>0 and b['address']+b['size']<=capacity for b in ordered)
        assert all(a['address']+a['size']<=b['address'] for a,b in zip(ordered,ordered[1:])),'Overlapping free blocks'
        return dict(capacity=capacity,free=free,used=capacity-free,free_blocks=blocks,sheets=sheets)

    def snapshot(self,tag):
        rows={name:dict(store=self.status(d),pool=self.pool(d)) for name,d in zip(NAMES,self.ds)}
        for name,row in rows.items():
            s=row['store'];p=row['pool']
            army=[r for r in p['sheets'] if r['kind']==2 and (r['slot']<33 or r['slot']>=51)]
            if s['enabled']:
                assert s['failed']==0,(name,s)
                assert len(army)==s['owners'],(name,len(army),s['owners'])
                assert all(r['key']==0 for r in army),(name,'army still allocated natively')
                assert {r['sheet'] for r in army}=={r['sheet'] for r in s['sheets']}
                assert s['current_bytes']==sum(r['size'] for r in army)
                assert any(51 in r['aliases'] for r in army),'Shared extension building atlas missing'
        (self.out/(tag+'-memory.json')).write_text(json.dumps(rows,indent=2),encoding='utf-8')
        self.records.append(dict(op='snapshot',tag=tag,summary={n:dict(native_used=r['pool']['used'],
                            owners=r['store']['owners'],current_bytes=r['store']['current_bytes'],raw=r['store']['raw']) for n,r in rows.items()}));self.save()
        print(tag,self.records[-1]['summary'],flush=True)
        return rows

    def empty(self):
        def ready():
            a=self.statuses()
            return a if all(all(s[k]==0 for k in ('owners','raw','live','versions','leases')) for s in a) else False
        return self.wait(ready)

    def loaded(self):
        def ready():
            a=self.statuses()
            return a if all(s['owners']==e[0] and s['current_bytes']==e[1] and not s['failed'] for s,e in zip(a,self.expected)) else False
        return self.wait(ready,60)

    def move(self,n=0):
        ns=self.driver
        for k,name in enumerate(NAMES):
            units=ns['ents']('host',k,str(self.out/'host.log'))
            if not units:continue
            e=int(units[0][0],16);x=(ns['u32'](self.ds[0],e+0xec)>>12)//24;y=(ns['u32'](self.ds[0],e+0xf0)>>12)//16
            slots=' '.join(str(int(h,16)>>8) for _,h,_,_ in units)
            ns['drive'](name,['move %d %d %s'%(x+(3 if n%2==0 else -3),y+(3 if n%2==0 else -3),slots)])

    def lobby(self):
        import coop_sweep as cs
        cs.taps(self.ds[0],cs.HOST)
        for i in range(1,4):
            before=self.text(NAMES[i]).count('client: AID')
            cs.taps(self.ds[i],cs.JOIN)
            for _ in range(6):
                self.ds[i].tap(80,47);time.sleep(8)
                if self.text(NAMES[i]).count('client: AID')>before:break
            else:raise RuntimeError('Second lobby did not join: '+NAMES[i])
        self.capture('second-lobby')
        for d in self.ds[1:]:d.tap(196,175);time.sleep(2)
        self.ds[0].tap(212,175);time.sleep(8)
        for d in self.ds[1:]:d.tap(212,175);time.sleep(2)
        self.ds[0].tap(212,175)
        self.loaded();time.sleep(3)
        self.capture('second-start');self.snapshot('second-start')

    def action(self,a):
        op=a['op'];tag=a.get('tag',op)
        which=range(4) if a.get('copy','all')=='all' else [NAMES.index(a['copy'])]
        if op=='wait':time.sleep(a.get('seconds',3))
        elif op=='tap':
            for i in which:self.ds[i].tap(a['x'],a['y'])
        elif op=='key':
            for i in which:self.ds[i].press(a['bit'])
        elif op=='capture':self.capture(tag)
        elif op=='snapshot':self.snapshot(tag)
        elif op=='read':
            assert all(r['cmd'] in ('read_mem','gx_state','gx_polygon','gx_polygons','texture_store') for r in a['requests'])
            replies={NAMES[i]:[self.ds[i].req(r) for r in a['requests']] for i in which}
            (self.out/(tag+'-rpc.json')).write_text(json.dumps(replies,indent=2),encoding='utf-8')
        elif op=='move':self.move(a.get('n',0))
        elif op=='pause':
            for d in self.ds:d.press(3)
            self.records.append(dict(op='empty',tag=tag,states=self.empty()));time.sleep(3);self.capture(tag)
        elif op=='resume':
            for d in self.ds:d.tap(a['x'],a['y'])
            self.loaded();time.sleep(3);self.capture(tag);self.snapshot(tag)
        elif op=='backend':
            target='compute' if self.args.renderer=='soft' else 'soft'
            r=[d.req({'cmd':'texture_backend','renderer':target}) for d in self.ds]
            assert all(x.get('refused') and 'restart' in x.get('reason','') for x in r),r
            self.records.append(dict(op=op,tag=tag,replies=r))
        elif op=='end':
            self.ends+=1
            self.wait(lambda:all(self.text(n).count('2v2 match over: winners mask 3')>=self.ends for n in NAMES),90)
            time.sleep(3);self.capture(tag)
        elif op=='score':
            self.scores+=1
            for d in self.ds:d.tap(128,172)
            time.sleep(8);self.capture(tag)
            self.records.append(dict(op='empty',tag=tag,states=self.empty()))
            assert all(self.text(n).count('2v2 final ranks')>=self.scores for n in NAMES),'Score factory not observed'
        elif op=='lobby':self.lobby()
        elif op=='finish':return False
        else:raise ValueError(op)
        self.records.append(dict(action=a,at=time.time()));self.save()
        print('Completed',a,flush=True)
        return True

    def run(self,ds,procs):
        self.ds,self.procs=ds,procs
        time.sleep(3)
        first=self.snapshot('initial');self.capture('initial')
        self.expected=[(first[n]['store']['owners'],first[n]['store']['current_bytes']) for n in NAMES]
        if self.args.lifecycle=='pool':
            self.move();time.sleep(20);self.move(1);time.sleep(20);self.snapshot('pool-final');self.capture('pool-final');return
        control=self.out/'control.json';reply=self.out/'control-reply.json'
        print('Lifecycle controller ready:',control,flush=True)
        plan=json.loads(Path(self.args.plan).read_text(encoding='utf-8')) if self.args.plan else None
        deadline=time.monotonic()+1200
        while time.monotonic()<deadline:
            if plan is not None:
                if not plan:break
                a=plan.pop(0)
            elif control.exists():
                a=json.loads(control.read_text(encoding='utf-8'));control.unlink()
            else:time.sleep(.1);continue
            try:
                more=self.action(a);reply.write_text(json.dumps(dict(ok=True,action=a)),encoding='utf-8')
            except Exception as error:
                reply.write_text(json.dumps(dict(ok=False,action=a,error=str(error))),encoding='utf-8');raise
            if not more:break
        else:raise TimeoutError('Lifecycle control deadline')
        self.save()
        self.validate()
