import os, sys, time, hashlib, subprocess, glob
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__))))
import coop_sweep as cs
folder = os.path.join(cs.SWEEP, "rb", "fourth")
h = lambda p: hashlib.sha256(open(p, "rb").read()).hexdigest()[:16] if os.path.exists(p) else None
for f in ("LegoBattles.old.exe", "LegoBattles.new.exe"):
    if os.path.exists(os.path.join(folder, f)): os.remove(os.path.join(folder, f))
import shutil
shutil.copyfile(os.path.join(cs.SWEEP, "upd-b9.exe"), os.path.join(folder, "LegoBattles.exe"))
print("before:", h(os.path.join(folder, "LegoBattles.exe")), "(b9 %s, b10 %s)" % (h(os.path.join(cs.SWEEP, "upd-b9.exe")), h(os.path.join(cs.SWEEP, "upd-b10.exe"))), flush=True)
log = os.path.join(cs.SWEEP, "rb", "upd-first.log")
t0 = time.time()
p = cs.launch(folder, 19863, log, {"LB_COOP_LOBBY": "1", "LB_UPDATE_CHANNEL": "test", "LB_TEST_UPDATE_AUTO": "1"})
for _ in range(120):
    time.sleep(2)
    if p.poll() is not None:
        break
print("first copy exited:", p.poll() is not None, "after %.0f s" % (time.time() - t0), flush=True)
print("first log:", [l.strip() for l in open(log, errors="replace") if "lb_update" in l], flush=True)
time.sleep(25)
print("after: exe", h(os.path.join(folder, "LegoBattles.exe")), "old", h(os.path.join(folder, "LegoBattles.old.exe")),
      "new left", os.path.exists(os.path.join(folder, "LegoBattles.new.exe")), flush=True)
logs = sorted(glob.glob(os.path.join(folder, "logs", "session-*.log")), key=os.path.getmtime)
if logs and os.path.getmtime(logs[-1]) > t0:
    print("second log", os.path.basename(logs[-1]), [l.strip() for l in open(logs[-1], errors="replace") if "lb_update" in l or "ROM attached" in l], flush=True)
r = subprocess.run(["powershell", "-NoProfile", "-Command",
    "Get-Process LegoBattles -ErrorAction SilentlyContinue | Where-Object { $_.Path -like '*sweep\\rb\\fourth\\*' } | ForEach-Object { $_.Id; Stop-Process -Id $_.Id -Force }"],
    capture_output=True, text=True)
print("second copy running and stopped:", r.stdout.split(), flush=True)
