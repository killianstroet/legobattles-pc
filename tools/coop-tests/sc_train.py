# VS3_AFTER scenario: train a Builder (bp 2) at the Castle through the HUD's
# panel request (40000 + 2); count builders before/after, hash check.
time.sleep(5)
before = len([u for u in ents("host", 0, logs[0]) if int(u[2]) == 2])
drive("host", ["tapent bp 10 0 0", "wait 30", "quick 40002", "wait 40"])
time.sleep(40)
after = len([u for u in ents("host", 0, logs[0]) if int(u[2]) == 2])
print("builders before %d after %d" % (before, after), flush=True)
time.sleep(float(os.environ.get("SC_SECS", "20")))
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
