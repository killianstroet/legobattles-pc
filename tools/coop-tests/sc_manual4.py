# VS3_AFTER scenario: the owner plays the FOURTH copy (player 4) by hand; the other three stay
# idle (minimised). Ends when the fourth window is closed, sweep/rb/done.txt
# appears, or after SC_MINUTES (default 60). Then the logs are compared.
import ctypes
done = os.path.join(RB, "done.txt")
if os.path.exists(done):
    os.remove(done)
user32 = ctypes.windll.user32
WNDENUMPROC = ctypes.WINFUNCTYPE(ctypes.c_bool, ctypes.c_void_p, ctypes.c_void_p)


def windows_of(pid):
    out = []

    def cb(h, _):
        p = ctypes.c_ulong()
        user32.GetWindowThreadProcessId(h, ctypes.byref(p))
        if p.value == pid and user32.IsWindowVisible(h):
            out.append(h)
        return True
    user32.EnumWindows(WNDENUMPROC(cb), 0)
    return out


for i in range(0, len(procs) - 1):
    for h in windows_of(procs[i].pid):
        user32.ShowWindow(h, 6)            # SW_MINIMIZE
print("READY: the fourth window (pid %d) is yours; the other three are minimised" % procs[-1].pid, flush=True)
end = time.time() + 60 * float(os.environ.get("SC_MINUTES", "60"))
while time.time() < end and procs[-1].poll() is None and not os.path.exists(done):
    time.sleep(2)
print("manual play over (player 4 %s)" % ("closed" if procs[-1].poll() is not None else "running"), flush=True)
time.sleep(3)
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]),
          flush=True)
for i in range(len(NAMES)):
    t = cs.read(logs[i])
    for ln in t.splitlines():
        if "lb_coop_victory]" in ln or "lb_match] end" in ln:
            print("%s: %s" % (NAMES[i], ln[:260]), flush=True)
