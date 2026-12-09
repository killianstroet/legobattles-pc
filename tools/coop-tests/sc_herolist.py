# VS3_AFTER probe: the hero's (yellow) list, view +0xFC (20 entries): widget id,
# record flags, art ids (+0x24/+0x26), payload, closed and open.
time.sleep(5)
d = ds[0]
rd = lambda a, n: bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": n})["hex"])
r32 = lambda a: int.from_bytes(rd(a, 4), "little")
r16 = lambda a: int.from_bytes(rd(a, 2), "little")
ok = lambda p: 0x02000000 <= p < 0x02400000


def dump(tag):
    v = r32(0x02157FAC)
    print(tag, "open", r32(v + 0x26C), flush=True)
    arr = r32(v + 0x12C)
    for i in range(31):
        e = r32(arr + 4 * i) if ok(arr) else 0
        if not ok(e):
            continue
        w, pay = r32(e), r32(e + 4)
        rec = r32(w + 4) if ok(w) else 0
        if not ok(rec):
            continue
        print("  [%d] widget %d flags %02X art %04X aux %04X pay %08X e+8 %08X" % (
            i, r16(rec + 2), rd(rec, 1)[0], r16(rec + 0x24), r16(rec + 0x26), pay, r32(e + 8)), flush=True)


drive("host", ["tapent hero 0 0", "wait 30"])
time.sleep(4)
dump("closed")
drive("host", ["quick 2", "wait 30"])
time.sleep(4)
dump("open")
