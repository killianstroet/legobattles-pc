"""Probe the blue LEGO studs in a co-op story mission (2026-12-08, the HUD work).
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
OUT = os.path.join(cs.SWEEP, "rb", "studs")
os.makedirs(OUT, exist_ok=True)
DRIVE = os.path.join(cs.SWEEP, "host", "drive.txt")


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
                      {"LB_MP_PEER": "127.0.0.1:" + m.group(1), "LB_TEST_COOP_UNLOCKALL": "1"})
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
    if studs and os.environ.get("PROBE_PICK"):
        lo, hi = 0x02000000, 0x02400000
        own = [e for e in ents if e["vt"] == 0x2149728 and e["owner"] == 0]
        bpid = own[0]["idx"] if own else 1
        snaps = [mem(hd, lo, hi - lo)]
        time.sleep(12)
        snaps.append(mem(hd, lo, hi - lo))
        for s_ in studs[:2]:
            with open(DRIVE, "a") as fh:
                fh.write("spawn %d 0 %d %d 1" % (bpid, s_["x"] // 24, s_["y"] // 16) + chr(10))
            time.sleep(12)
            snaps.append(mem(hd, lo, hi - lo))
            print("studs left", len([e for e in entities(hd) if e["vt"] == 0x2149434 and e["alive"] == 0]), flush=True)
        a0, a1, a2, a3 = snaps
        open(os.path.join(OUT, "snap0-%d.bin" % ov), "wb").write(a0)
        open(os.path.join(OUT, "snap3-%d.bin" % ov), "wb").write(a3)
        for width in (1, 2, 4):
            hits = []
            for off in range(0, len(a0) - width + 1, width):
                v = [int.from_bytes(x[off:off + width], "little") for x in (a0, a1, a2, a3)]
                if v[0] == v[1] and v[2] == v[0] + 1 and v[3] == v[0] + 2:
                    hits.append((hex(lo + off), v))
            print("width", width, len(hits), hits[:40], flush=True)
        import subprocess
        for who, pr in (("host", host), ("guest", guest)):
            subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                            os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                            "-ProcessId", str(pr.pid), "-Out", os.path.join(OUT, "win-%s.png" % who)])
        hd.shot(os.path.join(OUT, "pick2-A.png"), "A")
        hd.shot(os.path.join(OUT, "pick2-B.png"), "B")
finally:
    cs.stop(host)
    cs.stop(guest)
