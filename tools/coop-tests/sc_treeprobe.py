# VS3_AFTER probe (2026-12-09): what order does a unit get when it is sent at a
# tree? Host: the terrain class grid around the King is printed; the King is
# selected and the nearest cell of each non-walkable, non-water class is tapped
# (screen offset from the King: 24x16 world pixels a cell); after each tap the
# King's active command (+0xF4) is named from its vtable's RTTI.
time.sleep(6)
d = ds[0]


def rd(a, n):
    return bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": n})["hex"])


def r32(a):
    return int.from_bytes(rd(a, 4), "little")


def ram(p):
    return 0x02000000 <= p < 0x02400000


def cstr(a, n=80):
    b = rd(a, n)
    return b.split(b"\0")[0].decode("latin-1")


def rtti(obj):
    if not ram(obj):
        return "none"
    vt = r32(obj)
    if not ram(vt):
        return "vt %08X" % vt
    ti = r32(vt - 4)
    if not ram(ti):
        return "vt %08X" % vt
    return "%s (vt %08X)" % (cstr(r32(ti + 4)), vt)


mp = r32(0x02156CB0)
w, h = rd(mp + 0x14, 2)
A = rd(r32(mp + 0x2E8), w * h)
cls = lambda x, y: A[y * w + x] if 0 <= x < w and 0 <= y < h else 255
king = [u for u in ents("host", 0, logs[0]) if int(u[2]) == 0]
ke = int(king[0][0], 16)
kx, ky = r32(ke + 0xEC) >> 12, r32(ke + 0xF0) >> 12
cx, cy = kx // 24, ky // 16
print("map %dx%d, King %08X at world %d,%d cell %d,%d" % (w, h, ke, kx, ky, cx, cy), flush=True)
for y in range(cy - 8, cy + 9):
    print("  " + "".join("%X" % cls(x, y) if cls(x, y) < 16 else "#" for x in range(cx - 14, cx + 15)), flush=True)
# a tree cell (class 1) with walkable ground to its right, nearest the King
best = None
for y in range(h):
    for x in range(w - 1):
        if cls(x, y) == 1 and cls(x + 1, y) in (0, 2):
            dd = abs(x - cx) + abs(y - cy)
            if best is None or dd < best[0]:
                best = (dd, x, y)
_, tx, ty = best
print("tree cell %d,%d; guardsman spawned at %d,%d" % (tx, ty, tx + 1, ty), flush=True)
UBP = int(os.environ.get("TREE_BP", "3"))
drive("host", ["spawn %d 0 %d %d 1" % (UBP, tx + 1, ty), "wait 40", "camhold bp %d" % UBP, "wait 30"])
time.sleep(8)
g = [u for u in ents("host", 0, logs[0]) if int(u[2]) == UBP]
ge = int(g[0][0], 16)
gx, gy = r32(ge + 0xEC) >> 12, r32(ge + 0xF0) >> 12
print("guardsman %08X world %d,%d command %s" % (ge, gx, gy, rtti(r32(ge + 0xF4))), flush=True)
def near_objects(px, py, rad=40):
    pool = r32(0x02155028)
    arr, cnt = r32(pool + 8), r32(pool + 0xC)
    out = []
    for i in range(min(cnt, 4096)):
        e = r32(arr + 4 * i)
        if not ram(e):
            continue
        ex, ey = r32(e + 0xEC) >> 12, r32(e + 0xF0) >> 12
        if abs(ex - px) > rad or abs(ey - py) > rad:
            continue
        o = r32(e + 0x160)
        bp = r32(o + 8) if ram(o) else 0
        bpid = (r32(bp + 4) & 0xFFFF) if ram(bp) else -1
        cat = rd(bp + 0x5C, 1)[0] if ram(bp) else -1
        out.append("%08X live %d owner %d bp %d cat %d at %d,%d hp %d %s" % (
            e, rd(e + 0x227, 1)[0], rd(e + 0xE4, 1)[0], bpid, cat, ex, ey, r32(e + 0x1A0) & 0xFFFF, rtti(e).split(" (")[0]))
    return out


def probe(sel, ent, label, dx, dy, attack=False):
    drive("host", ["camhold off", "tapent %s 0 0" % sel, "wait 30"] + (["sel", "quick 20619", "wait 30", "sel"] if attack else [])
          + ["tapent %s %d %d" % (sel, dx, dy), "wait 30"])
    time.sleep(1)
    subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                    "-ProcessId", str(procs[0].pid), "-Out", os.path.join(OUT, "tree-%s.png" % label.split()[0 if not attack else 1].lower())])
    time.sleep(1)
    def gate():
        bs = r32(0x02158184 + 0x0C)   # the gate bitset's pointer (Sol batch 45: [02158184+0x0C])
        return (rd(bs + 3, 1)[0] >> 7) & 1 if ram(bs) else -1
    for t in range(20):
        print("  t+%ds gate1F %d pos %d,%d active(+F4) %s pending(+F8) %s cell %d,%d class %X" % (
            t, gate(), r32(ent + 0xEC) >> 12, r32(ent + 0xF0) >> 12, rtti(r32(ent + 0xF4)).split(" (")[0].replace("N7Battles3Sim", ""),
            rtti(r32(ent + 0xF8)).split(" (")[0].replace("N7Battles3Sim", ""), tx, ty,
            rd(r32(mp + 0x2E8) + ty * w + tx, 1)[0]) + " | cell %d,%d class %X" % (tx + 1, ty, rd(r32(mp + 0x2E8) + ty * w + tx + 1, 1)[0]), flush=True)
        time.sleep(1)
    for t in range(0):
        objs = []
        for off in range(0xE0, 0x180, 4):
            v = r32(ent + off)
            if ram(v) and ram(r32(v)) and ram(r32(r32(v) - 4)):
                nm = rtti(v)
                if "Command" in nm or "Action" in nm:
                    objs.append("+%X %s" % (off, nm.split(" (")[0].replace("N7Battles3Sim", "")))
        print("%s +%ds: pos %d,%d; order(+F8) %s; %s" % (label, 3 * t, r32(ent + 0xEC) >> 12, r32(ent + 0xF0) >> 12,
              rtti(r32(ent + 0xF8)), "; ".join(objs)), flush=True)
        time.sleep(3)


tx -= 1
print("objects within 40 px of tree cell %d,%d:" % (tx, ty), flush=True)
for line in near_objects(tx * 24 + 12, ty * 16 + 8):
    print("   ", line, flush=True)
probe("bp %d" % UBP, ge, "guardsman ATTACK -> tree %d,%d" % (tx, ty), tx * 24 + 12 - gx, ty * 16 + 8 - gy, attack=True)
# control afterwards: the guardsman sent onto open ground two cells right
pass
gx, gy = r32(ge + 0xEC) >> 12, r32(ge + 0xF0) >> 12

print("tree cell %d,%d class now %X" % (tx, ty, cls(tx, ty)), flush=True)
A = rd(r32(mp + 0x2E8), w * h)
print("re-read: tree cell %d,%d class now %X" % (tx, ty, cls(tx, ty)), flush=True)
for k in range(4):
    time.sleep(15)
    subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                    "-ProcessId", str(procs[0].pid), "-Out", os.path.join(OUT, "tree-later%d.png" % k)])
A = rd(r32(mp + 0x2E8), w * h)
print("after 20 s: cell %d,%d class %X" % (tx, ty, cls(tx, ty)), flush=True)
time.sleep(10)
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
