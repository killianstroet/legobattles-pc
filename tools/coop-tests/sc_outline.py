# VS3_AFTER scenario (2026-12-09): the selection outline on redrawn sprites. The
# host has mods/files (sprites repacked with --fix-outline); the King, then a
# Builder, is selected and the host window shot each time; then the sync check.
time.sleep(8)
for k, ent in enumerate(("hero", "builder")):
    drive("host", ["tapent %s 0 0" % ent, "wait 30"])
    time.sleep(7)
    subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                    "-ProcessId", str(procs[0].pid), "-Out", os.path.join(OUT, "outline-%s.png" % ent)])
time.sleep(float(os.environ.get("SC_SECS", "20")))
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
