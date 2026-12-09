# VS3_AFTER scenario (2026-12-08): the real-time hitch log. 20 s into the match
# the host is frozen for 0.6 s (NtSuspendProcess); 40 s later every copy's
# [lb_hitch] lines and the sync check.
import ctypes
time.sleep(20)
k = ctypes.windll.kernel32; nt = ctypes.windll.ntdll
h = k.OpenProcess(0x0800, False, procs[0].pid)
nt.NtSuspendProcess(h); time.sleep(0.6); nt.NtResumeProcess(h); k.CloseHandle(h)
time.sleep(40)
for i in range(len(NAMES)):
    print("== %s" % NAMES[i], [ln.strip() for ln in cs.read(logs[i]).splitlines() if "lb_hitch" in ln], flush=True)
for i in range(1, len(NAMES)):
    r = subprocess.run([sys.executable, cs.HASHCMP, logs[0], logs[i]], capture_output=True, text=True)
    print("host vs %s: %s" % (NAMES[i], r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]), flush=True)
