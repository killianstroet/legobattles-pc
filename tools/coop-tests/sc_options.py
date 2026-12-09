# VS3_AFTER scenario: pause-menu Options on the host, closed with the on-screen
# back arrow (bottom left), then Resume; the match keeps running and the logs are
# compared. Screens shot at every step. Runs in vs3.py's scope.
def both(tag, i):
    ds[i].shot(os.path.join(OUT, "%s-%s-A.png" % (tag, NAMES[i])), "A")
    ds[i].shot(os.path.join(OUT, "%s-%s-B.png" % (tag, NAMES[i])), "B")


time.sleep(15)
ds[0].press(3)                     # Start: pause
time.sleep(3)
both("o1-pause", 0)
ds[0].tap(128, 84)                 # Options
time.sleep(3)
both("o2-options", 0)
ds[0].tap(int(os.environ.get("SC_BACK_X", "20")), int(os.environ.get("SC_BACK_Y", "172")))   # back arrow
time.sleep(3)
both("o3-back", 0)
ds[0].tap(128, 57)                 # Resume (if the pause menu is back)
time.sleep(3)
both("o4-resume", 0)
time.sleep(60)
both("o5-later", 0)
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]),
          flush=True)
