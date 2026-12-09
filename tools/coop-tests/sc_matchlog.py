# VS3_AFTER scenario (2026-12-08): "Send my match logs". The guest (setting on in
# its settings.json, LB_TEST_MATCHLOG_FILE = its harness log) quits from the
# pause menu; its match end line should be followed by "[lb_matchlog] sent".
time.sleep(15)
q = 1
ds[q].press(3)
time.sleep(3)
ds[q].tap(128, 110)                # Quit
time.sleep(3)
ds[q].tap(176, 176)                # Yes
time.sleep(25)
for i in range(len(NAMES)):
    lines = [ln for ln in cs.read(logs[i]).splitlines() if "lb_matchlog" in ln or "[lb_match] end" in ln]
    print("== %s" % NAMES[i], flush=True)
    for ln in lines[-4:]:
        print("   " + ln[:220], flush=True)
