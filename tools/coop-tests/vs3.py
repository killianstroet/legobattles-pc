"""Three-player versus (1v1v1) on three test copies: sweep/rb/host, guest, third.

The host lists a versus lobby (Multiplayer -> Host, the default map); the
other two join it over loopback (LB_MP_PEER). In the match, every copy orders
its own units back and forth through its drive file (`move`; the aid refuses a
non-local player's units, so each copy is offered all three players' units and
only its own go through). Then the checksum logs are compared, host against
each joiner.

    python scripts/vs3.py [minutes=4]
Results: sweep/rb/run3/ (host.log, guest.log, third.log, screenshots).
"""
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coop_sweep as cs  # noqa: E402
from lbdbg import Dbg  # noqa: E402

RB = os.path.join(cs.SWEEP, "rb")
OUT = os.path.join(RB, "run3")
_game_args = cs.game_args
# VS3_BASES=1: each copy on its own UDP base (26800 + 100*i), so the copies no longer
# reach each other by the local broadcast sweep: the remote path, as between PCs.
cs.game_args = lambda folder, port: _game_args(folder, port) + ["--local-wireless-port", str(
    26800 + (100 * ("host", "guest", "third", "fourth").index(os.path.basename(folder))
             if os.environ.get("VS3_BASES") else 0))]
MINUTES = float(sys.argv[1]) if len(sys.argv) > 1 else 4
N = int(os.environ.get("VS_N", "3"))         # VS_N=4: a fourth copy (four players is on unless LB_FOUR=0)
NAMES = ("host", "guest", "third", "fourth")[:N]
PORTS = tuple(19860 + i for i in range(N))


def drive(who, lines):
    with open(os.path.join(RB, who, "drive.txt"), "a") as fh:
        fh.write("\n".join(lines) + "\n")


