# Story scenario (2026-12-09): builders repair damaged buildings by themselves.
# The guest has LB_TEST_AUTO_REPAIR (auto-repair on); ck2_3 ("Defend the
# Castle") brings enemies to the base. Every 20 s: the host's view of team 0's
# damaged finished buildings (hp / blueprint max) and its builders' orders.
time.sleep(6)
d = ds[0]


def rd(a, n):
    return bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": n})["hex"])


def r32(a):
    return int.from_bytes(rd(a, 4), "little")


def ram(p):
    return 0x02000000 <= p < 0x02400000


def rtti(o):
    if not ram(o) or not ram(r32(o)):
        return "-"
    ti = r32(r32(o) - 4)
    if not ram(ti):
        return "?"
    return rd(r32(ti + 4), 60).split(b"\0")[0].decode("latin-1").replace("N7Battles3Sim", "")


NATIVE = os.environ.get("NATIVE_REPAIR")   # the host also repairs the farm by hand at 25 s
for k in range(12):
    if NATIVE and k == 1:
        time.sleep(5)
        for u in ents("host", 0, logs[0]):
            e = int(u[0], 16)
            cat = int(u[3])
            bp = r32(r32(e + 0x160) + 8) if ram(r32(e + 0x160)) else 0
            mx = (r32(bp + 0x60) >> 16) & 0xFFFF if ram(bp) else 0
            if 7 <= cat <= 19 and rd(e + 0x22E, 1)[0] == 100 and (r32(e + 0x1A0) & 0xFFFF) < mx:
                slot = int(u[1], 16) >> 8
                print("host repairs building %s (slot %d) by hand" % (u[1], slot), flush=True)
                drive("host", ["tapent builder 0 0", "wait 30", "tapent slot %d 0 0" % slot, "wait 30"])
                break
    us = ents("host", 0, logs[0])
    hurt, builders = [], []
    for u in us:
        e = int(u[0], 16)
        cat = int(u[3])
        bp = r32(r32(e + 0x160) + 8) if ram(r32(e + 0x160)) else 0
        hp = r32(e + 0x1A0) & 0xFFFF
        mx = (r32(bp + 0x60) >> 16) & 0xFFFF if ram(bp) else 0
        if 7 <= cat <= 19 and rd(e + 0x22E, 1)[0] == 100 and hp < mx:
            hurt.append("%s:%d/%d" % (u[1], hp, mx))
        if cat == 1:
            builders.append("%s %s" % (u[1], rtti(r32(e + 0xF4))))
    print("t+%3ds damaged: %s | builders: %s" % (20 * k, ", ".join(hurt) or "none", "; ".join(builders)), flush=True)
    time.sleep(20)
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
