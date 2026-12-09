"""Unattended co-op sync check of the story missions (ROADMAP step 6).

For each mission: start a host and a guest copy of the game on this PC
(sweep/host, sweep/guest), tap through Multiplayer -> Host / Join on their
loopback debug ports, start the mission as a co-op story (LB_COOP_STORY on
the host), let it run with no input, then compare the two checksum logs
with hashcmp.py. Nobody plays; the story's own scripts and AIs run.

    python scripts/coop_sweep.py [--minutes 3] [--only 19,55] [--skip-done]

Results: sweep/results.tsv (one row per mission) and sweep/runs/ovNNN/.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from lbdbg import Dbg  # noqa: E402

# The project folder (the one holding sweep/): LB_PROJECT, else three levels
# above this file (<project>/port/tools/coop-tests).
ROOT = os.environ.get("LB_PROJECT") or os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
SWEEP = os.path.join(ROOT, "sweep")
HASHCMP = os.path.join(os.path.dirname(os.path.abspath(__file__)), "hashcmp.py")
SOLO = {47, 50, 61}
NAMES = {}
HOST_PORT, GUEST_PORT = 19850, 19851


def game_args(folder, port):
    rom = [f for f in os.listdir(os.path.join(folder, "rom")) if f.endswith(".nds")][0]
    return [os.path.join(folder, "LegoBattles.exe"), "dummy", "4000000000",
            "--rom", os.path.join(folder, "rom", rom), "--config", "game.toml",
            "--boot", "direct", "--save-path", os.path.join("saves", "LEGO Battles.sav"),
            "--interactive", "--generated-firmware", "--network", "off",
            "--local-wireless", "on", "--freebios", "--rtc-host", "--port", str(port)]


def launch(folder, port, log, extra_env):
    env = dict(os.environ)
    for k in ("LB_COOP_STORY", "LB_MP_LISTEN", "LB_MP_PEER", "LB_TEST_COOP_WIN"):
        env.pop(k, None)
    env.update({"LB_COOP_LOBBY": "0", "LB_SKIP_INTRO": "1"})
    env.setdefault("LB_COOP_SYNCHASH", "30")
    env.update(extra_env)
    fh = open(log, "wb")
    p = subprocess.Popen(game_args(folder, port), cwd=folder, env=env, stderr=fh,
                         stdout=subprocess.DEVNULL)
    p._log_fh = fh
    return p


def stop(p):
    if p and p.poll() is None:
        p.kill()
        try:
            p.wait(15)
        except subprocess.TimeoutExpired:
            pass
    if p:
        p._log_fh.close()


def read(log):
    try:
        with open(log, encoding="utf-8", errors="replace") as fh:
            return fh.read()
    except OSError:
        return ""


def wait_for(log, pattern, timeout):
    end = time.time() + timeout
    rx = re.compile(pattern)
    while time.time() < end:
        m = rx.search(read(log))
        if m:
            return m
        time.sleep(0.5)
    return None


def taps(d, seq):
    for x, y, wait in seq:
        d.tap(x, y)
        time.sleep(wait)


# Touch-screen coordinates (256x192), mapped 2026-11-23 on this build.
TO_MENU = [(128, 96, 4), (128, 73, 1), (208, 175, 4)]          # title, profile, Use
HOST = [(170, 55, 3), (170, 55, 3), (82, 90, 4),                # Multiplayer, Host
        (212, 175, 4), (212, 175, 5)]                            # map Continue, rules Continue
JOIN = [(170, 55, 3), (170, 55, 3), (180, 90, 3), (180, 90, 6)]  # Multiplayer, Join


def run_mission(ov, minutes, outdir):
    os.makedirs(outdir, exist_ok=True)
    for r in ("host", "guest"):
        shutil.copyfile(os.path.join(SWEEP, "save-master.sav"),
                        os.path.join(SWEEP, r, "saves", "LEGO Battles.sav"))
    hlog, glog = os.path.join(outdir, "host.log"), os.path.join(outdir, "guest.log")
    host = guest = None
    note = ""
    try:
        host = launch(os.path.join(SWEEP, "host"), HOST_PORT, hlog,
                      {"LB_MP_LISTEN": "1", "LB_COOP_STORY": str(ov)})
        m = wait_for(hlog, r"LB_MP_LISTEN: listening on UDP (\d+)", 60)
        if not m:
            return "no-listen", ""
        udp = m.group(1)
        guest = launch(os.path.join(SWEEP, "guest"), GUEST_PORT, glog,
                       {"LB_MP_PEER": "127.0.0.1:" + udp, "LB_TEST_COOP_UNLOCKALL": "1"})
        if not (wait_for(hlog, r"title screen reached", 90) and
                wait_for(glog, r"title screen reached", 90)):
            return "no-title", ""
        time.sleep(2)
        hd, gd = Dbg(HOST_PORT).connect(20), Dbg(GUEST_PORT).connect(20)
        taps(hd, TO_MENU + HOST)
        taps(gd, TO_MENU + JOIN)
        joined = False
        for _ in range(6):
            gd.tap(80, 47)                       # the first lobby in the list
            if wait_for(hlog, r"the guest confirmed story overlay %d " % ov, 8):
                joined = True
                break
        if not joined:
            hd.shot(os.path.join(outdir, "fail-hostB.png"), "B")
            gd.shot(os.path.join(outdir, "fail-guestB.png"), "B")
            return "no-join", ""
        time.sleep(2)
        gd.tap(196, 175)                         # Ready
        time.sleep(3)
        started = False
        for _ in range(8):
            hd.tap(212, 175)                     # Start (Continue)
            if wait_for(hlog, r"\[lb_coop_hash\] v2", 20):
                started = True
                break
        if not started:
            hd.shot(os.path.join(outdir, "fail-hostB.png"), "B")
            gd.shot(os.path.join(outdir, "fail-guestB.png"), "B")
            return "no-start", ""
        t_end = time.time() + minutes * 60
        while time.time() < t_end:
            if host.poll() is not None or guest.poll() is not None:
                note = "a game exited early (host rc %s, guest rc %s)" % (host.poll(), guest.poll())
                break
            time.sleep(2)
        try:
            hd.shot(os.path.join(outdir, "end-hostB.png"), "B")
            gd.shot(os.path.join(outdir, "end-guestB.png"), "B")
        except Exception:
            pass
    finally:
        stop(host)
        stop(guest)
    r = subprocess.run([sys.executable, HASHCMP, hlog, glog], capture_output=True, text=True)
    out = r.stdout.strip()
    verdict = {0: "in-sync", 1: "DIVERGED", 2: "no-compare"}.get(r.returncode, "error")
    with open(os.path.join(outdir, "hashcmp.txt"), "w") as fh:
        fh.write(out + "\n")
    g = read(glog)
    if "story overlay %d" % ov not in g:
        note = (note + "; " if note else "") + "guest log never names this overlay"
    summary = " | ".join(l.strip() for l in out.splitlines() if l.strip())
    return verdict, (note + " | " if note else "") + summary


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--minutes", type=float, default=3.0)
    ap.add_argument("--only", default="")
    ap.add_argument("--skip-done", action="store_true")
    a = ap.parse_args()
    missions = ([int(x) for x in a.only.split(",") if x] if a.only
                else [o for o in range(1, 91) if o not in SOLO])
    res = os.path.join(SWEEP, "results.tsv")
    done = set()
    if a.skip_done and os.path.exists(res):
        for ln in open(res, encoding="utf-8"):
            p = ln.split("\t")
            if p and p[0].isdigit() and p[2] not in ("no-title", "no-listen", "no-join", "no-start"):
                done.add(int(p[0]))
    if not os.path.exists(res):
        with open(res, "w", encoding="utf-8") as fh:
            fh.write("overlay\twhen\tverdict\tdetail\n")
    for ov in missions:
        if ov in done:
            continue
        for attempt in (1, 2):
            outdir = os.path.join(SWEEP, "runs", "ov%03d" % ov)
            t0 = time.time()
            verdict, detail = run_mission(ov, a.minutes, outdir)
            print("ov%03d try %d: %s (%.0f s) %s" % (ov, attempt, verdict, time.time() - t0, detail),
                  flush=True)
            if verdict not in ("no-title", "no-listen", "no-join", "no-start"):
                break
        with open(res, "a", encoding="utf-8") as fh:
            fh.write("%d\t%s\t%s\t%s\n" % (ov, time.strftime("%H:%M"), verdict, detail))


if __name__ == "__main__":
    main()
