"""Screenshots of settings menu pages (2026-12-09): one test copy per page,
LB_PANEL_OPEN_AT opens the menu, LB_PANEL_TAB picks the page (its id).
    python menu_shots.py OUTDIR id [id ...]"""
import os, sys, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coop_sweep as cs  # noqa: E402
out = sys.argv[1]
os.makedirs(out, exist_ok=True)
folder = os.path.join(cs.SWEEP, "host")
for tab in sys.argv[2:]:
    log = os.path.join(out, "menu.log")
    p = cs.launch(folder, 19870, log, {"LB_PANEL_OPEN_AT": "6", "LB_PANEL_TAB": tab})
    try:
        cs.wait_for(log, r"title screen reached", 90)
        time.sleep(10)
        subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                        os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                        "-ProcessId", str(p.pid), "-Out", os.path.join(out, "menu-%s.png" % tab.replace(" ", "_"))])
    finally:
        cs.stop(p)
    print("shot", tab, flush=True)
