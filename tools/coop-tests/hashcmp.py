#!/usr/bin/env python3
"""Compare two machines' [lb_coop_hash] lines tick by tick.

    python scripts/hashcmp.py <stderr0.log> <stderr1.log> [more logs...]

Every log is compared against the first. For each tick both logs sampled, the
four hashes (ents, teams, ai, all) must be equal. Reports how many ticks were
compared, the tick range, and the first tick and section that differ.
Exit code 0 when everything compared agrees, 1 on a difference, 2 when nothing
could be compared (which proves nothing, and is reported as such).
"""
import re
import sys

# v1: ents, teams, ai. v2 adds obj (strict, in "all") and tmr (reported apart:
# mission timers run on the emulated millisecond clock, not the tick).
LINE = re.compile(r"\[lb_coop_hash\] v(\d+) epoch (\d+) tick (\d+) (\w+): "
                  r"ents ([0-9A-F]{8}) \((\d+)\) teams ([0-9A-F]{8}) \((\d+)\) "
                  r"ai ([0-9A-F]{8})"
                  r"(?: obj ([0-9A-F]{8}) \((\d+)/(\d+)/(\d+)\) tmr ([0-9A-F]{8}) \((\d+)/(\d+)\))?"
                  r" all ([0-9A-F]{8})"
                  r"(?: rng lcg ([0-9A-F]{16}) sim ([0-9A-F]{16}))?")


def load(path):
    out = {}
    with open(path, encoding="utf-8", errors="replace") as fh:
        for ln in fh:
            m = LINE.search(ln)
            if not m:
                continue
            key = (int(m.group(2)), int(m.group(3)), m.group(4))   # epoch, tick, phase
            if key in out:           # a resumed tick can print twice: keep the first
                continue
            out[key] = {"ents": m.group(5), "n_ents": int(m.group(6)),
                        "teams": m.group(7), "n_teams": int(m.group(8)),
                        "ai": m.group(9), "obj": m.group(10) or "",
                        "objn": "/".join(m.group(11, 12, 13)) if m.group(11) else "",
                        "tmr": m.group(14) or "", "all": m.group(17),
                        "lcg": m.group(18) or "", "sim": m.group(19) or ""}
    return out


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    logs = [load(p) for p in sys.argv[1:]]
    base = logs[0]
    worst = 0
    for i, other in enumerate(logs[1:], start=1):
        common = sorted(set(base) & set(other))
        if not common:
            print("log %d vs log 0: NOTHING compared (%d and %d samples, no common tick)"
                  % (i, len(other), len(base)))
            worst = max(worst, 2)
            continue
        first = None
        for k in common:
            a, b = base[k], other[k]
            if a["all"] != b["all"]:
                bad = [s for s in ("ents", "teams", "ai", "obj") if a[s] != b[s]]
                first = (k, bad, a, b)
                break
        lo, hi = common[0][1], common[-1][1]
        tmr_diff = [k for k in common if base[k]["tmr"] != other[k]["tmr"]]
        if tmr_diff:
            print("log %d vs log 0: NOTE timer section differs at %d tick(s), first %d "
                  "(timers run on the millisecond clock; not part of the verdict)"
                  % (i, len(tmr_diff), tmr_diff[0][1]))
        objs = sorted({base[k]["objn"] for k in common if base[k]["objn"]})
        if objs:
            print("log %d vs log 0: objective counts (active/done/pending) seen: %s"
                  % (i, ", ".join(objs)))
        if first is None:
            print("log %d vs log 0: IN SYNC at all %d common ticks (%d..%d, epochs %s)"
                  % (i, len(common), lo, hi, sorted({k[0] for k in common})))
        else:
            k, bad, a, b = first
            n_ok = common.index(k)
            print("log %d vs log 0: DIVERGED at epoch %d tick %d (%s), section(s) %s; "
                  "%d earlier common tick(s) agreed"
                  % (i, k[0], k[1], k[2], ", ".join(bad), n_ok))
            for s in bad:
                extra = ""
                if s in ("ents", "teams"):
                    extra = " (counts %d vs %d)" % (a["n_" + s], b["n_" + s])
                print("    %-5s %s vs %s%s" % (s, a[s], b[s], extra))
            if "ai" in bad and a["lcg"]:
                for lane in ("lcg", "sim"):
                    print("    rng %-3s %s vs %s%s" % (lane, a[lane], b[lane],
                          "   <-- this lane" if a[lane] != b[lane] else ""))
            # Does the world follow? A drift in "ai" alone may be harmless.
            later = common[common.index(k):]
            for s in ("ents", "teams", "obj"):
                nd = sum(1 for t in later if base[t][s] != other[t][s])
                print("    from there on, %-5s differs at %d of %d tick(s)" % (s, nd, len(later)))
            print("    rerun with LB_COOP_HASHDETAIL=%d to print every field at that tick"
                  % k[1])
            worst = max(worst, 1)
    return worst


if __name__ == "__main__":
    sys.exit(main())
