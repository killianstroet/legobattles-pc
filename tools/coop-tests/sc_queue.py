# VS3_AFTER scenario: a Castle with two Builders queued through the panel, a
# window shot (queue + progress), the second cancelled (request 41), the queue
# count read before/after, then the hash check.
time.sleep(5)
d = ds[0]
rd = lambda a, n: bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": n})["hex"])
r32 = lambda a: int.from_bytes(rd(a, 4), "little")
castle = [u for u in ents("host", 0, logs[0]) if int(u[2]) == 10]
ce = int(castle[0][0], 16)
drive("host", ["camhold bp 10", "wait 30", "camhold off", "tapent bp 10 0 0", "wait 30", "sel", "quick 40002", "wait 40", "quick 40002", "wait 40", "quick 40002", "wait 20"])
time.sleep(6)
print("queue after three:", r32(ce + 0x204), flush=True)
raw = rd(ce + 0x1E0, 0x40)
print("castle +1E0..21F:", raw.hex(" "), flush=True)
print("castle +F4 %08X +F8 %08X" % (r32(ce + 0xF4), r32(ce + 0xF8)), flush=True)
for off in range(0x100, 0x240, 4):
    v = r32(ce + off)
    if 1 <= v <= 3:
        print("  small value at +%03X: %d" % (off, v), flush=True)
subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                "-ProcessId", str(procs[0].pid), "-Out", os.path.join(OUT, "queue-host.png")])
drive("host", ["quick 40", "wait 30"])
time.sleep(5)
print("queue after cancel:", r32(ce + 0x204), flush=True)
time.sleep(30)
print("builders now:", len([u for u in ents("host", 0, logs[0]) if int(u[2]) == 2]), flush=True)
time.sleep(float(os.environ.get("SC_SECS", "20")))
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
