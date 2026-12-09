"""One test copy: open the menu with a search typed, click a point (window
client pixels), then screenshot. python menu_click.py OUT SEARCH X Y"""
import os, sys, time, subprocess
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coop_sweep as cs  # noqa: E402
from lbdbg import Dbg  # noqa: E402
out, search, x, y = sys.argv[1], sys.argv[2], int(sys.argv[3]), int(sys.argv[4])
os.makedirs(out, exist_ok=True)
folder = os.path.join(cs.SWEEP, "host")
log = os.path.join(out, "menu.log")
p = cs.launch(folder, 19870, log, {"LB_PANEL_OPEN_AT": "6", "LB_MENU_SEARCH": search,
                                    "LB_SWEAR_SELFTEST": os.environ.get("LB_SWEAR_SELFTEST", "")})
try:
    cs.wait_for(log, r"title screen reached", 90)
    time.sleep(10)
    d = Dbg(19870).connect(20)
    for down in (True, False):
        print(d.req({"cmd": "frontend_input", "action": "click", "x": x, "y": y, "down": down}), flush=True)
        time.sleep(0.2)
    time.sleep(1)
    for _ in range(int(os.environ.get("WHEEL", "0"))):   # scroll the page down
        d.req({"cmd": "frontend_input", "action": "wheel", "x": 600, "y": 250, "dy": -1})
        time.sleep(0.15)
    if os.environ.get("APPEND_WORD"):   # add a line to the word list before the second click
        with open(os.path.join(folder, "swear words.txt"), "a") as fh:
            fh.write(chr(10) + os.environ["APPEND_WORD"] + chr(10))
    if os.environ.get("CLICK2"):   # a second click, "x,y"
        x2, y2 = (int(v) for v in os.environ["CLICK2"].split(","))
        for down in (True, False):
            d.req({"cmd": "frontend_input", "action": "click", "x": x2, "y": y2, "down": down})
            time.sleep(0.2)
    time.sleep(2)
    subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                    "-ProcessId", str(p.pid), "-Out", os.path.join(out, "click.png")])
finally:
    cs.stop(p)
