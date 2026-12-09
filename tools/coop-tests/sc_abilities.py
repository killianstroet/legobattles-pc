# VS3_AFTER scenario: the HUD's ability panel. Host: select the hero, shot, press
# its first ability by widget id (50000 + 680), read the command mode, shot,
# then the hash check.
time.sleep(5)
d = ds[0]
rd = lambda a, n: bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": n})["hex"])
r32 = lambda a: int.from_bytes(rd(a, 4), "little")
shot = lambda name, i=0: subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                "-ProcessId", str(procs[i].pid), "-Out", os.path.join(OUT, name)])
drive("host", ["tapent hero 0 0", "wait 30"])
time.sleep(4)
shot("abil-host.png")
print("mode before:", r32(0x02157594 + 0x1C), flush=True)
drive("host", ["quick 50680", "wait 40"])
time.sleep(5)
print("mode after:", r32(0x02157594 + 0x1C), flush=True)
shot("abil-pressed.png")
time.sleep(float(os.environ.get("SC_SECS", "30")))
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
