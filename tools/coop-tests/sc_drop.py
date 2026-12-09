# VS3_AFTER scenario: one copy disappears mid-match (process killed, no goodbye).
# SC_DROP=<index> (default 2 = third; 0 = the host). Runs inside vs3.py's scope:
# ds, procs, logs, NAMES, OUT, cs, time, os, re are available.
drop = int(os.environ.get("SC_DROP", "2"))
alive = [i for i in range(len(NAMES)) if i != drop]
marks = {i: len(cs.read(logs[i])) for i in range(len(NAMES))}
time.sleep(20)
print("killing %s (no goodbye)" % NAMES[drop], flush=True)
cs.stop(procs[drop])
t0 = time.time()
for tag, wait in (("drop10", 10), ("drop30", 20), ("drop60", 30)):
    time.sleep(wait)
    for i in alive:
        try:
            ds[i].shot(os.path.join(OUT, "%s-%s-A.png" % (tag, NAMES[i])), "A")
            ds[i].shot(os.path.join(OUT, "%s-%s-B.png" % (tag, NAMES[i])), "B")
        except Exception as e:  # noqa: BLE001
            print("%s: no shot (%s)" % (NAMES[i], e), flush=True)
    print("%s taken at +%.0f s" % (tag, time.time() - t0), flush=True)
KEYS = r"lb_vwh\]|lb_match\]|lb_coop_four\]|Error|error|abort|teardown|lost|dropped|silent|left"
for i in alive:
    new = cs.read(logs[i])[marks[i]:]
    lines = [ln for ln in new.splitlines() if re.search(KEYS, ln) and "datasets/s" not in ln]
    print("== %s (alive %s): %d lines" % (NAMES[i], procs[i].poll() is None, len(lines)), flush=True)
    for ln in lines[-14:]:
        print("   " + ln[:200], flush=True)
# Can each survivor get past the dialog and host again? Tap the dialog's Ok
# (bottom-screen centre) a few times, then try the Host route.
for i in alive:
    for _ in range(3):
        ds[i].tap(128, 176)
        time.sleep(2)
    ds[i].shot(os.path.join(OUT, "after-ok-%s-B.png" % NAMES[i]), "B")
    ds[i].shot(os.path.join(OUT, "after-ok-%s-A.png" % NAMES[i]), "A")
time.sleep(5)
for i in alive:
    print("%s still running: %s" % (NAMES[i], procs[i].poll() is None), flush=True)
