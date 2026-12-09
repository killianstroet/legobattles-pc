"""Red-brick switches in a co-op story: does the guest play with the host's?

Two test copies (sweep/rb/host, sweep/rb/guest; debug ports 19860/19861).
Before the lobby, a few switch bytes are set straight in each copy's runtime
block [*0x02150A70 + i] (as the Extras screen would): the host and the guest
get DIFFERENT ones. Then a co-op story starts, and both copies' bytes are
read during play and after the match is over.

    python scripts/rbtest.py [overlay=3] [host bytes=0,12,13] [guest bytes=1,14]
Results: sweep/rb/run/ (host.log, guest.log, hashcmp.txt) and the console.
"""
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import coop_sweep as cs  # noqa: E402
from lbdbg import Dbg  # noqa: E402

RB = os.path.join(cs.SWEEP, "rb")
# Own local-wireless base port, so this pair can run beside a sweep (26710).
_game_args = cs.game_args
cs.game_args = lambda folder, port: _game_args(folder, port) + ["--local-wireless-port", "26800"]
OUT = os.path.join(RB, "run")
HP, GP = 19860, 19861
ov = int(sys.argv[1]) if len(sys.argv) > 1 else 3
hbytes = [int(x, 16) for x in (sys.argv[2] if len(sys.argv) > 2 else "0,12,13").split(",") if x != "-"]
gbytes = [int(x, 16) for x in (sys.argv[3] if len(sys.argv) > 3 else "1,14").split(",") if x != "-"]
N = 0x21


def flags(d):
    f = int.from_bytes(bytes.fromhex(d.req({"cmd": "read_mem", "addr": 0x02150A70, "len": 4})["hex"]), "little")
    return f, bytes.fromhex(d.req({"cmd": "read_mem", "addr": f, "len": N})["hex"])


