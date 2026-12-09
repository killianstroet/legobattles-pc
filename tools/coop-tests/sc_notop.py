# VS3_AFTER scenario: the HUD with the Top Screen panel hidden (LB_NOTOP=1):
# builder selected on the host, then window shots of every copy and a sync check.
time.sleep(8)
drive("host", ["tapent builder 0 0", "wait 30"])
time.sleep(5)
for i in range(len(NAMES)):
    subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                    os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                    "-ProcessId", str(procs[i].pid), "-Out", os.path.join(OUT, "notop-%s.png" % NAMES[i])])
time.sleep(float(os.environ.get("SC_SECS", "20")))
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
