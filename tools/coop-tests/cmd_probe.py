"""(cmd_probe: Attack/Retire shortcuts on the guest.) Probe the blue LEGO studs in a co-op story mission (2026-12-08, the HUD work).
Starts a host+guest story mission like coop_sweep.py, lists the entity pool's
collectables, then (host only) spawns a unit on a stud and diffs RAM to find the
"<1> of <2> LEGO Studs collected!" counter.

    python stud_probe.py OVERLAY
"""
import os
import sys
import time
import json

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coop_sweep as cs  # noqa: E402
from lbdbg import Dbg  # noqa: E402

ov = int(sys.argv[1]) if len(sys.argv) > 1 else 1
OUT = os.path.join(cs.SWEEP, "rb", "cmds")
os.makedirs(OUT, exist_ok=True)
DRIVE = os.path.join(cs.SWEEP, "host", "drive.txt")
GDRIVE = os.path.join(cs.SWEEP, "guest", "drive.txt")


def mem(d, a, n):
    out = b""
    while n > 0:
        k = min(n, 0x2000)
        out += bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": k})["hex"])
        a += k
        n -= k
    return out


def u32(d, a):
    return int.from_bytes(mem(d, a, 4), "little")


def ok(p):
    return 0x02000000 <= p < 0x02400000


def entities(d):
    pool = u32(d, 0x02155028)
    arr, cnt = u32(d, pool + 8), u32(d, pool + 0xC)
    ptrs = mem(d, arr, 4 * min(cnt, 2048))
    res = []
    for i in range(min(cnt, 2048)):
        e = int.from_bytes(ptrs[4 * i:4 * i + 4], "little")
        if not ok(e):
            continue
        raw = mem(d, e, 0x230)
        w = lambda o: int.from_bytes(raw[o:o + 4], "little")
        bp = w(8)
        o = w(0x160)
        if ok(o):
            bp2 = u32(d, o + 8)
            if ok(bp2):
                bp = bp2
        idx = int.from_bytes(mem(d, bp + 4, 2), "little") if ok(bp) else -1
        cat = mem(d, bp + 0x5C, 1)[0] if ok(bp) else -1
        res.append(dict(i=i, e=e, vt=w(0), bp=bp, idx=idx, cat=cat, owner=raw[0xE4], alive=raw[0x227],
                        x=(w(0xEC) >> 12) if w(0xEC) < 0x80000000 else -1,
                        y=(w(0xF0) >> 12) if w(0xF0) < 0x80000000 else -1))
    return res


for r in ("host", "guest"):
    import shutil
    shutil.copyfile(os.path.join(cs.SWEEP, "save-master.sav"), os.path.join(cs.SWEEP, r, "saves", "LEGO Battles.sav"))
hlog, glog = os.path.join(OUT, "host.log"), os.path.join(OUT, "guest.log")
host = cs.launch(os.path.join(cs.SWEEP, "host"), cs.HOST_PORT, hlog,
                 {"LB_MP_LISTEN": "1", "LB_COOP_STORY": str(ov), "LB_TEST_DRIVE_FILE": DRIVE,
                  "NDS_DEBUG_ALLOW_WRITES": "1"})
guest = None
try:
    m = cs.wait_for(hlog, r"LB_MP_LISTEN: listening on UDP (\d+)", 60)
    guest = cs.launch(os.path.join(cs.SWEEP, "guest"), cs.GUEST_PORT, glog,
                      {"LB_MP_PEER": "127.0.0.1:" + m.group(1), "LB_TEST_COOP_UNLOCKALL": "1",
                       "LB_TEST_DRIVE_FILE": GDRIVE, "LB_QUICKLOG": "1"})
    cs.wait_for(hlog, r"title screen reached", 90)
    cs.wait_for(glog, r"title screen reached", 90)
    time.sleep(2)
    hd, gd = Dbg(cs.HOST_PORT).connect(20), Dbg(cs.GUEST_PORT).connect(20)
    cs.taps(hd, cs.TO_MENU + cs.HOST)
    cs.taps(gd, cs.TO_MENU + cs.JOIN)
    for _ in range(6):
        gd.tap(80, 47)
        if cs.wait_for(hlog, r"the guest confirmed story overlay %d " % ov, 8):
            break
    time.sleep(2)
    gd.tap(196, 175)
    time.sleep(3)
    for _ in range(8):
        hd.tap(212, 175)
        if cs.wait_for(hlog, r"\[lb_coop_hash\] v2", 20):
            break
    time.sleep(15)
    ents = entities(hd)
    json.dump(ents, open(os.path.join(OUT, "ents-%d.json" % ov), "w"), indent=0)
    from collections import Counter
    print("entities", len(ents), "by cat", Counter(e["cat"] for e in ents), flush=True)
    studs = [e for e in ents if e["vt"] == 0x2149434 and e["alive"] == 0]
    print("collectable idx", Counter(e["idx"] for e in ents if e["vt"] == 0x2149434), flush=True)
    print("BlueStud (bp 211):", len(studs), [(s["x"], s["y"], s["owner"], s["alive"]) for s in studs][:25], flush=True)
    hd.shot(os.path.join(OUT, "start-A.png"), "A")
    hd.shot(os.path.join(OUT, "start-B.png"), "B")
    def gdrive(*lines):
        with open(GDRIVE, "a") as fh:
            fh.write(chr(10).join(lines) + chr(10))
    own = lambda: [e for e in entities(gd) if e["vt"] == 0x2149728 and e["owner"] == 0]
    print("guest sees own units:", len(own()), flush=True)
    gdrive("tapent hero 0 0", "wait 30", "sel", "quick 20619", "wait 30")
    time.sleep(8)
    print("attack mode [02157594+1C] =", u32(gd, 0x02157594 + 0x1C), flush=True)
    gdrive("quick 0", "wait 30", "tapent builder 0 0", "wait 30", "sel", "quick 20617", "wait 40")
    time.sleep(10)
    print("guest own units after retire:", len(own()), "host sees:", len([e for e in entities(hd) if e["vt"] == 0x2149728 and e["owner"] == 0]), flush=True)
    n_before = len(own())
    gdrive("tapent hero 0 0", "wait 30", "quick 20617", "quick 0", "wait 60")
    time.sleep(10)
    print("superseded retire: units", n_before, "->", len(own()), "(should be equal)", flush=True)
    import subprocess as sp
    sp.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
            os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
            "-ProcessId", str(guest.pid), "-Out", os.path.join(OUT, "hud-guest.png")])
    time.sleep(30)
finally:
    cs.stop(host)
    cs.stop(guest)
import subprocess
r = subprocess.run([sys.executable, cs.HASHCMP, hlog, glog], capture_output=True, text=True)
print("hash:", r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-300:], flush=True)