def setb(d, idx, val):
    f, _ = flags(d)
    a = (f + idx) & ~3
    w = bytearray(bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": 4})["hex"]))
    w[(f + idx) - a] = val
    r = d.req({"cmd": "write_mem", "addr": a, "value": int.from_bytes(w, "little"), "width": 32})
    if not r.get("ok"):
        sys.exit("write refused: %s" % r)


def done_byte(d):
    u32 = lambda a: int.from_bytes(bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": 4})["hex"]), "little")
    u16 = lambda a: int.from_bytes(bytes.fromhex(d.req({"cmd": "read_mem", "addr": a, "len": 2})["hex"]), "little")
    cd, cn = u32(0x021539EC + 4), u32(0x021539EC + 8)
    for i in range(min(cn, 16)):
        c = u32(cd + 4 * i)
        md, mn = u32(c + 0x10), u32(c + 0x14)
        for k in range(min(mn, 64)):
            m = u32(md + 4 * k)
            fn = u32(u32(m) + 44) & ~1
            i0 = u16(fn)
            o = u32(((fn + 4) & ~3) + (i0 & 0xFF) * 4) if i0 & 0xFF00 == 0x4800 else (i0 & 0xFF)
            if o == ov:
                return bytes.fromhex(d.req({"cmd": "read_mem", "addr": m + 0x15F, "len": 1})["hex"])[0]
    return "?"


def show(tag, hd, gd):
    _, h = flags(hd)
    _, g = flags(gd)
    sim = [int.from_bytes(bytes.fromhex(x.req({"cmd": "read_mem", "addr": 0x021553D8, "len": 4})["hex"]), "little")
           for x in (hd, gd)]
    ctx = [bytes.fromhex(x.req({"cmd": "read_mem", "addr": 0x02156A24 + 0x70, "len": 1})["hex"])[0] for x in (hd, gd)]
    tk = [int.from_bytes(bytes.fromhex(x.req({"cmd": "read_mem", "addr": s + 0x8B4, "len": 4})["hex"]), "little")
          if 0x02000000 <= s < 0x02400000 else 0 for x, s in zip((hd, gd), sim)]
    print("%-26s host %s | guest %s | %s | sim %08X/%08X online %d/%d | tick %d/%d at %.1f" % (
        tag, h.hex(), g.hex(), "SAME" if h == g else "DIFFER", sim[0], sim[1], ctx[0], ctx[1],
        tk[0], tk[1], time.time()))
    sys.stdout.flush()
    return h, g


os.makedirs(OUT, exist_ok=True)
for r in ("host", "guest"):
    shutil.copyfile(os.path.join(cs.SWEEP, "save-master.sav"), os.path.join(RB, r, "saves", "LEGO Battles.sav"))
hlog, glog = os.path.join(OUT, "host.log"), os.path.join(OUT, "guest.log")
env = {"NDS_DEBUG_ALLOW_WRITES": "1", "LB_COOP_SYNCHASH": "30"}
if os.environ.get("LB_TEST_COOP_WIN"):          # cs.launch drops it; pass it on
    env["LB_TEST_COOP_WIN"] = os.environ["LB_TEST_COOP_WIN"]
host = guest = relay = None
try:
    host = cs.launch(os.path.join(RB, "host"), HP, hlog, dict(env, LB_MP_LISTEN="1", LB_COOP_STORY=str(ov)))
    m = cs.wait_for(hlog, r"LB_MP_LISTEN: listening on UDP (\d+)", 60)
    if not m:
        sys.exit("no listen")
    peer_port = int(m.group(1))
    if os.environ.get("RB_NET"):                # RB_NET=delay_ms,jitter_ms,loss,dup[,outage_at_s,outage_s]
        from netsim import Relay
        a = [float(x) for x in os.environ["RB_NET"].split(",")] + [0] * 6
        relay = Relay(peer_port, a[0], a[1], a[2], a[3],
                      outage=(a[4], a[5]) if a[5] else None).start()
        print("network: %s through a relay on %d" % (os.environ["RB_NET"], relay.port), flush=True)
        peer_port = relay.port
    guest = cs.launch(os.path.join(RB, "guest"), GP, glog,
                      dict(env, LB_MP_PEER="127.0.0.1:%d" % peer_port,
                           LB_TEST_COOP_UNLOCKALL=os.environ.get("LB_TEST_COOP_UNLOCKALL", "1")))
    if not (cs.wait_for(hlog, r"title screen reached", 90) and cs.wait_for(glog, r"title screen reached", 90)):
        sys.exit("no title")
    time.sleep(2)
    hd, gd = Dbg(HP).connect(20), Dbg(GP).connect(20)

    def hold(secs, go=None):
        # Commands, one per line, in sweep/rb/cmd.txt (consumed). With go=<path>: also stop when it exists.
        # Commands, one per line, in sweep/rb/cmd.txt (consumed): "h|g tap x y",
        # "h|g key <bit>", "h|g shot <name>" (-> sweep/rb/run/<name>A/B.png),
        # "h|g read <hexaddr> <len>", "h|g wait <s>"; replies go to sweep/rb/reply.txt.
        print("holding %s s; commands in sweep/rb/cmd.txt" % secs, flush=True)
        cmdf, rep = os.path.join(RB, "cmd.txt"), os.path.join(RB, "reply.txt")
        end = time.time() + secs
        while time.time() < end:
            time.sleep(0.5)
            if go and os.path.exists(go):
                os.remove(go)
                return
            if not os.path.exists(cmdf):
                continue
            lines = open(cmdf).read().splitlines()
            os.remove(cmdf)
            out = []
            for ln in lines:
                a = ln.split()
                if not a:
                    continue
                d, pr = (hd, host) if a[0] == "h" else (gd, guest)
                try:
                    if pr.poll() is not None:
                        out.append("%s: process EXITED %s" % (ln, pr.poll()))
                    elif a[1] == "tap":
                        d.tap(int(a[2]), int(a[3])); out.append(ln + ": ok")
                    elif a[1] == "key":
                        d.press(int(a[2])); out.append(ln + ": ok")
                    elif a[1] == "shot":
                        d.shot(os.path.join(OUT, a[2] + "A.png")); d.shot(os.path.join(OUT, a[2] + "B.png"), "B")
                        out.append(ln + ": ok")
                    elif a[1] == "read":
                        out.append("%s: %s" % (ln, d.req({"cmd": "read_mem", "addr": int(a[2], 16), "len": int(a[3])})))
                    elif a[1] == "wait":
                        time.sleep(float(a[2])); out.append(ln + ": ok")
                except Exception as e:  # noqa: BLE001
                    out.append("%s: error %s" % (ln, e))
            with open(rep, "a") as fh:
                fh.write("\n".join(out) + "\n---\n")

    def lobby(nth=1, menu=True):
        if menu:
            cs.taps(hd, cs.TO_MENU)
            cs.taps(gd, cs.TO_MENU)
        show("at the menu", hd, gd)
        for i in hbytes:
            setb(hd, i, 1)
        for i in gbytes:
            setb(gd, i, 1)
        w, _ = show("switches set", hd, gd)
        cs.taps(hd, cs.HOST)
        cs.taps(gd, cs.JOIN)
        for _ in range(6):
            gd.tap(80, 47)
            if len(re.findall(r"the guest confirmed story overlay %d " % ov, cs.read(hlog))) >= nth:
                break
            time.sleep(8)
        else:
            sys.exit("no join")
        show("in the lobby", hd, gd)
        time.sleep(2)
        gd.tap(196, 175)
        time.sleep(3)
        for _ in range(8):
            hd.tap(212, 175)
            for _ in range(20):
                if len(re.findall(r"\[lb_coop_hash\] v2", cs.read(hlog))) >= nth:
                    return w
                time.sleep(1)
        sys.exit("no start")

    if os.environ.get("RB_PRE"):                # RB_PRE=<s>: before the lobby, both at the menu; drive them by
        cs.taps(hd, cs.TO_MENU)                 # hand (cmd.txt), back to the main menu, then create sweep/rb/go.txt
        cs.taps(gd, cs.TO_MENU)
        hold(float(os.environ["RB_PRE"]), os.path.join(RB, "go.txt"))
        print("pre-hold over; to the lobby", flush=True)
    want = lobby(menu=not os.environ.get("RB_PRE"))
    if os.environ.get("RB_RESET"):              # with LB_TEST_RESET_AT on both: after the reset, a new match
        if not (cs.wait_for(hlog, r"\[lb_reset\] the game was reset", 300)
                and cs.wait_for(glog, r"\[lb_reset\] the game was reset", 60)):
            sys.exit("no reset seen")
        print("both copies reset; starting a second match", flush=True)
        time.sleep(15)
        want = lobby(2)
    if os.environ.get("RB_TWICE"):              # RB_TWICE=<s>: after the first co-op match, hand-drive both out
        hold(float(os.environ["RB_TWICE"]), os.path.join(RB, "go.txt"))   # of it (cmd.txt), back to the
        print("first match left; starting a second co-op match", flush=True)  # title, then go.txt
        want = lobby(2)
    if os.environ.get("RB_HOLD"):               # RB_HOLD=<s>: keep both running for hand-driving (lbdbg.py)
        hold(float(os.environ["RB_HOLD"]))
        sys.exit(0)
    if os.environ.get("RB_DROP"):               # RB_DROP=guest|host: kill that copy 15 s in
        time.sleep(15)
        victim, other, od, olog = ((guest, host, hd, hlog) if os.environ["RB_DROP"] == "guest"
                                   else (host, guest, gd, glog))
        cs.stop(victim)
        print("killed the %s; watching the other copy" % os.environ["RB_DROP"], flush=True)
        for k in range(8):
            time.sleep(10)
            alive = other.poll() is None
            tick = "-"
            if alive:
                sim = int.from_bytes(bytes.fromhex(od.req({"cmd": "read_mem", "addr": 0x021553D8, "len": 4})["hex"]), "little")
                if sim:
                    tick = int.from_bytes(bytes.fromhex(od.req({"cmd": "read_mem", "addr": sim + 0x8B4, "len": 4})["hex"]), "little")
                od.shot(os.path.join(OUT, "drop-%02d-A.png" % k))
                od.shot(os.path.join(OUT, "drop-%02d-B.png" % k), "B")
            print("+%ds: other copy %s, sim tick %s" % (10 * (k + 1), "running" if alive else "EXITED", tick), flush=True)
        sys.exit(0)
    if os.environ.get("RB_SCRAMBLE"):           # RB_SCRAMBLE=<s>: random command-serial counter on the guest
        import random                            # (halfword 0x0215541A, upper bits of each new command's +0x10)
        rng, end, n = random.Random(1), time.time() + float(os.environ["RB_SCRAMBLE"]), 0
        while time.time() < end and guest.poll() is None and host.poll() is None:
            w = int.from_bytes(bytes.fromhex(gd.req({"cmd": "read_mem", "addr": 0x02155418, "len": 4})["hex"]), "little")
            gd.req({"cmd": "write_mem", "addr": 0x02155418, "width": 32,
                    "value": (w & 0xFFFF) | (rng.randrange(0x10000) << 16)})
            n += 1
            if cs.wait_for(glog, r"team 0's result is", 0.3):
                break
        print("scrambled the guest's serial counter %d times" % n, flush=True)
    ok = True
    for k in range(6):
        h, g = show("playing, +%ds" % (5 * k), hd, gd)
        ok = ok and h == g == want
        time.sleep(5)
    over = None
    if cs.wait_for(glog, r"team 0's result is", 120):
        time.sleep(5)
        for k in range(18):                      # tap through the results screens
            for d in (hd, gd):
                d.tap(*((128, 96), (212, 175), (172, 93))[k % 3])   # results, Story, a video's skip
            over = cs.wait_for(glog, r"the co-op match is over", 5)
            if over:
                break
        if not over:
            hd.shot(os.path.join(OUT, "end-hostB.png"), "B")
            gd.shot(os.path.join(OUT, "end-guestB.png"), "B")
    time.sleep(3)
    h, g = show("after the match" if over else "no match end seen", hd, gd)
    time.sleep(5)
    for name, d in (("host", hd), ("guest", gd)):
        print("%s: overlay %d complete byte %s, alive %s" % (name, ov, done_byte(d), "yes" if d.req({"cmd": "read_mem", "addr": 0x02156A24, "len": 4}).get("hex") else "no"))
        d.shot(os.path.join(OUT, "after-%s-A.png" % name)); d.shot(os.path.join(OUT, "after-%s-B.png" % name), "B")
    for d in (hd, gd):                           # the score screen's Story button
        d.tap(212, 175)
    time.sleep(10)
    for name, d, pr in (("host", hd, host), ("guest", gd, guest)):
        alive = pr.poll() is None
        print("%s after Story: %s" % (name, "running" if alive else "EXITED %s" % pr.poll()))
        if alive:
            d.shot(os.path.join(OUT, "story-%s-A.png" % name))
            d.shot(os.path.join(OUT, "story-%s-B.png" % name), "B")
    print("during play both equal the host's switches: %s" % ok)
finally:
    cs.stop(guest)
    cs.stop(host)
    if relay:
        print(relay.stats(), flush=True)
        relay.stop()
for ln in cs.read(hlog).splitlines() + cs.read(glog).splitlines():
    if "[lb_coop_flags]" in ln:
        print(ln)
r = subprocess.run([sys.executable, cs.HASHCMP, hlog, glog], capture_output=True, text=True)
open(os.path.join(OUT, "hashcmp.txt"), "w").write(r.stdout + r.stderr)
print("hashcmp exit %d: %s" % (r.returncode, r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr))
