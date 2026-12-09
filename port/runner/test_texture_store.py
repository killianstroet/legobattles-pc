"""Run the existing four-copy versus harness only in sweep/rb-sol.

Example (from this worktree):
  python port/runner/test_texture_store.py --case one --renderer soft
  python port/runner/test_texture_store.py --case pair --renderer compute
Copies/deploys only rb-sol; root vs3.py and owner processes remain untouched.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--case', choices=('off','one','pair','hero','partial','hostfull','nativefail','all','all-off'), required=True)
    ap.add_argument('--renderer', choices=('soft','compute'), required=True)
    ap.add_argument('--minutes', type=float, default=1)
    ap.add_argument('--slots', help='explicit native army sheet slots for this proof')
    ap.add_argument('--binary', type=Path, help='owned build executable for a controlled baseline')
    ap.add_argument('--tag', help='evidence subdirectory name')
    ap.add_argument('--teardown', action='store_true', help='after sampling, open the local pause UI and require host images to retire')
    ap.add_argument('--lifecycle',choices=('pool','pause','end'),help='step-4 scenario, with case all or all-off')
    ap.add_argument('--plan',type=Path,help='JSON lifecycle actions; otherwise use the owned control.json file')
    ap.add_argument('--legacy-runner',action='store_true',help='baseline executable predating texture-store debug probes')
    ap.add_argument('--study',choices=('mixed','performance','sdk','save','field','gold'),help='owned overnight validation scenario')
    ap.add_argument('--factions',help='four stock army ids, e.g. 124,125,126,128; lobby-only test aid')
    ap.add_argument('--teams',type=int,choices=range(4),default=1)
    ap.add_argument('--gold-target',type=int,help='existing LB_GOLD_TARGET host rule test aid')
    ap.add_argument('--eliminate',help='existing LB_TEST_ELIM aid, e.g. 2@600,3@700,4@800')
    ap.add_argument('--active-hash-only',action='store_true',help='report strict hashes only before native match-over; preserve full verdicts separately')
    ap.add_argument('--follow-heroes',action='store_true',help='existing presentation camera aid, for stock choices made after the army menu')
    args = ap.parse_args()
    if args.active_hash_only:assert args.study in ('save','gold')
    stage3=args.case in ('hero','partial','hostfull','nativefail')
    stage4=args.lifecycle is not None
    assert stage4==(args.case in ('all','all-off'))
    store_off=args.case in ('off','all-off')
    wt = Path(__file__).resolve().parents[2]
    project = wt.parent.parent
    rb = (project / 'sweep/rb-sol').resolve()
    assert wt.name == 'sol-texstore' and rb.parent == project / 'sweep'
    binary = (args.binary or wt / 'port/runner/build/nds_runner.exe').resolve()
    assert binary.is_relative_to(wt / 'port/runner/build')
    tag = args.tag or args.case + '-' + args.renderer
    assert re.fullmatch(r'[a-z0-9-]+',tag)
    print('Deploying own runner SHA256', hashlib.sha256(binary.read_bytes()).hexdigest(), flush=True)
    for name in ('host','guest','third','fourth'):
        dest = rb / name
        if not dest.exists():
            shutil.copytree(project / 'sweep/rb' / name, dest,
                            ignore=shutil.ignore_patterns('logs','*.log','drive.txt','screenshots'))
        shutil.copy2(binary, dest / 'LegoBattles.exe')
        # The existing compute bridge accepts 256..448, in multiples of 64;
        # the copied software-test config starts at 512 and exits at startup.
        cfg = dest / 'game.toml'
        config = cfg.read_text(encoding='utf-8')
        width = 448 if args.renderer == 'compute' else 512
        config, count = re.subn(r'(?m)^adaptive_width\s*=\s*\d+',
                                'adaptive_width      = '+str(width),config)
        assert count == 1
        cfg.write_text(config,encoding='utf-8')
    sys.path.insert(0, str(project / 'scripts'))
    import coop_sweep as cs
    from lbdbg import Dbg
    from PIL import Image
    native_shot = Dbg.shot
    def proof_shot(d, path, engine='A'):
        # The compute frontend may retain a CPU readback from an older screen.
        # Force two CPU frames before inspecting UI, then read the fresh image.
        d.req({'cmd':'framebuffer_sync'}); time.sleep(.10)
        img = native_shot(d, path, engine)
        if engine == 'B':
            fb = d.req({'cmd':'framebuffer','engine':engine,'adaptive':True})
            Image.frombytes('RGB',(fb['w'],fb['h']),bytes.fromhex(fb['rgb'])).save(
                Path(path).with_name(Path(path).stem+'-wide.png'))
        return img
    Dbg.shot = proof_shot
    stop = cs.stop
    def own_stop(p):
        if p is not None:
            assert Path(p.args[0]).resolve().is_relative_to(rb)
        stop(p)
    cs.stop = own_stop
    os.environ.update(LB_FOUR='1', VS_N='4', VS_CLEAN='1', LB_HARNESS_OFFSET='1',
                      NDS_3D_RENDERER=args.renderer, LB_TEXSTORE='0' if store_off else '1',
                      LB_TEXSTORE_SLOTS=args.slots or ('0,11,22,52,53' if stage3 else '53' if args.case=='one' else '53,56'),
                      LB_RES3D='2' if stage3 and args.renderer=='soft' else '1',LB_3DBANDS='4')
    os.environ.pop('LB_TEST_ELIM', None)
    os.environ.pop('LB_TEAMS', None)
    os.environ.pop('LB_TEST_ARMIES',None)
    os.environ.pop('LB_GOLD_TARGET',None)
    if args.gold_target:os.environ['LB_GOLD_TARGET']=str(args.gold_target)
    if args.study and args.factions:os.environ['LB_TEST_ARMIES']=args.factions
    if stage4:
        os.environ['LB_TEAMS']=str(args.teams)
        if args.lifecycle=='end':os.environ['LB_TEST_ELIM']='2@600,3@700,4@800'
        if not args.slots:os.environ.pop('LB_TEXSTORE_SLOTS',None) # test enabled default: armies
    if args.eliminate:os.environ['LB_TEST_ELIM']=args.eliminate
    os.environ.pop('VS_HOLD', None)
    os.environ.pop('VS3_DUMP', None)
    os.environ.pop('LB_TEXSTORE_PROBE', None)
    for key in ('LB_TEXSTORE_LIMIT_BYTES','LB_TEXSTORE_TEST_SPLIT','LB_TEXSTORE_TEST_NATIVE_FAIL_SLOT'):
        os.environ.pop(key,None)
    if args.case=='partial':os.environ['LB_TEXSTORE_TEST_SPLIT']='1'
    # Four 4 KiB hero pages plus the 2 KiB builder fit; the next immutable
    # hero version must fail while the old frame still owns its pixels.
    # Fault only the host: the other PCs keep drawing normally, so a passing
    # world hash also checks that local picture failures do not affect play.
    launch=cs.launch
    def fault_launch(folder,port,log,extra):
        assert Path(folder).resolve().is_relative_to(rb)
        extra=dict(extra)
        if stage4 and Path(folder).name!='host':
            extra['LB_TEAMS']='0' # joins must receive the host's T page
            if args.gold_target:extra['LB_GOLD_TARGET']='0'
        if args.study in ('save','field','gold'):extra['LB_WINDOW']='896x384'
        if Path(folder).name=='host':
            if args.case=='hostfull':extra['LB_TEXSTORE_LIMIT_BYTES']='18432'
            if args.case=='nativefail':extra['LB_TEXSTORE_TEST_NATIVE_FAIL_SLOT']='56'
        return launch(folder,port,log,extra)
    cs.launch=fault_launch
    if store_off:
        os.environ.pop('LB_TEXSTORE',None)
        os.environ.pop('LB_TEXSTORE_SLOTS',None)
        print('LB_TEXSTORE is absent',flush=True)
    if args.case=='pair':os.environ['LB_TEXSTORE_PROBE']='1'
    out = rb / tag
    perf_start = None
    def perf_begin(ds):
        nonlocal perf_start
        perf_start=(time.perf_counter(),[d.req({'cmd':'frontend_stats'}) for d in ds])
    def perf_end(ds):
        elapsed=time.perf_counter()-perf_start[0]
        rows=[]
        for name,d,start in zip(('host','guest','third','fourth'),ds,perf_start[1]):
            end=d.req({'cmd':'frontend_stats'})
            frames=end['frames']-start['frames']
            freq=end['freq']
            row=dict(copy=name,seconds=elapsed,frames=frames,fps=frames/elapsed)
            for key in ('emu_ticks','draw_ticks','swap_ticks','work_over_16ms'):
                value=end[key]-start[key]
                row[key]=value
                if key.endswith('_ticks'):row[key+'_ms_per_frame']=1000*value/freq/max(frames,1)
            rows.append(row)
        (out/'performance.json').write_text(json.dumps(rows,indent=2),encoding='utf-8')
    def proof_snapshot(ds):
        rows = []
        for name, d in zip(('host','guest','third','fourth'), ds):
            text = (out/(name+'.log')).read_text(encoding='utf-8',errors='replace')
            sheets=set(re.findall(r'\[lb_texstore\] allocate slot=\d+ sheet=([0-9A-F]+)',text))
            sheets.update(re.findall(r'\[lb_texstore\] failed sheet=([0-9A-F]+)',text))
            for sh in sorted(sheets):
                for _ in range(40):
                    data = bytes.fromhex(d.req({'cmd':'read_mem','addr':int(sh,16),'len':0x90})['hex'])
                    if data[8]==1 and not any(data[0x89:0x90]):break
                    time.sleep(0.05)
                rows.append(dict(copy=name,sheet=sh,loaded=data[8],busy=list(data[0x89:0x8C]),
                                 job=int.from_bytes(data[0x8C:0x90],'little')))
        (out/'completion.json').write_text(json.dumps(rows,indent=2),encoding='utf-8')
        if args.teardown:
            assert stage3
            ds[0].press(3)
            for _ in range(60):
                time.sleep(0.25)
                text=(out/'host.log').read_text(encoding='utf-8',errors='replace')
                tail=text[text.rfind('[lb_texstore] detach'):]
                if re.search(r'lifetime owners=0 queued=0 versions=0 live=0 raw=0',tail):break
            else:raise RuntimeError('Local teardown did not retire all host image references')
            ds[0].shot(out/'retired-host-B.png','B')
            (out/'teardown.json').write_text(json.dumps(dict(
                detached=len(re.findall(r'\[lb_texstore\] detach',text)),
                lifetime=re.findall(r'\[lb_texstore\] lifetime .*',tail)[-1]),indent=2),encoding='utf-8')
    def hero_controls(n,ds):
        if not stage3 or args.case=='hostfull':return
        if n in (0,3):
            # Existing serialized command; an enemy near the host prompts
            # normal attack/action changes without a simulation-code patch.
            with (rb/'guest/drive.txt').open('a') as f:f.write('spawn 3 1 17 13\n')
        elif n==1:
            with (rb/'host/drive.txt').open('a') as f:f.write('owner 0\ntapent hero\n')
        elif n==2:ds[0].press(1) # normal B/cancel input
    src = (project / 'scripts/vs3.py').read_text(encoding='utf-8')
    replacements = {
        'RB = os.path.join(cs.SWEEP, "rb")':'RB = os.path.join(cs.SWEEP, "rb-sol")',
        'OUT = os.path.join(RB, "run3")':f'OUT = os.path.join(RB, "{tag}")',
        '"26800"':'"26840"', '19860 + i':'19920 + i',
        'r"(?i)joined|connected|lobby member|station"':'r"(?i)joined|connected|lobby member|station|client: AID"',
        '        d.shot(os.path.join(OUT, "%s-%s-B.png" % (tag, name)), "B")':
            '        d.shot(os.path.join(OUT, "%s-%s-B.png" % (tag, name)), "B")\n'
            '        d.shot(os.path.join(OUT, "%s-%s-A.png" % (tag, name)), "A")',
        '    for d in ds:\n        cs.taps(d, cs.TO_MENU)':
            '    for name, d in zip(NAMES, ds):\n'
            '        print("opening menu:", name, flush=True)\n'
            '        cs.taps(d, cs.TO_MENU)',
        # The standard driver keeps x fixed: the initial builder is outside
        # the central DS crop. Normal lockstep move orders bring it on screen.
        '"move %d %d %s" % (x, y + dy, slots)':
            '"move %d %d %s" % (x + (6 if k in (0, 3) else -6), y + dy, slots)',
        '    shots("end", ds)': '    perf_end(ds)\n    shots("end", ds)\n    proof_snapshot(ds)',
        '    end, n = time.time() + MINUTES * 60, 0':
            '    perf_begin(ds)\n    end, n = time.time() + MINUTES * 60, 0',
    }
    if args.case == 'pair' or stage3:
        # Exercise an actual native NSBMD after the host sprites. The existing
        # aid submits CreateUnitFactionCommand through normal lockstep (the
        # harness never writes an entity or Team). BP 6 is King's Ballista.
        replacements["    # Each copy is offered every player's units; the aid moves only its own."] = (
            '    drive("host", ["spawn 6 0 16 13"])\n'
            '    time.sleep(3)\n'
            '    shots("native-model", ds)\n'
            "    # Each copy is offered every player's units; the aid moves only its own.")
    if stage3:
        replacements['    shots("lobby", ds)']=(
            '    ds[0].tap(152,136)\n    time.sleep(2)\n    shots("lobby", ds)')
        replacements['    while time.time() < end and all(p.poll() is None for p in procs):']=(
            '    while time.time() < end and all(p.poll() is None for p in procs):\n'
            '        hero_controls(n,ds)')
    for old,new in replacements.items():
        assert src.count(old)==1, old
        src=src.replace(old,new)
    if stage4:
        start=src.index('    time.sleep(10)\n',src.index('    print("all %d in the match"'))
        end=src.index('    for name, lg in zip(NAMES, logs):',start)
        src=src[:start]+'    step4_run(ds,procs)\n'+src[end:]
    if args.study:
        assert stage4
        src=src.replace('    shots("lobby", ds)','    study_lobby(ds)\n    shots("lobby", ds)')
        src=src.replace('        shots("armyready", ds)','        study_armies(ds)\n        shots("armyready", ds)')
        if args.study=='gold':src=src.replace('    cs.taps(ds[0], cs.HOST)','    study_host(ds)')
    sys.argv=[str(project/'scripts/vs3.py'),str(args.minutes)]
    run_error=None
    driver={'__name__':'__main__','__file__':str(project/'scripts/vs3.py'),'proof_snapshot':proof_snapshot,'perf_begin':perf_begin,'perf_end':perf_end,'hero_controls':hero_controls}
    if stage4:
        if args.study:
            from test_texture_store_overnight import Overnight as Lifecycle
        else:
            from test_texture_store_lifecycle import Lifecycle
        lifecycle=Lifecycle(project,out,rb,args,driver)
        driver['step4_run']=lifecycle.run
        if args.study:driver.update(study_lobby=lifecycle.lobby_setup,study_armies=lifecycle.army_setup,study_host=lifecycle.host_setup)
    try:
        exec(compile(src,str(project/'scripts/vs3.py'),'exec'),driver)
    except BaseException as error:
        run_error=error
    logs = [out / (n + '.log') for n in ('host','guest','third','fourth')]
    check = subprocess.run([sys.executable,str(project/'scripts/hashcmp.py'),*map(str,logs)],capture_output=True,text=True)
    (out/'hashcmp.txt').write_text(check.stdout+check.stderr,encoding='utf-8')
    print(check.stdout,flush=True)
    if stage4 and (args.lifecycle=='end' or args.active_hash_only):
        from test_texture_store_hashes import analyze
        matches=analyze(project,out)
        print('Per-match strict verdicts:',[(m['match'],m['active']['exit'],m['full']['exit']) for m in matches],flush=True)
        # Keep failures visible. Active-match reports explain scope; they do
        # not replace the full-session or per-match strict checksum gate.
        if args.active_hash_only:
            # Explicit owner-authorized post-match fireworks exclusion. Raw
            # full reports retain their failures; this is not ignore-ai.
            check.returncode=max(m['active']['exit'] for m in matches)
            print('Active-match-only verdict; native match-over and later samples excluded',flush=True)
        elif any(m[mode]['exit'] for m in matches for mode in ('active','full')):
            check.returncode=max(check.returncode,1)
    if check.returncode:raise SystemExit(check.returncode)
    if run_error is not None:raise run_error
    if stage4:
        for log in logs:
            text=log.read_text(encoding='utf-8',errors='replace')
            if '[lb_texstore] ERROR' in text or '[lb_texstore] failed' in text:raise RuntimeError('Texture error: '+str(log))
        return
    if stage3:
        # FNV-1a of the European ROM's complete King hero NCBR pixel blocks.
        # The native request name is reused during reloads; upload pixels,
        # rather than that stale string, establish direction/action coverage.
        hero_hashes=dict(zip(('64F180A2','7EB6046E','A067D171','3A589479','6715040D',
                              '1BA11B3E','C0CB7A5D','BD83B631','A0C279B5','73ADE395'),
                             ('a0','a1','a2','a3','a4','w0','w1','w2','w3','w4')))
        evidence={}
        for name,log,slot in zip(('host','guest','third','fourth'),logs,(0,11,22,52)):
            text=log.read_text(encoding='utf-8',errors='replace')
            if '[lb_texstore] ERROR' in text:raise SystemExit('Texture error: '+str(log))
            allocation=re.search(r'allocate slot='+str(slot)+r' .*?id=(\d+)',text)
            if not allocation:raise SystemExit('Hero not registered: '+name)
            hero=allocation.group(1)
            assets=set(re.findall(r'enqueue slot='+str(slot)+r'.*?asset=([^\r\n]+)',text))
            versions=set(re.findall(r'upload .*?id='+hero+r' version=(\d+)',text))
            palettes=set(re.findall(r'palette id='+hero+r'.*?base=([0-9A-F]+)',text))
            hashes=set(re.findall(r'upload .*?id='+hero+r' version=.*?hash=([0-9A-F]+)',text))
            poses=sorted({hero_hashes[h] for h in hashes if h in hero_hashes})
            lifetime=re.findall(r'lifetime .*?raw=(\d+) peak=(\d+) retired=(\d+).*?partial=(\d+).*?failed=(\d+) skipped=(\d+)',text)
            if not lifetime:raise SystemExit('No lifetime evidence: '+name)
            if not (args.case=='hostfull' and name=='host') and ('sample '+args.renderer+' id='+hero not in text or len(versions)<2):
                raise SystemExit('Hero not reloaded and sampled: '+name)
            if args.case=='partial' and max(int(r[3]) for r in lifetime)==0:
                raise SystemExit('No partial updates: '+name)
            if args.case=='hostfull' and name=='host' and ('reason=host-budget' not in text or 'skip picture' not in text):
                raise SystemExit('Budget failure not suppressed: '+name)
            if args.case=='hostfull' and name=='host':
                failures=list(re.finditer(r'failed sheet=([0-9A-F]+).*?reason=host-budget',text))
                if not any('upload sheet='+m.group(1) in text[:m.start()] for m in failures):
                    raise SystemExit('No successful upload followed by a failed retained reload')
                if max(int(r[1]) for r in lifetime)>18432:
                    raise SystemExit('Raw store exceeded the test ceiling')
            if args.case=='nativefail' and name=='host' and ('reason=native-allocation-key-zero' not in text or 'skip picture' not in text):
                raise SystemExit('Native failure not suppressed: '+name)
            if args.case in ('hostfull','nativefail') and name!='host' and '[lb_texstore] failed' in text:
                raise SystemExit('A control PC unexpectedly lost a picture: '+name)
            evidence[name]=dict(hero_id=hero,request_names=sorted(assets),versions=len(versions),
                                upload_hashes=sorted(hashes),rom_hero_poses=poses,palettes=sorted(palettes),
                                lifetime_last=lifetime[-1],lifetime_samples=len(lifetime),
                                raw_peak=max(int(r[1]) for r in lifetime),
                                retired=max(int(r[2]) for r in lifetime))
        (out/'stage3.json').write_text(json.dumps(evidence,indent=2),encoding='utf-8')
        if args.case!='hostfull':
            for name in ('host','fourth'):
                poses=evidence[name]['rom_hero_poses']
                if not any(p.startswith('a') for p in poses) or sum(p.startswith('w') for p in poses)<2:
                    raise SystemExit('Missing attack/direction reload coverage: '+name)
            if len(evidence['host']['palettes'])<2:raise SystemExit('No selection palette change')
            fourth=logs[3].read_text(encoding='utf-8',errors='replace')
            if 'kept hero update for extension slot 52 replayed' not in fourth:
                raise SystemExit('Kept fourth-hero update replay not observed')
        for row in json.loads((out/'completion.json').read_text()):
            if row['loaded']!=1 or any(row['busy']) or row['job']:
                raise SystemExit('Sheet never became idle: '+repr(row))
        return
    if args.case != 'off':
        text = logs[0].read_text(encoding='utf-8',errors='replace')
        required = ['[lb_texstore] allocate','native-copy=suppressed','[lb_texstore] complete',
                    '[lb_texstore] draw-ready','sample '+args.renderer,'native texture resumed']
        if args.case == 'pair':
            required += ['different_pixels=1','native packed/model sampled after host']
            if args.renderer == 'compute':required += ['compute fastpath rejected']
        missing = [s for s in required if s not in text]
        if missing:raise SystemExit('Missing proof evidence: '+repr(missing))
        ids = set(re.findall(r'\[lb_texstore\] allocate .*? id=(\d+)',text))
        expected = 1 if args.case == 'one' else 2
        if len(ids) != expected:raise SystemExit('Expected %d host images, got %r' % (expected,ids))
        for stage in ('queued','latched','sample '+args.renderer):
            got = set(re.findall(r'\[lb_texstore\] '+re.escape(stage)+r' id=(\d+)',text))
            if not ids <= got:raise SystemExit('Missing image identity at '+stage)
        if args.renderer == 'soft':
            got = set(re.findall(r'opaque soft pixel id=(\d+)',text))
            if not ids <= got:raise SystemExit('Not every image produced an opaque software pixel')
        else:
            decoded = re.findall(r'decoded compute id=(\d+).*?rgba_hash=([0-9A-F]+)',text)
            if not ids <= {i for i,h in decoded}:raise SystemExit('Not every image was decoded by compute')
            if args.case == 'pair' and len({h for i,h in decoded})<2:
                raise SystemExit('Compute pair did not produce different decoded images')
        if (out/'completion.json').exists():
            for row in json.loads((out/'completion.json').read_text()):
                if row['loaded']!=1 or any(row['busy']) or row['job']:
                    raise SystemExit('Sheet still busy/pending at end: '+repr(row))
        for log in logs:
            if '[lb_texstore] ERROR' in log.read_text(encoding='utf-8',errors='replace'):
                raise SystemExit('Texture error: '+str(log))

if __name__=='__main__':main()
