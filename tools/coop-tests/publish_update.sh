#!/usr/bin/env bash
# Publish a build to the auto-updater (2026-12-08).
#
#   bash scripts/publish_update.sh EXE BUILD VERSION "notes" [--test]
#
# EXE is the game exe built with that BUILD/VERSION in lb_coop_version.h (the
# script cannot read them out of the exe, so they are given here and must
# match). It is compressed with zlib, cut into parts of at most 20 MiB (the KV
# limit is 25 MiB a value) and written to the lobby Worker's UPDATES namespace
# with the owner's Cloudflare login: "part-<build>-<i>" then the "manifest" the
# games read at startup. --test writes "part-<build>-<i>-test" and
# "manifest-test" instead (only copies started with LB_UPDATE_CHANNEL=test read
# it). wrangler is called from bash (started from Python it misses the login).
set -euo pipefail
EXE="$1"; BUILD="$2"; VERSION="$3"; NOTES="$4"; TEST="${5:-}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORKER="$ROOT/wt/claude-four/services/coop-lobby"
SUF=""; MAN="manifest"
if [ "$TEST" = "--test" ]; then SUF="-test"; MAN="manifest-test"; fi
TMP="$(mktemp -d)"
python -I - "$EXE" "$TMP" "$BUILD" "$VERSION" "$NOTES" "$SUF" <<'EOF'
import json, os, sys, zlib
exe, tmp, build, version, notes, suf = sys.argv[1:7]
data = open(exe, "rb").read()
comp = zlib.compress(data, 9)
part = 20 * 1024 * 1024
parts = [comp[i:i + part] for i in range(0, len(comp), part)]
for i, p in enumerate(parts):
    open(os.path.join(tmp, "part-%s-%d%s" % (build, i, suf)), "wb").write(p)
man = {"build": int(build), "version": version, "size": len(data), "crc32": zlib.crc32(data) & 0xFFFFFFFF,
       "parts": len(parts), "prefix": "part-%s-" % build, "notes": notes}
man["suffix"] = suf   # a test part is part-<build>-<i>-test
open(os.path.join(tmp, "manifest.json"), "w").write(json.dumps(man))
print("exe %d bytes, compressed %d, %d part(s), crc32 %08X" % (len(data), len(comp), len(parts), man["crc32"]))
EOF
cd "$WORKER"
for f in "$TMP"/part-*; do
  npx --no-install wrangler kv key put "$(basename "$f")" --path "$f" --binding UPDATES --remote >/dev/null 2>&1 \
    && echo "uploaded $(basename "$f")"
done
npx --no-install wrangler kv key put "$MAN" --path "$TMP/manifest.json" --binding UPDATES --remote >/dev/null 2>&1 \
  && echo "published $MAN: $(cat "$TMP/manifest.json" | head -c 200)"
rm -rf "$TMP"