def u32(d, a):
    return int.from_bytes(bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": 4})["hex"]), "little")


def ents(who, owner, log):
    before = cs.read(log).count("[lb_drive] ents")
    drive(who, ["owner %d" % owner, "ents"])
    for _ in range(40):
        t = cs.read(log)
        if t.count("[lb_drive] ents") > before:
            time.sleep(1)
            t = cs.read(log)
            last = t[t.rfind("[lb_drive] ents"):]
            return re.findall(r"\[lb_drive\]   ([0-9A-F]{8}) handle ([0-9A-F]{4}) bp (\d+) cat (\d+)", last)
        time.sleep(0.5)
    return []


# VS3_WATCHMEM=lo:hi (hex): sample that RAM on every copy once a second in the
# match and report every byte that was ever nonzero (with its first value).
WATCH = os.environ.get("VS3_WATCHMEM")
WLO, WHI = (int(x, 16) for x in WATCH.split(":")) if WATCH else (0, 0)
WSEEN = [dict() for _ in range(4)]
WCOUNT = [0] * 4


def seen_mem(k, d):
    try:
        mem = bytes.fromhex(d.req({"cmd": "read_mem", "addr": WLO, "len": WHI - WLO})["hex"])
    except Exception:
        return
    WCOUNT[k] += 1
    for i, b in enumerate(mem):
        if b and (WLO + i) not in WSEEN[k]:
            WSEEN[k][WLO + i] = b


def shots(tag, ds):
    for name, d in zip(NAMES, ds):
        d.shot(os.path.join(OUT, "%s-%s-B.png" % (tag, name)), "B")


os.makedirs(OUT, exist_ok=True)
for extra in NAMES[2:]:
    folder = os.path.join(RB, extra)
    if not os.path.exists(os.path.join(folder, "LegoBattles.exe")):
        shutil.copytree(os.path.join(RB, "guest"), folder,
                        ignore=shutil.ignore_patterns("logs", "*.log", "drive.txt", "screenshots"))
for r in NAMES:
    os.makedirs(os.path.join(RB, r, "saves"), exist_ok=True)
    shutil.copyfile(os.environ.get("VS3_SAVE") or os.path.join(cs.SWEEP, "save-master.sav"), os.path.join(RB, r, "saves", "LEGO Battles.sav"))
    open(os.path.join(RB, r, "drive.txt"), "w").close()
logs = [os.path.join(OUT, n + ".log") for n in NAMES]
env = {"NDS_DEBUG_ALLOW_WRITES": "1", "LB_COOP_SYNCHASH": "30", "LB_TEST_DRIVE_FILE": "drive.txt"}
if os.environ.get("VS3_LOBBY_ON"):           # VS3_LOBBY_ON=1: our lobby server stays on (the match log upload test)
    env["LB_COOP_LOBBY"] = "1"
# Four players is on by default since v6; LB_FOUR=0 turns it off. Passed through as given.
FOUR = os.environ.get("LB_FOUR", "1") != "0"
if "LB_FOUR" in os.environ:
    env["LB_FOUR"] = os.environ["LB_FOUR"]
procs = []
try:
    procs.append(cs.launch(os.path.join(RB, "host"), PORTS[0], logs[0], dict(env, LB_MP_LISTEN="1")))
    m = cs.wait_for(logs[0], r"LB_MP_LISTEN: listening on UDP (\d+)", 60)
    if not m:
        sys.exit("no listen")
    for i in range(1, N):
        procs.append(cs.launch(os.path.join(RB, NAMES[i]), PORTS[i], logs[i],
                               dict(env, LB_MP_PEER="127.0.0.1:%s" % m.group(1))))
    for lg in logs:
        if not cs.wait_for(lg, r"title screen reached", 120):
            sys.exit("no title: " + lg)
    time.sleep(2)
    ds = [Dbg(p).connect(20) for p in PORTS]
    for d in ds:
        cs.taps(d, cs.TO_MENU)
    # VS3_MAP_RIGHT=n: n presses of the map list's right arrow (208,139) before the
    # map Continue (Sol batch 37: 3 from The Pond = River Crossing if all maps unlocked).
    mr = int(os.environ.get("VS3_MAP_RIGHT", "0"))
    cs.taps(ds[0], cs.HOST[:3] + [(208, 139, 2)] * mr)
    if mr:
        ds[0].shot(os.path.join(OUT, "map-host-B.png"), "B")
    cs.taps(ds[0], cs.HOST[3:])
    for i in range(1, N):
        cs.taps(ds[i], cs.JOIN)
        for _ in range(6):
            ds[i].tap(80, 47)
            time.sleep(8)
            ds[i].shot(os.path.join(OUT, "join-%s-B.png" % NAMES[i]), "B")
            if re.search(r"(?i)joined|connected|lobby member|station", cs.read(logs[i])[-20000:]):
                break
        time.sleep(4)
    shots("lobby", ds)
    if os.environ.get("VS3_LOBBY"):             # VS3_LOBBY=file.py: run in the lobby, before Ready
        exec(compile(open(os.environ["VS3_LOBBY"]).read(), os.environ["VS3_LOBBY"], "exec"))
    for i in range(1, N):
        ds[i].tap(196, 175)
        time.sleep(3)
    if FOUR:                                    # the moved lobby records and the connected bitmap
        def lobby_state(tag):
            for name, d in zip(NAMES, ds):
                recs = bytes.fromhex(d.req({"cmd": "read_mem", "addr": 0x023F9520, "len": 0xB0})["hex"])
                bm = int.from_bytes(bytes.fromhex(d.req({"cmd": "read_mem", "addr": 0x02158AEA, "len": 2})["hex"]), "little")
                print("%s %-6s bitmap %04X  recs +20/+21: %s" % (tag, name, bm,
                      " ".join("%02X/%02X" % (recs[0x2C * i + 0x20], recs[0x2C * i + 0x21]) for i in range(4))), flush=True)
        lobby_state("lobby")
    started = False
    if os.environ.get("VS_HOLD"):               # VS_HOLD=<s>: drive by hand through sweep/rb/cmd.txt:
        cmdf, rep = os.path.join(RB, "cmd.txt"), os.path.join(RB, "reply.txt")   # "<i> tap x y",
        end = time.time() + float(os.environ["VS_HOLD"])                       # "<i> shot name",
        print("holding; commands in sweep/rb/cmd.txt", flush=True)              # "state", "go"
        while time.time() < end:
            time.sleep(0.5)
            if not os.path.exists(cmdf):
                continue
            lines = open(cmdf).read().splitlines()
            os.remove(cmdf)
            out, go = [], False
            for ln in lines:
                a = ln.split()
                if not a:
                    continue
                try:
                    if a[0] == "go":
                        go = True
                    elif a[0] == "state":
                        lobby_state("state")
                        out.append("state: printed")
                    elif a[0] == "wait":
                        time.sleep(float(a[1]))
                        out.append(ln + ": ok")
                    elif a[1] == "tap":
                        ds[int(a[0])].tap(int(a[2]), int(a[3]))
                        out.append(ln + ": ok")
                    elif a[1] == "t3":           # "<i> t3 name": interpreter coverage -> run3/name.json
                        import json
                        es = ds[int(a[0])].req({"cmd": "tier3_coverage", "max": 262144})["entries"]
                        json.dump(es, open(os.path.join(OUT, a[2] + ".json"), "w"))
                        out.append("%s: %d entries" % (ln, len(es)))
                    elif a[1] == "read":         # "<i> read hexaddr len"
                        out.append("%s: %s" % (ln, ds[int(a[0])].req({"cmd": "read_mem", "addr": int(a[2], 16), "len": int(a[3])})["hex"]))
                    elif a[1] == "stats":
                        out.append("%s: %s" % (ln, ds[int(a[0])].req({"cmd": "dispatch_stats"})))
                    elif a[1] == "teams":        # "<i> teams": Team+0x10 id, +0x64 colour; setup colours
                        d = ds[int(a[0])]
                        rd = lambda ad: int.from_bytes(bytes.fromhex(d.req({"cmd": "read_mem", "addr": ad, "len": 4})["hex"]), "little")
                        pool = rd(0x0215540C)
                        arr, cnt = rd(pool + 8), rd(pool + 0xC)
                        ts = [(rd(rd(arr + 4 * k) + 0x10), rd(rd(arr + 4 * k) + 0x64)) for k in range(min(cnt, 8))]
                        setup = rd(0x02154080)
                        sc = [rd(setup + 0xDC + 4 * k) for k in range(4)] if 0x02000000 <= setup < 0x02400000 else []
                        out.append("%s: teams (id, colour) %s; setup colours %s" % (ln, ts, sc))
                    elif a[1] == "sheets":       # "<i> sheets": every loaded sheet's VRAM key (+0x58) and size (+0x60)
                        d = ds[int(a[0])]
                        rd = lambda ad: int.from_bytes(bytes.fromhex(d.req({"cmd": "read_mem", "addr": ad, "len": 4})["hex"]), "little")
                        mgr = rd(0x02151DD8)
                        rows = []
                        for k in range(250):
                            sh = rd(mgr + 4 + 4 * k) if k < 51 else rd(0x023FB000 + 4 * k)
                            if 0x02000000 <= sh < 0x02400000:
                                rows.append("%d:%X/%X/t%d" % (k, rd(sh + 0x58), rd(sh + 0x60), rd(sh + 0x0C) & 0xFF))
                        out.append("%s: %s" % (ln, " ".join(rows)))
                    elif a[1] == "key":          # "<i> key <bit>" (3 = Start)
                        ds[int(a[0])].press(int(a[2]))
                        out.append(ln + ": ok")
                    elif a[1] == "shot":
                        ds[int(a[0])].shot(os.path.join(OUT, a[2] + "-B.png"), "B")
                        ds[int(a[0])].shot(os.path.join(OUT, a[2] + "-A.png"))
                        out.append(ln + ": ok")
                except Exception as e:  # noqa: BLE001
                    out.append("%s: error %s" % (ln, e))
            out.append("started: %s" % all("[lb_coop_hash] v2" in cs.read(lg) for lg in logs))
            with open(rep, "a") as fh:
                fh.write("\n".join(out) + "\n---\n")
            if go:
                break
        started = all("[lb_coop_hash] v2" in cs.read(lg) for lg in logs)
    if os.environ.get("VS_CLEAN"):              # one press each, screenshots between (no toggling)
        time.sleep(4)
        ds[0].tap(212, 175)                     # lobby Continue
        time.sleep(8)
        shots("army", ds)
        if os.environ.get("VS3_ARMY"):          # VS3_ARMY=file.py: run on the army screens, before Ready
            exec(compile(open(os.environ["VS3_ARMY"]).read(), os.environ["VS3_ARMY"], "exec"))
        for i in range(1, N):
            ds[i].tap(212, 175)                 # army screen Ready
            time.sleep(2)
        time.sleep(5)
        shots("armyready", ds)
        ds[0].tap(212, 175)                     # army screen Start
        for _ in range(40):
            if all("[lb_coop_hash] v2" in cs.read(lg) for lg in logs):
                started = True
                break
            time.sleep(1)
    for _ in range(0 if (os.environ.get("VS_CLEAN") or os.environ.get("VS_HOLD")) else 8):
        ds[0].tap(212, 175)            # lobby Start; then the army screen, where the
        time.sleep(6)                  # joiners press Ready and the host waits
        for i in range(1, N):
            ds[i].tap(212, 175)
            time.sleep(2)
        for _ in range(20):
            if all("[lb_coop_hash] v2" in cs.read(lg) for lg in logs):
                started = True
                break
            time.sleep(1)
        if started:
            break
    shots("start", ds)
    if not started and FOUR:
        lobby_state("stuck")
        ds[0].tap(212, 175)                     # one clean Start on the host's army screen
        time.sleep(12)
        started = all("[lb_coop_hash] v2" in cs.read(lg) for lg in logs)
        print("after one more Start: %s" % ("started" if started else "still not"), flush=True)
        shots("start2", ds)
        lobby_state("after")
    if not started:
        sys.exit("no start on all %d (see run3/*-B.png)" % N)
    print("all %d in the match" % N, flush=True)
    time.sleep(10)
    if os.environ.get("VS3_PAUSE"):             # VS3_PAUSE=1: every copy opens the pause menu; both screens shot
        for d in ds:
            d.press(3)
        time.sleep(4)
        for name, d in zip(NAMES, ds):
            d.shot(os.path.join(OUT, "pause-%s-A.png" % name), "A")
            d.shot(os.path.join(OUT, "pause-%s-B.png" % name), "B")
        d = ds[0]
        cache = u32(d, 0x020D7864)
        scr = u32(d, cache + 0x60) if 0x02000000 <= cache < 0x02400000 else 0
        print("score screen %08X (cache %08X)" % (scr, cache), flush=True)
        if scr:
            mem = bytes.fromhex(d.req({"cmd": "read_mem", "addr": scr, "len": 0x1A0})["hex"])
            print("tail D0..DF: %s" % mem[0xD0:0xE0].hex(), flush=True)
            for i in range(4):
                row = mem[0xE0 + 0x30 * i:0x110 + 0x30 * i]
                sub = int.from_bytes(row[0x10:0x14], "little")
                ws = [u32(d, sub + 4 * k) for k in range(2)] if 0x02000000 <= sub < 0x02400000 else []
                print("row %d: %s | +10 -> %08X widgets %s" % (i, row.hex(), sub, " ".join("%08X" % w for w in ws)),
                      flush=True)
        if scr:
            lay = u32(d, scr + 0x1C)
            cnt = u32(d, lay) >> 16 & 0xFF
            print("layout %08X count %d" % (lay, cnt), flush=True)
            for i in range(cnt):
                w = u32(d, lay + 0xC + 4 * i)
                rec = u32(d, w + 4) if 0x02000000 <= w < 0x02400000 else 0
                wid = (u32(d, rec) >> 16) & 0xFFFF if 0x02000000 <= rec < 0x02400000 else -1
                print("  widget %d %08X rec %08X id %X" % (i, w, rec, wid), flush=True)
            for i in range(4):
                p = u32(d, 0x021571E4 + 0x18 + 0xA4 * i + 8)
                raw = bytes.fromhex(d.req({"cmd": "read_mem", "addr": p, "len": 24})["hex"]) if 0x02000000 <= p < 0x02400000 else b""
                print("  name %d @%08X: %s" % (i, p, raw.hex()), flush=True)
        hdr = bytes.fromhex(d.req({"cmd": "read_mem", "addr": 0x021571E4, "len": 0x18 + 0xA4 * 4})["hex"])
        print("results count %d (port copy %d)" % (hdr[0x12], u32(d, 0x023F9B60 + 0x10) >> 16 & 0xFF), flush=True)
        for i in range(4):
            r = hdr[0x18 + 0xA4 * i:0x18 + 0xA4 * i + 0x30]
            print("result %d: %s" % (i, r.hex()), flush=True)
        for d in ds:
            d.press(3)
        time.sleep(3)
        print("pause screens shot", flush=True)
    if os.environ.get("VS3_DUMP"):              # VS3_DUMP=1: the top of RAM of each copy, in the match
        for name, d in zip(NAMES, ds):
            top = bytearray()
            for a in range(0x023F8000, 0x02400000, 0x2000):
                top += bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": 0x2000})["hex"])
            open(os.path.join(OUT, "top-%s.bin" % name), "wb").write(top)
        print("dumped 0x023F8000.. of each copy", flush=True)
    if os.environ.get("VS3_AFTER"):             # VS3_AFTER=file.py: run that scenario in the match, then stop
        exec(compile(open(os.environ["VS3_AFTER"]).read(), os.environ["VS3_AFTER"], "exec"))
        sys.exit(0)
    # Each copy is offered every player's units; the aid moves only its own.
    units = {}
    for k in range(N):
        units[k] = ents("host", k, logs[0])
        print("owner %d: %d units" % (k, len(units[k])), flush=True)
    end, n = time.time() + MINUTES * 60, 0
    while time.time() < end and all(p.poll() is None for p in procs):
        for k, us in units.items():
            if not us:
                continue
            e = int(us[0][0], 16)
            x, y = (u32(ds[0], e + 0xEC) >> 12) // 24, (u32(ds[0], e + 0xF0) >> 12) // 16
            dy = 3 if n % 2 == 0 else -3
            slots = " ".join(str(int(h, 16) >> 8) for _, h, _, _ in us)
            # The aid holds one move at a time (a second line in the same batch
            # replaces it), so each copy gets only its own player's order:
            # 2026-11-29 run, host = owner 0, guest = 1, third = 2.
            drive(NAMES[k], ["move %d %d %s" % (x, y + dy, slots)])
        n += 1
        if WATCH:
            for _ in range(15):
                for k, d in enumerate(ds):
                    seen_mem(k, d)
                time.sleep(1)
        else:
            time.sleep(15)
    shots("end", ds)
    if WATCH:
        for k, name in enumerate(NAMES):
            ch = sorted(WSEEN[k].items())
            print("%s: %d samples; bytes of 0x%08X..0x%08X ever nonzero: %d" % (
                name, WCOUNT[k], WLO, WHI, len(ch)), flush=True)
            runs, prev = [], None
            for a, v in ch:
                if prev is not None and a == prev + 1:
                    runs[-1][1] = a
                    runs[-1][2].append(v)
                else:
                    runs.append([a, a, [v]])
                prev = a
            for lo, hi, vs in runs:
                print("  %08X..%08X %s" % (lo, hi, bytes(vs[:16]).hex()), flush=True)
    for name, lg in zip(NAMES, logs):
        t = cs.read(lg)
        outcomes = {}
        for o in re.findall(r"move aid: \d+ unit\(s\) from slot -?\d+ to [\d,-]+: (.*)", t):
            outcomes[o] = outcomes.get(o, 0) + 1
        print("%s: alive %s; move aid outcomes %s" % (
            name, "yes" if procs[NAMES.index(name)].poll() is None else "NO", outcomes), flush=True)
    for i in range(1, N):
        r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
        print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr),
              flush=True)
finally:
    for p in procs:
        cs.stop(p)
