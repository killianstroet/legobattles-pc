#!/usr/bin/env bash
# Download the match logs players' games sent to our lobby server (2026-12-08).
#
# The games upload a session log after each online match when "Send my match
# logs after online games" is on (POST /match_log on the own lobby server). They are
# kept in the Worker's MATCH_LOGS KV namespace for 30 days and can only be read
# with the owner's own Cloudflare login, through wrangler -- the server has no
# read endpoint. (wrangler is called from bash: started from Python it does not
# find the login.)
#
#   bash scripts/fetch_match_logs.sh            # download the new ones
#   bash scripts/fetch_match_logs.sh --list     # list what is there
#   bash scripts/fetch_match_logs.sh --delete KEY [KEY ...]
#
# Logs land in "Lego Battles/match-logs/<key>.log" (outside the repository).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORKER="$ROOT/wt/claude-four/services/coop-lobby"
OUT="$ROOT/match-logs"
kv() { (cd "$WORKER" && npx --no-install wrangler kv "$@" --binding MATCH_LOGS --remote); }
list_json() { kv key list 2>/dev/null | sed -n '/^\[/,$p'; }

case "${1:-}" in
  --list)
    list_json | python -c "
import json, sys
for k in json.load(sys.stdin):
    m = k.get('metadata') or {}
    print('%-60s %-12s %-6s %-20s %7s' % (k['name'], m.get('player', ''), m.get('role', ''), m.get('map', ''), m.get('size', '')))"
    ;;
  --delete)
    shift
    for k in "$@"; do kv key delete "$k" >/dev/null 2>&1 && echo "deleted $k"; done
    ;;
  *)
    mkdir -p "$OUT"
    n=0
    for k in $(list_json | python -c "import json,sys;print('\n'.join(k['name'] for k in json.load(sys.stdin)))"); do
      [ -f "$OUT/$k.log" ] && continue
      kv key get "$k" > "$OUT/$k.log" 2>/dev/null
      echo "new: $k.log ($(wc -c < "$OUT/$k.log") bytes)"
      n=$((n + 1))
    done
    echo "$n new log(s) in $OUT"
    ;;
esac
