"""Story probe (2026-12-09): the tree attack in a story mission.

    python tree_story.py OVERLAY        (54 = ck2_3)

Host + guest start the mission like coop_sweep.run_mission, then
sc_treeprobe.py runs against the host (owner 0)."""
import os, re, sys, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coop_sweep as cs  # noqa: E402
from lbdbg import Dbg  # noqa: E402

ov = int(sys.argv[1]) if len(sys.argv) > 1 else 54
OUT = os.path.join(cs.SWEEP, "rb", "tree")
os.makedirs(OUT, exist_ok=True)
NAMES = ("host", "guest")
RBD = {n: os.path.join(cs.SWEEP, n) for n in NAMES}
for n in NAMES:
    open(os.path.join(RBD[n], "drive.txt"), "w").close()
    cs.shutil.copyfile(os.path.join(cs.SWEEP, "save-master.sav"), os.path.join(RBD[n], "saves", "LEGO Battles.sav"))
logs = [os.path.join(OUT, n + ".log") for n in NAMES]
ENV = {"NDS_DEBUG_ALLOW_WRITES": "1", "LB_TEST_DRIVE_FILE": "drive.txt"}


def drive(who, lines):
    with open(os.path.join(RBD[who], "drive.txt"), "a") as fh:
        fh.write("\n".join(lines) + "\n")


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


procs = []
try:
    procs.append(cs.launch(RBD["host"], cs.HOST_PORT, logs[0], dict(ENV, LB_MP_LISTEN="1", LB_COOP_STORY=str(ov))))
    m = cs.wait_for(logs[0], r"LB_MP_LISTEN: listening on UDP (\d+)", 60)
    genv = dict(ENV, LB_MP_PEER="127.0.0.1:" + m.group(1), LB_TEST_COOP_UNLOCKALL="1")
    for kv in os.environ.get("GUEST_ENV", "").split():   # GUEST_ENV="K=V K=V": the guest only
        k, _, v = kv.partition("=")
        genv[k] = v
    procs.append(cs.launch(RBD["guest"], cs.GUEST_PORT, logs[1], genv))
    for lg in logs:
        assert cs.wait_for(lg, r"title screen reached", 90), lg
    time.sleep(2)
    hd, gd = Dbg(cs.HOST_PORT).connect(20), Dbg(cs.GUEST_PORT).connect(20)
    ds = [hd, gd]
    if os.environ.get("PRE_SC"):   # a scenario started right after connecting (e.g. a sampler thread)
        exec(compile(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), os.environ["PRE_SC"])).read(),
                     os.environ["PRE_SC"], "exec"))
    cs.taps(hd, cs.TO_MENU + cs.HOST)
    cs.taps(gd, cs.TO_MENU + cs.JOIN)
    for _ in range(6):
        gd.tap(80, 47)
        if cs.wait_for(logs[0], r"the guest confirmed story overlay %d " % ov, 8):
            break
    time.sleep(2)
    gd.tap(196, 175)
    time.sleep(3)
    for _ in range(8):
        hd.tap(212, 175)
        if cs.wait_for(logs[0], r"\[lb_coop_hash\] v2", 20):
            break
    print("mission started", flush=True)
    time.sleep(25)            # past the opening dialogue
    for _ in range(6):        # close any opening text box (Continue)
        hd.tap(128, 170); time.sleep(1)
    SC = os.environ.get("TREE_SC", "sc_treeprobe.py")
    exec(compile(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), SC)).read(), SC, "exec"))
finally:
    for p in procs:
        cs.stop(p)
