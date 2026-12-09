# VS3_AFTER scenario: the host crashes mid-match, the others go back to the main
# menu, the guest hosts a new lobby, the third and fourth join, and that match
# starts and runs. Runs inside vs3.py's scope.
exec(compile(open(os.path.join(os.path.dirname(os.environ["VS3_AFTER"]), "sc_drop.py")).read(), "sc_drop.py", "exec"))
rest = [1, 2, 3][:len(NAMES) - 1]
for i in rest:
    ds[i].tap(36, 176)                      # Main Menu
    time.sleep(6)
    ds[i].shot(os.path.join(OUT, "menu-%s-B.png" % NAMES[i]), "B")
starts = {i: cs.read(logs[i]).count("[lb_coop_hash] v2") for i in rest}
host = rest[0]
cs.taps(ds[host], cs.HOST)
for i in rest[1:]:
    cs.taps(ds[i], cs.JOIN)
    for _ in range(6):
        ds[i].tap(80, 47)
        time.sleep(8)
        if re.search(r"client: AID \d+, sharing", cs.read(logs[i])[-20000:]):
            break
    time.sleep(4)
for i in rest:
    ds[i].shot(os.path.join(OUT, "relobby-%s-B.png" % NAMES[i]), "B")
for i in rest[1:]:
    ds[i].tap(196, 175)                     # Ready
    time.sleep(3)
ok = False
for _ in range(6):
    ds[host].tap(212, 175)                  # Start / Continue
    time.sleep(6)
    for i in rest[1:]:
        ds[i].tap(212, 175)
        time.sleep(2)
    if all(cs.read(logs[i]).count("[lb_coop_hash] v2") > starts[i] for i in rest):
        ok = True
        break
print("rematch with %s hosting: %s" % (NAMES[host], "STARTED on all" if ok else "did not start"), flush=True)
for i in rest:
    ds[i].shot(os.path.join(OUT, "rematch-%s-B.png" % NAMES[i]), "B")
if ok:
    time.sleep(60)
    marks2 = {}
    for i in rest[1:]:
        r = subprocess.run([sys.executable, cs.HASHCMP, logs[host], logs[i]], capture_output=True, text=True)
        print("rematch %s vs %s: %s" % (NAMES[host], NAMES[i],
              r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr.strip()[-200:]), flush=True)
