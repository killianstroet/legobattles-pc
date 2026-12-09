"""v6 check: a v6 player looking at a v5 lobby gets the older-version message.

sweep/rb/oldv5 (the v5 package exe) hosts a versus lobby; sweep/rb/guest (v6)
opens Join and taps the lobby row. The v6 log should say "older version (LBV1)".

    python -u scripts/oldv5.py
"""
import os
import shutil
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coop_sweep as cs  # noqa: E402
from lbdbg import Dbg  # noqa: E402

RB = os.path.join(cs.SWEEP, "rb")
OUT = os.path.join(RB, "oldv5-run")
NAMES = ("oldv5", "guest")
PORTS = (19860, 19861)
os.makedirs(OUT, exist_ok=True)
for r in NAMES:
    os.makedirs(os.path.join(RB, r, "saves"), exist_ok=True)
    shutil.copyfile(os.path.join(cs.SWEEP, "save-master.sav"), os.path.join(RB, r, "saves", "LEGO Battles.sav"))
logs = [os.path.join(OUT, n + ".log") for n in NAMES]
procs = []
try:
    procs.append(cs.launch(os.path.join(RB, "oldv5"), PORTS[0], logs[0], {"LB_MP_LISTEN": "1"}))
    m = cs.wait_for(logs[0], r"LB_MP_LISTEN: listening on UDP (\d+)", 60)
    if not m:
        sys.exit("no listen")
    procs.append(cs.launch(os.path.join(RB, "guest"), PORTS[1], logs[1],
                           {"LB_MP_PEER": "127.0.0.1:" + m.group(1)}))
    for lg in logs:
        if not cs.wait_for(lg, r"title screen reached", 120):
            sys.exit("no title: " + lg)
    time.sleep(2)
    ds = [Dbg(p).connect(20) for p in PORTS]
    for d in ds:
        cs.taps(d, cs.TO_MENU)
    cs.taps(ds[0], cs.HOST)
    cs.taps(ds[1], cs.JOIN)
    seen = None
    for _ in range(6):
        ds[1].tap(80, 47)
        seen = cs.wait_for(logs[1], r"older version \(LBV1\)", 8)
        if seen:
            break
    time.sleep(2)
    ds[1].shot(os.path.join(OUT, "v6-join-B.png"), "B")
    ds[1].shot(os.path.join(OUT, "v6-join-A.png"), "A")
    print(("PASS" if seen else "FAIL") + " v6 noticed the v5 lobby", flush=True)
    print(("PASS" if "AID 1 joins" not in cs.read(logs[0]) else "FAIL") + " v5 host admitted nobody", flush=True)
finally:
    for p in procs:
        cs.stop(p)
