# VS3_AFTER scenario (2026-12-08): art replacements. The host has mods/files
# (new King, Builder, Knight, Castle, Barracks sprites), the guest not. Shots of
# both windows with the King selected, then the sync check.
time.sleep(8)
drive("host", ["tapent hero 0 0", "wait 30"])
drive("guest", ["owner 1", "tapent hero 0 0", "wait 30"])
time.sleep(6)
for i in range(len(NAMES)):
    subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                    "-ProcessId", str(procs[i].pid), "-Out", os.path.join(OUT, "art-%s.png" % NAMES[i])])
time.sleep(float(os.environ.get("SC_SECS", "30")))
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
