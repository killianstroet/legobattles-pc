"""v6 check: a third player is refused by a story co-op lobby (sweep/rb copies).

Host (story overlay armed with LB_COOP_STORY), guest and third start on this PC.
The guest joins, then the third tries; the host should log "2 players" and the
third "the host refused". Then the host starts with the guest and the two stay
in sync for a minute.

    python -u scripts/story3.py [overlay]
"""
import os
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coop_sweep as cs  # noqa: E402
from lbdbg import Dbg  # noqa: E402

OV = int(sys.argv[1]) if len(sys.argv) > 1 else 19
RB = os.path.join(cs.SWEEP, "rb")
OUT = os.path.join(RB, "story3")
NAMES = ("host", "guest", "third")
PORTS = (19860, 19861, 19862)
os.makedirs(OUT, exist_ok=True)
for r in NAMES:
    os.makedirs(os.path.join(RB, r, "saves"), exist_ok=True)
    shutil.copyfile(os.path.join(cs.SWEEP, "save-master.sav"), os.path.join(RB, r, "saves", "LEGO Battles.sav"))
logs = [os.path.join(OUT, n + ".log") for n in NAMES]
procs = []
ok = True


def check(what, cond):
    global ok
    print(("PASS " if cond else "FAIL ") + what, flush=True)
    ok = ok and bool(cond)


try:
    procs.append(cs.launch(os.path.join(RB, "host"), PORTS[0], logs[0],
                           {"LB_MP_LISTEN": "1", "LB_COOP_STORY": str(OV)}))
    m = cs.wait_for(logs[0], r"LB_MP_LISTEN: listening on UDP (\d+)", 60)
    if not m:
        sys.exit("no listen")
    for i in (1, 2):
        procs.append(cs.launch(os.path.join(RB, NAMES[i]), PORTS[i], logs[i],
                               {"LB_MP_PEER": "127.0.0.1:" + m.group(1), "LB_TEST_COOP_UNLOCKALL": "1"}))
    for lg in logs:
        if not cs.wait_for(lg, r"title screen reached", 120):
            sys.exit("no title: " + lg)
    time.sleep(2)
    ds = [Dbg(p).connect(20) for p in PORTS]
    for d in ds:
        cs.taps(d, cs.TO_MENU)
    cs.taps(ds[0], cs.HOST)
    cs.taps(ds[1], cs.JOIN)
    joined = False
    for _ in range(6):
        ds[1].tap(80, 47)
        if cs.wait_for(logs[0], r"the guest confirmed story overlay %d " % OV, 8):
            joined = True
            break
    check("guest joined the story lobby", joined)
    check("host lobby sized for 2 players", cs.wait_for(logs[0], r"data sharing as session \w+, 2 players", 5))
    cs.taps(ds[2], cs.JOIN)
    time.sleep(6)
    ds[2].shot(os.path.join(OUT, "third-list-B.png"), "B")
    refused = None
    for _ in range(4):
        ds[2].tap(80, 47)
        refused = cs.wait_for(logs[2], r"the host refused|AID \d+, sharing", 8)
        if refused:
            break
    ds[2].shot(os.path.join(OUT, "third-B.png"), "B")
    time.sleep(1.5)
    subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                    "-ProcessId", str(procs[2].pid), "-Out", os.path.join(OUT, "third-window.png")])
    tl = cs.read(logs[2])
    print("third: %s" % ("refused with the story reason" if "a story co-op lobby with its two players" in tl
                         else "refused, no reason" if "the host refused" in tl
                         else "JOINED" if refused else "never connected (lobby not offered)"), flush=True)
    check("third player not admitted", "AID 2 joins" not in cs.read(logs[0]) and not (refused and "sharing" in refused.group(0)))
    check("host admitted no second partner", "AID 2 joins" not in cs.read(logs[0]))
    time.sleep(2)
    ds[1].tap(196, 175)                          # Ready
    time.sleep(3)
    started = False
    for _ in range(8):
        ds[0].tap(212, 175)                      # Start
        if cs.wait_for(logs[0], r"\[lb_coop_hash\] v2", 20):
            started = True
            break
    check("story mission started with two players", started)
    if started:
        if os.environ.get("STORY_WATCHMEM"):     # lo:hi hex, sampled on host and guest once a second
            lo, hi = (int(x, 16) for x in os.environ["STORY_WATCHMEM"].split(":"))
            seen = [dict(), dict()]
            for _ in range(int(os.environ.get("STORY_SECONDS", "180"))):
                for k in (0, 1):
                    try:
                        mem = bytes.fromhex(ds[k].req({"cmd": "read_mem", "addr": lo, "len": hi - lo})["hex"])
                    except Exception:
                        continue
                    for i, b in enumerate(mem):
                        if b and lo + i not in seen[k]:
                            seen[k][lo + i] = b
                time.sleep(1)
            for k in (0, 1):
                above = sorted(a for a in seen[k] if a >= 0x023F9006)
                print("%s: nonzero bytes in %08X..%08X: %d; at or above 023F9006: %s" % (
                    NAMES[k], lo, hi, len(seen[k]), " ".join("%08X" % a for a in above[:40]) or "none"), flush=True)
        else:
            time.sleep(60)
        if os.environ.get("STORY_PAUSE"):        # the host's pause screens, both engines
            ds[0].press(3)
            time.sleep(4)
            ds[0].shot(os.path.join(OUT, "pause-host-A.png"), "A")
            ds[0].shot(os.path.join(OUT, "pause-host-B.png"), "B")
            ds[0].press(3)
            time.sleep(5)
finally:
    for p in procs:
        cs.stop(p)
r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[1]], capture_output=True, text=True)
print(r.stdout.strip(), flush=True)
check("host and guest in sync", r.returncode == 0)
print("ALL PASS" if ok else "SOME FAILED", flush=True)
