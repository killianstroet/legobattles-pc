"""Tap from the title screen into Free Play vs one computer on The Pond
(2026-12-08; the route found by hand). Run against a copy started by
solo_session.py (debug port 19862), with LB_DEMO_RECORD=1 to record it.

    python nav_freeplay.py
"""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lbdbg import Dbg  # noqa: E402

d = Dbg(19862).connect(5)
steps = [
    (128, 96, 5),    # title: touch to start
    (127, 75, 2),    # profile
    (210, 175, 6),   # Use
    (85, 50, 5),     # Single Player
    (173, 84, 5),    # select Free Play
    (173, 84, 6),    # open Free Play
    (210, 172, 6),   # map (The Pond): Continue
    (210, 172, 6),   # rules: Continue
    (210, 172, 8),   # army: Continue
    (210, 172, 20),  # opponents: Start
]
for x, y, wait in steps:
    d.tap(x, y)
    time.sleep(wait)
print("route done", flush=True)
