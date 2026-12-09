# VS3_AFTER scenario (2026-12-08): player 4's bridges in play. Four copies on
# River Crossing (VS3_MAP_RIGHT=3, mp04; Sol batch 37: bridge sites V(30,44),
# V(64,44), H(45,29), H(45,66)). The fourth copy (owner 3) spawns a bridge at
# each site (BridgeSmall/Medium/Large H/V are blueprints 121..126; the size the
# site takes is tried small to large); its bridges are counted on every copy,
# all four windows are shot with the camera on a bridge, then the sync check.
time.sleep(6)
SITES = [("V", 30, 44), ("V", 64, 44), ("H", 45, 29), ("H", 45, 66)]
BPS = {"H": (121, 123, 125), "V": (122, 124, 126)}


def bridges(who, owner, log):
    return [u for u in ents(who, owner, log) if 121 <= int(u[2]) <= 126]


four = NAMES.index("fourth")
for kind, x, y in SITES:
    for bp in BPS[kind]:
        before = len(bridges("fourth", 3, logs[four]))
        drive("fourth", ["spawn %d 3 %d %d 1" % (bp, x, y), "wait 40"])
        time.sleep(6)
        t = cs.read(logs[four])
        said = re.findall(r"\[lb_drive\] spawn[^\n]*", t)
        now = bridges("fourth", 3, logs[four])
        print("site %s(%d,%d) bp %d: bridges %d -> %d; %s" % (kind, x, y, bp, before, len(now),
              said[-1] if said else "-"), flush=True)
        if len(now) > before:
            break
seen = {}
for i, n in enumerate(NAMES):
    seen[n] = len(bridges(n, 3, logs[i]))
print("player 4 bridges seen per copy:", seen, flush=True)
for n in NAMES:
    drive(n, ["camhold bp 122", "wait 10"])
time.sleep(10)
for n in NAMES:
    drive(n, ["camhold bp 121", "wait 10"])
time.sleep(6)
for k in range(2):
    for i in range(len(NAMES)):
        subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                        os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                        "-ProcessId", str(procs[i].pid), "-Out", os.path.join(OUT, "bridge4-%d-%s.png" % (k, NAMES[i]))])
    if k == 0:
        for n in NAMES:
            drive(n, ["camhold bp 122", "wait 10"])
        time.sleep(8)
time.sleep(float(os.environ.get("SC_SECS", "30")))
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
