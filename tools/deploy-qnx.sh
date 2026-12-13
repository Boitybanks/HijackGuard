#!/bin/bash
# deploy-qnx.sh - I carry HijackGuard into the running QNX VM and start it.
#
#   bash tools/deploy-qnx.sh             copy everything, then start it
#   bash tools/deploy-qnx.sh --no-start  copy only
#
# Works from Git Bash or WSL. The VM must be running (tools/run-qnx-vm.sh),
# and `make qnx` must have built build/qnx/ first.

set -e
cd "$(dirname "$0")/.."
HOST="${QNX_HOST_ADDR:-localhost}"
PORT="${QNX_SSH_PORT:-2222}"
DEST="hg"
SSH_OPTS=(-p "$PORT" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null
          -o LogLevel=ERROR -o ConnectTimeout=5)

for f in hg_core hg_panic hg_alert hg_gateway hg_sim hg_bench; do
    [ -f "build/qnx/$f" ] || { echo "build/qnx/$f is missing: run make qnx" >&2; exit 1; }
done

echo "Copying HijackGuard to QNX at $HOST:$PORT ..."
ssh "${SSH_OPTS[@]}" "root@$HOST" "mkdir -p $DEST"
scp -q -P "$PORT" -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
    -o LogLevel=ERROR \
    build/qnx/hg_core build/qnx/hg_panic build/qnx/hg_alert build/qnx/hg_gateway \
    build/qnx/hg_sim build/qnx/hg_bench src/qnx/hg_recorder.py tools/hg-start.sh \
    scenarios/*.scn "root@$HOST:$DEST/"

if [ "$1" != "--no-start" ]; then
    ssh "${SSH_OPTS[@]}" "root@$HOST" "chmod +x $DEST/hg-start.sh && $DEST/hg-start.sh"
fi
echo "Done. Dashboard: python3 host/bridge/hg_bridge.py --qnx $HOST"
