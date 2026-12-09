# Story scenario (2026-12-09): the HUD's "Chop trees" (20701). Host: two
# Guardsmen spawned beside forest; the host selects one and presses Chop;
# 40 s later the GUEST selects the other and presses Chop. Forest cells
# (class 1) are counted on both PCs before and after, then the sync check.
time.sleep(6)
d = ds[0]


def rd(dd, a, n):
    return bytes.fromhex(dd.req({"cmd": "read_mem", "addr": a, "len": n})["hex"])


def r32(dd, a):
    return int.from_bytes(rd(dd, a, 4), "little")


def forest(dd):
    mp = r32(dd, 0x02156CB0)
    w, h = rd(dd, mp + 0x14, 2)
    A = rd(dd, r32(dd, mp + 0x2E8), w * h)
    return A, w, h


A, w, h = forest(d)
cls = lambda x, y: A[y * w + x] if 0 <= x < w and 0 <= y < h else 255
king = [u for u in ents("host", 0, logs[0]) if int(u[2]) == 0]
ke = int(king[0][0], 16)
cx, cy = (r32(d, ke + 0xEC) >> 12) // 24, (r32(d, ke + 0xF0) >> 12) // 16
best = None
for y in range(h):
    for x in range(w - 2):
        if cls(x, y) == 1 and cls(x + 1, y) in (0, 2) and cls(x + 2, y) in (0, 2):
            dd_ = abs(x - cx) + abs(y - cy)
            if best is None or dd_ < best[0]:
                best = (dd_, x, y)
_, tx, ty = best
before = [forest(dd)[0].count(1) for dd in ds]
print("forest edge %d,%d; forest cells host %d guest %d" % (tx, ty, before[0], before[1]), flush=True)
KEY = os.environ.get("CHOP_KEY")   # e.g. C: the host presses that key instead of the button request
drive("host", ["spawn 3 0 %d %d 2" % (tx + 1, ty), "wait 60", "camhold bp 3", "wait 30", "tapent bp 3 0 0", "wait 30", "sel"]
      + ([] if KEY else ["quick 20701", "wait 10"]))
if KEY:
    time.sleep(8)
    # (no "capture": it presses the left mouse button, a click on the field)
    print("key down:", d.req({"cmd": "frontend_input", "action": "key", "key": KEY, "down": True}), flush=True)
    time.sleep(0.15)
    print("key up:", d.req({"cmd": "frontend_input", "action": "key", "key": KEY, "down": False}), flush=True)
    # (no "release": it clicks the field, which is a real Move order)
if os.environ.get("CHOP_INTERRUPT"):   # the player's own move order must stop the unit
    time.sleep(20)
    drive("host", ["tapent bp 3 60 30", "wait 30"])
    time.sleep(20)
else:
    time.sleep(40)
drive("guest", ["owner 0", "camhold bp 3", "wait 30", "tapent bp 3 1 0 0", "wait 30", "sel", "quick 20701", "wait 10"])
time.sleep(50)
after = [forest(dd)[0].count(1) for dd in ds]
print("forest cells after: host %d guest %d (cleared %d / %d)" % (after[0], after[1], before[0] - after[0], before[1] - after[1]), flush=True)
subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                "-ProcessId", str(procs[0].pid), "-Out", os.path.join(OUT, "chop-host.png")])
ds[0].shot(os.path.join(OUT, "chop-native-B.png"), "B")
ds[0].shot(os.path.join(OUT, "chop-native-A.png"), "A")
ds[1].shot(os.path.join(OUT, "chop-guest-native-B.png"), "B")
time.sleep(10)
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
