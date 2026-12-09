"""One test copy, driven by taps from the command line, with screenshots.
    python menu_nav.py OUT "x,y,wait;x,y,wait;..." [shot names after each step]
Each step taps the bottom screen (DS coordinates) then waits; a shot of both
screens (A top, B bottom) is taken after every step. LB_* env passes through."""
import os, sys, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coop_sweep as cs  # noqa: E402
from lbdbg import Dbg  # noqa: E402
out, steps = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)
folder = os.path.join(cs.SWEEP, "host")
log = os.path.join(out, "nav.log")
p = cs.launch(folder, 19870, log, {})
try:
    cs.wait_for(log, r"title screen reached", 90)
    time.sleep(2)
    d = Dbg(19870).connect(20)
    cs.taps(d, cs.TO_MENU)
    d.shot(os.path.join(out, "s0-B.png"), "B")
    for i, st in enumerate([s for s in steps.split(";") if s.strip()], 1):
        if st.startswith("mem"):   # mem,wait -- the cutscene detection's inputs
            w = float(st.split(",")[1])
            import json
            rd = lambda a: int.from_bytes(bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": 4})["hex"]), "little")
            fl = json.load(open(os.path.join(cs.ROOT, "wt", "claude-build", "out", "eur", "files.json")))
            mv = [(f["rom_offset"], f["rom_offset"] + f["size"], f["path"]) for f in fl if (f.get("path") or "").startswith("Movies/")]
            for k in range(8):
                slot = rd(0x02157EE0)
                vt = rd(slot) if 0x02000000 <= slot < 0x02400000 else 0
                src = rd(0x021683E0 + 0x1C)
                hit = next((m[2] for m in mv if m[0] <= src < m[1]), "-")
                regs = [rd(0x02157E3C + 4 * i) for i in range(0x62)]
                live = ["%02X:%08X" % (i, r) for i, r in enumerate(regs) if 0x02000000 <= r < 0x02400000]
                print("slot29 %08X vt %08X | card src %08X (%s) | card +0x18..0x28 %s" % (
                    slot, vt, src, hit, " ".join("%08X" % rd(0x021683E0 + o) for o in range(0x10, 0x30, 4))), flush=True)
                if k == 0:
                    print("live registry:", " ".join(live), flush=True)
                time.sleep(0.5)
            time.sleep(w)
            continue
        if st.startswith("click:"):   # click:x,y,wait -- a mouse click in window client pixels
            x, y, w = (float(v) for v in st[6:].split(","))
            for down in (True, False):
                d.req({"cmd": "frontend_input", "action": "click", "x": int(x), "y": int(y), "down": down})
                time.sleep(0.15)
        elif st.startswith("key:"):   # key:NAME,wait -- a key press through the frontend (no mouse capture)
            name, w = st[4:].split(",")
            w = float(w)
            d.req({"cmd": "frontend_input", "action": "key", "key": name, "down": True})
            time.sleep(0.15)
            d.req({"cmd": "frontend_input", "action": "key", "key": name, "down": False})
        elif not st.startswith("click:"):
            x, y, w = (float(v) for v in st.split(","))
            if x >= 0:
                d.tap(int(x), int(y))
        time.sleep(w)
        d.shot(os.path.join(out, "s%d-A.png" % i), "A")
        d.shot(os.path.join(out, "s%d-B.png" % i), "B")
        subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                        os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                        "-ProcessId", str(p.pid), "-Out", os.path.join(out, "s%d-win.png" % i)])
finally:
    cs.stop(p)
