# VS3_AFTER scenario: capture the host's window every 8 s while LB_TEST_ZOOM
# steps the magnification (fog squares check, 2026-12-07). Runs in vs3.py's scope.
WS = os.environ.get("WINSHOT", "winshot.ps1")   # scripts/winshot.ps1 (window capture by process id)
for n in range(int(os.environ.get("SC_N", "16"))):
    time.sleep(8)
    out = os.path.join(OUT, "fog-%02d.png" % n)
    r = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", WS,
                        str(procs[0].pid), out], capture_output=True, text=True)
    print("shot %d %s" % (n, (r.stdout + r.stderr).strip()[-160:]), flush=True)
