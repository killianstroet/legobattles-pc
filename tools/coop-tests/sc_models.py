# VS3_AFTER scenario (2026-12-08): the redesigned 3D models. The host has
# mods/files/Models (new Transport Ship, Ballista, Catapult, Dragon), the guest
# not. On the host side a King ship (bp 9) is spawned on water by the shore and
# a Ballista (6), Catapult (7) and Dragon (bp 8, K_Gryphon) on the land beside
# it; both cameras held on the ship; shots of both windows; the sync check.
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
_, sx, sy, land = best
print("shore water %d,%d, land %s" % (sx, sy, land[:3]), flush=True)
drive("host", ["spawn 9 0 %d %d 1" % (sx, sy), "wait 40", "spawn 6 0 %d %d 1" % land[0], "wait 40",
               "spawn 7 0 %d %d 1" % land[1 % len(land)], "wait 40", "spawn 8 0 %d %d 1" % land[2 % len(land)], "wait 60",
               "camhold bp 9"])
time.sleep(14)
drive("guest", ["camhold bp 9"])
time.sleep(8)
for k in range(2):
    for i in range(len(NAMES)):
        subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                        os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                        "-ProcessId", str(procs[i].pid), "-Out", os.path.join(OUT, "models%d-%s.png" % (k, NAMES[i]))])
    time.sleep(6)
time.sleep(float(os.environ.get("SC_SECS", "30")))
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
