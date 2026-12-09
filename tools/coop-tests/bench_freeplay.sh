#!/bin/bash
# Free Play benchmark (2026-12-08): replay the recorded route into Free Play
# vs one computer on The Pond (sweep/rb/freeplay-pond.lbdemo) on sweep/rb/host,
# then watch 3.5 minutes of the battle. Extra environment (e.g. LB_GOVTARGET)
# is passed through to the game.
#   bash bench_freeplay.sh <tag>
tag=${1:-bench}
cd "$(dirname "$0")"
LOG=../sweep/rb/solo.log
DEMO=$(cygpath -w "$PWD/../sweep/rb/${BENCH_DEMO:-freeplay-pond.lbdemo}")
rm -f "$LOG"
LB_DEMO_PLAY="$DEMO" LB_DEMO_NOREC=1 python -u solo_session.py 8 > ../sweep/rb/solo-console.txt 2>&1 &
for i in $(seq 1 120); do grep -q "\[lb_match\] start" $LOG 2>/dev/null && break; sleep 2; done
grep -h "\[lb_match\] start" $LOG | tail -1
python -u watch_perf.py 19862 $LOG 3.5 30 2>&1 | sed "s/^/$tag /" | cut -c1-260
grep -h "\[lb_match\] end" $LOG | tail -1
powershell -NoProfile -Command "Get-CimInstance Win32_Process -Filter \"Name like 'python%'\" | Where-Object { \$_.CommandLine -like '*solo_session*' } | ForEach-Object { Stop-Process -Id \$_.ProcessId -Force }; Get-Process LegoBattles -EA SilentlyContinue | Where-Object { \$_.Path -like '*\sweep\rb\host\*' } | Stop-Process -Force"
cp $LOG ../sweep/rb/bench-$tag.log
