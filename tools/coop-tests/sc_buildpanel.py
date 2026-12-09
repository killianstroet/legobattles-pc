# VS3_AFTER scenario: the HUD's build panel. Host: select the builder, ask for a
# Farm by blueprint (40000 + 13), check placement starts, place it beside the
# builder, then a window shot and the hash check.
time.sleep(5)
d = ds[0]
rd = lambda a, n: bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": n})["hex"])
r32 = lambda a: int.from_bytes(rd(a, 4), "little")
drive("host", ["tapent builder 0 0", "wait 30"])
time.sleep(4)
for i in range(len(NAMES)):
    subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                    "-ProcessId", str(procs[i].pid), "-Out", os.path.join(OUT, "build-%s.png" % NAMES[i])])
drive("host", ["quick 40013", "wait 40"])
time.sleep(5)
v = r32(0x02152034)
print("placement active:", rd(v + 0x78, 1)[0] if 0x02000000 <= v < 0x02400000 else "?", flush=True)
subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                "-ProcessId", str(procs[0].pid), "-Out", os.path.join(OUT, "build-place.png")])
before = len([u for u in ents("host", 0, logs[0]) if int(u[2]) == 13])
drive("host", ["tapent builder 60 10", "wait 60"])
time.sleep(10)
after = len([u for u in ents("host", 0, logs[0]) if int(u[2]) == 13])
print("farms before %d after %d" % (before, after), flush=True)
time.sleep(float(os.environ.get("SC_SECS", "30")))
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
