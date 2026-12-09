# PRE_SC for tree_story.py (2026-12-09): is a movie streaming? Four times a
# second the host's card read state [0x021683E0+0x1C] (the source ROM address,
# docs/484) is compared with the Movies/*.mods ROM ranges (files.json).
import json, threading
_files = json.load(open(os.path.join(cs.ROOT, "wt", "claude-build", "out", "eur", "files.json")))
MOVIES = [(f["rom_offset"], f["rom_offset"] + f["size"], f["path"]) for f in _files
          if (f.get("path") or "").startswith("Movies/")]
print("movie files:", len(MOVIES), flush=True)
_t0 = time.time()


def _sampler():
    last = None
    shots = 0
    while time.time() - _t0 < float(os.environ.get("PROBE_SECS", "120")):
        try:
            src = int.from_bytes(bytes.fromhex(hd.req({"cmd": "read_mem", "addr": 0x021683E0 + 0x1C, "len": 4})["hex"]), "little")
        except Exception:
            break
        hit = next((m[2] for m in MOVIES if m[0] <= src < m[1]), None)
        if (hit or None) != last:
            print("t+%5.1fs card source %08X -> %s" % (time.time() - _t0, src, hit or "not a movie"), flush=True)
            last = hit
            if hit and shots < 2:
                shots += 1
                subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File",
                                os.path.join(os.path.dirname(os.path.abspath(__file__)), "winshot.ps1"),
                                "-ProcessId", str(procs[0].pid), "-Out", os.path.join(OUT, "movie-%d.png" % shots)])
        time.sleep(0.25)


threading.Thread(target=_sampler, daemon=True).start()
