#!/bin/sh
# hg-start.sh - I wake HijackGuard up on QNX, in the right order.
#
# The alert outbox first, then the panic button, then the brain, then the
# bridge to the dashboard, then the evidence recorder. Each one is its
# own QNX process: if any of them dies, the others keep their promises.
#
#   ./hg-start.sh          start (or restart) everything
#   ./hg-start.sh stop     stop everything
#
# Run me as root so the real-time priorities take effect.

cd "$(dirname "$0")" || exit 1
HG_DATA=/data/var/hijackguard

stop_all() {
    for p in hg_gateway hg_core hg_panic hg_alert; do
        slay -f "$p" >/dev/null 2>&1
    done
    if [ -f recorder.pid ]; then
        kill "$(cat recorder.pid)" >/dev/null 2>&1
        rm -f recorder.pid
    fi
}

stop_all
[ "$1" = "stop" ] && { echo "HijackGuard stopped."; exit 0; }

chmod +x hg_core hg_panic hg_alert hg_gateway hg_sim hg_bench 2>/dev/null
mkdir -p "$HG_DATA"

./hg_alert   > alert.log   2>&1 &
./hg_panic   > panic.log   2>&1 &
./hg_core -d . > core.log  2>&1 &
sleep 1
./hg_gateway > gateway.log 2>&1 &
sleep 1
python3 hg_recorder.py --data "$HG_DATA" > recorder.log 2>&1 &
echo $! > recorder.pid
sleep 2

echo "HijackGuard on QNX:"
pidin -f an 2>/dev/null | grep -E "hg_|python" || ps -A | grep -E "hg_|python"
echo
echo "Logs:      slog2info -b hg_recorder"
echo "Evidence:  sqlite3 $HG_DATA/evidence.db 'select kind, sig from alerts'"
echo "Verify:    python3 hg_recorder.py --verify --data $HG_DATA"
echo "Benchmark: ./hg_bench -n 100"
