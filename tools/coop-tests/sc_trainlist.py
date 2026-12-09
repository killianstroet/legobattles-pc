# VS3_AFTER probe: shots of the command icons / build costs (builder selected),
# then the Castle's lists (view +0xFC, +0x12C, +0x15C): widget, flags, art,
# payload and what the payload points at; closed, then opened with quick 2.
time.sleep(5)
d = ds[0]
rd = lambda a, n: bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": n})["hex"])
r32 = lambda a: int.from_bytes(rd(a, 4), "little")
r16 = lambda a: int.from_bytes(rd(a, 2), "little")
ok = lambda p: 0x02000000 <= p < 0x02400000
shot = lambda name: subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                "-ProcessId", str(procs[0].pid), "-Out", os.path.join(OUT, name)])


def dump(tag):
    v = r32(0x02157FAC)
    print(tag, "open", r32(v + 0x26C), flush=True)
    for off, cnt in ((0xFC, 20), (0x12C, 31), (0x15C, 20)):
        arr = r32(v + off)
        for i in range(cnt):
            e = r32(arr + 4 * i) if ok(arr) else 0
            if not ok(e):
                continue
            w, pay = r32(e), r32(e + 4)
            rec = r32(w + 4) if ok(w) else 0
            if not ok(rec) or rd(rec, 1)[0] & 2:
                continue
            extra = ""
            if ok(pay):
                extra = "pay +0 %08X +4 %04X +8 %08X" % (r32(pay), r16(pay + 4), r32(pay + 8))
                if ok(r32(pay + 8)):
                    extra += " [+8]+4 %04X cost %d" % (r16(r32(pay + 8) + 4), r16(r32(pay + 8) + 0x5E))
                if ok(r32(pay + 4)):
                    extra += " [+4]+4 %04X" % r16(r32(pay + 4) + 4)
            print("  %03X[%d] widget %d flags %02X art %04X %s" % (off, i, r16(rec + 2), rd(rec, 1)[0], r16(rec + 0x24), extra), flush=True)


drive("host", ["tapent builder 0 0", "wait 30"])
time.sleep(4)
shot("cost-host.png")
drive("host", ["quick 0", "wait 20", "tapent bp 10 0 0", "wait 30"])
time.sleep(4)
dump("castle closed")
drive("host", ["quick 2", "wait 30"])
time.sleep(4)
dump("castle open")
shot("castle-host.png")
