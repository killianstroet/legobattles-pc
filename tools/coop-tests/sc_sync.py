# VS3_AFTER scenario: let the match run SC_SECS (default 150) seconds, then
# compare every copy's checksum log with the host's. Runs in vs3.py's scope.
time.sleep(float(os.environ.get("SC_SECS", "150")))
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]),
          flush=True)
