# VS3_AFTER probe: the builder's build list entries (view +0x15C / +0x18C:
# widget, payload), closed and open.
time.sleep(5)
d = ds[0]
rd = lambda a, n: bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": n})["hex"])
r32 = lambda a: int.from_bytes(rd(a, 4), "little")
r16 = lambda a: int.from_bytes(rd(a, 2), "little")
ok = lambda p: 0x02000000 <= p < 0x02400000


def dump(tag):
    v = r32(0x02157FAC)
    print(tag, "view %08X open %d" % (v, r32(v + 0x26C)), flush=True)
    for off, cnt in ((0x12C, 31), (0x15C, 20), (0x18C, 20)):
        arr = r32(v + off)
        if not ok(arr):
            continue
        for i in range(cnt):
            e = r32(arr + 4 * i)
            if not ok(e):
                continue
            w, pay = r32(e), r32(e + 4)
            rec = r32(w + 4) if ok(w) else 0
            wid = r16(rec + 2) if ok(rec) else -1
            fl = rd(rec, 1)[0] if ok(rec) else -1
            grp = r32(rec + 0x14) if ok(rec) else 0
            gh = rd(grp + 1, 1)[0] if ok(grp) else -1
            info = ""
            if ok(pay):
                info = "pay vt %08X +4 %04X +8 %08X" % (r32(pay), r16(pay + 4), r32(pay + 8))
                p8 = r32(pay + 8)
                if ok(p8):
                    info += " [+8]+4 %04X" % r16(p8 + 4)
            elif pay:
                info = "pay %08X" % pay
            print("  %03X[%d] widget %d flags %02X grphid %d %s" % (off, i, wid, fl, gh, info), flush=True)


drive("host", ["tapent builder 0 0", "wait 30"])
time.sleep(4)
dump("closed")
drive("host", ["quick 2", "wait 30"])
time.sleep(4)
dump("open")
