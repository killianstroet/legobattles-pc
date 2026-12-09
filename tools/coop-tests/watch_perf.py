"""Watch a running test copy's performance (2026-12-08).
Every STEP seconds for MINUTES: frame timing from the debug server's
frontend_stats (difference over the step) and the newest [lb_passes] /
[lb_cpu] governor / [lb_polypeak] lines of its log.

    python watch_perf.py <debug port> <log path> [minutes=10] [step=60]
"""
import re
import sys
import time

sys.path.insert(0, __import__("os").path.dirname(__import__("os").path.abspath(__file__)))
from lbdbg import Dbg  # noqa: E402

port, log = int(sys.argv[1]), sys.argv[2]
minutes = float(sys.argv[3]) if len(sys.argv) > 3 else 10.0
step = float(sys.argv[4]) if len(sys.argv) > 4 else 60.0
d = Dbg(port).connect(5)


def last(pattern, text):
    m = re.findall(pattern, text)
    return m[-1] if m else "-"


a = d.req({"cmd": "frontend_stats"})
t_end = time.time() + 60 * minutes
k = 0
while time.time() < t_end:
    time.sleep(step)
    k += 1
    b = d.req({"cmd": "frontend_stats"})
    fr = max(b["frames"] - a["frames"], 1)
    hz = float(b["freq"])
    wall = (b["now_ticks"] - a["now_ticks"]) / hz
    ms = lambda key: 1000.0 * (b[key] - a[key]) / hz / fr
    text = open(log, encoding="utf-8", errors="replace").read()
    print("min %4.1f: %.1f fps, emu %.2f ms, present %.2f ms (adaptive %.2f upload %.2f), "
          "work>25ms %d >33ms %d >50ms %d | %s | %s | %s"
          % (k * step / 60.0, fr / wall, ms("emu_ticks"), ms("present_ticks"), ms("adaptive_ticks"),
             ms("upload_ticks"), b["work_over_25ms"] - a["work_over_25ms"],
             b["work_over_33ms"] - a["work_over_33ms"], b["work_over_50ms"] - a["work_over_50ms"],
             last(r"\[lb_passes\] ([^\n]*)", text), last(r"\[lb_cpu\] governor: ([^\n]*)", text),
             last(r"\[lb_polypeak\] ([^\n]*)", text)), flush=True)
    a = b
