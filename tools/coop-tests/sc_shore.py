# VS3_AFTER scenario (2026-12-08, the HUD work): sail to the nearest shore, then
# unload. On the host: a King transport ship (bp 9) is spawned on water by the
# shore with two Guardsmen (bp 3) beside it; they board (Load 620, then a tap on
# the ship); the ship is moved out to open water; then U's request (20700) with
# the ship selected. Its passengers must end up ashore, and the copies in sync.
# Also: a main-window minimap click (30000 + y*96 + x) and HUD window shots.
time.sleep(6)
d = ds[0]


def rd(a, n):
    return bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": n})["hex"])


def r32(a):
    return int.from_bytes(rd(a, 4), "little")


mp = r32(0x02156CB0)
w, h = rd(mp + 0x14, 2)
A = rd(r32(mp + 0x2E8), w * h)
cls = lambda x, y: A[y * w + x] if 0 <= x < w and 0 <= y < h else 5
own = [u for u in ents("host", 0, logs[0])]
cx, cy = 0, 0
if own:
    e = int(own[0][0], 16)
    cx, cy = (r32(e + 0xEC) >> 12) // 24, (r32(e + 0xF0) >> 12) // 16
print("map %dx%d, host unit at %d,%d" % (w, h, cx, cy), flush=True)


def walk(c):
    return c in (0, 2)


best = None
for y in range(2, h - 2):
    for x in range(2, w - 2):
        if cls(x, y) != 3:
            continue
        land = [(x + dx, y + dy) for dx in (-1, 0, 1) for dy in (-1, 0, 1) if walk(cls(x + dx, y + dy))]
        if len(land) < 3:
            continue
        dd = abs(x - cx) + abs(y - cy)
        if best is None or dd < best[0]:
            best = (dd, x, y, land)
_, sx, sy, land = best
print("shore water %d,%d, land %s" % (sx, sy, land[:3]), flush=True)
# open water: the water tile farthest from walkable ground (within 6).
far = None
for y in range(h):
    for x in range(w):
        if cls(x, y) != 3:
            continue
        dmin = 99
        for dx in range(-6, 7):
            for dy in range(-6, 7):
                if walk(cls(x + dx, y + dy)):
                    dmin = min(dmin, max(abs(dx), abs(dy)))
        if far is None or dmin > far[0] or (dmin == far[0] and abs(x - sx) + abs(y - sy) < abs(far[1] - sx) + abs(far[2] - sy)):
            far = (dmin, x, y)
print("open water", far, flush=True)
lx, ly = land[0]
drive("host", ["spawn 9 0 %d %d 1" % (sx, sy), "wait 60", "spawn 3 0 %d %d 2" % (lx, ly), "wait 90"])
time.sleep(10)


def mine(bp):
    return [u for u in ents("host", 0, logs[0]) if int(u[2]) == bp]


ship = mine(9)
guards = mine(3)
print("ship", ship, "guards", len(guards), flush=True)
if ship and guards:
    se = int(ship[0][0], 16)
    drive("host", ["camhold bp 9", "wait 30", "tapent bp 3 0 0", "wait 20", "quick 20620", "wait 20",
                   "tapent bp 9 0 0", "wait 300"])
    time.sleep(16)
    print("aboard after load:", r32(se + 0x104), flush=True)
    slot = int(ship[0][1], 16) >> 8
    drive("host", ["move %d %d %d" % (far[1], far[2], slot), "wait 600"])
    time.sleep(25)
    print("ship now at", (r32(se + 0xEC) >> 12) // 24, (r32(se + 0xF0) >> 12) // 16, "aboard", r32(se + 0x104), flush=True)
    drive("host", ["camhold bp 9", "wait 20", "tapent bp 9 0 0", "wait 20", "sel", "quick 20700", "wait 30"])
    time.sleep(45)
    print("after U: ship at", (r32(se + 0xEC) >> 12) // 24, (r32(se + 0xF0) >> 12) // 16, "aboard", r32(se + 0x104),
          flush=True)
    for i in range(len(NAMES)):
        subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                        os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                        "-ProcessId", str(procs[i].pid), "-Out", os.path.join(OUT, "shore-%s.png" % NAMES[i])])
# The main-window minimap: a click at its centre.
drive("host", ["camhold off", "quick %d" % (30000 + 48 * 96 + 48), "wait 30"])
time.sleep(5)
time.sleep(float(os.environ.get("SC_SECS", "20")))
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]),
          flush=True)
