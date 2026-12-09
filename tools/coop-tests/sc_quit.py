# VS3_AFTER scenario: pause-menu Options on the host, then the third QUITS from
# the pause menu (a clean leave). Screens shot at every step. Runs in vs3.py's scope.
q = int(os.environ.get("SC_QUIT", "2"))
marks = {i: len(cs.read(logs[i])) for i in range(len(NAMES))}


def both(tag, i):
    ds[i].shot(os.path.join(OUT, "%s-%s-A.png" % (tag, NAMES[i])), "A")
    ds[i].shot(os.path.join(OUT, "%s-%s-B.png" % (tag, NAMES[i])), "B")


time.sleep(15)
# Options on the host: open pause, Options, look, back out, resume.
ds[0].press(3)
time.sleep(3)
both("p1-pause", 0)
ds[0].tap(128, 84)                 # Options
time.sleep(3)
both("p2-options", 0)
ds[0].press(1)                     # B: back
time.sleep(3)
both("p3-back", 0)
ds[0].press(3)                     # Start: resume
time.sleep(3)
both("p4-resumed", 0)
# The quitter: pause, Quit, then whatever confirms it.
ds[q].press(3)
time.sleep(3)
ds[q].tap(128, 110)                # Quit
time.sleep(3)
both("q1-quit", q)
time.sleep(1)
print("after Quit: see q1-quit-%s-B.png; trying the confirm" % NAMES[q], flush=True)
for x, y in ((176, 176),):            # Yes (No is at 80,176)
    ds[q].tap(x, y)
    time.sleep(3)
    both("q2-confirm-%d-%d" % (x, y), q)
time.sleep(30)
for i in range(len(NAMES)):
    both("q3-after30", i)
KEYS = r"lb_vwh\]|lb_match\]|left|lost|dropped|silent|bye"
for i in range(len(NAMES)):
    new = cs.read(logs[i])[marks[i]:]
    lines = [ln for ln in new.splitlines() if re.search(KEYS, ln) and "datasets/s" not in ln]
    print("== %s (alive %s)" % (NAMES[i], procs[i].poll() is None), flush=True)
    for ln in lines[-8:]:
        print("   " + ln[:200], flush=True)
