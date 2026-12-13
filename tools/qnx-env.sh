# qnx-env.sh - I set up the QNX SDP 8.0 tools for Git Bash on Windows.
#
# The SDP ships qnxsdp-env.bat for cmd.exe. I do the same job for bash,
# so `make qnx` and `mkqnximage` work from a Git Bash prompt:
#
#   source tools/qnx-env.sh            # SDP in ~/qnx800 (the default)
#   QNX_BASE=/d/qnx800 source tools/qnx-env.sh
#
# On Linux, use the SDP's own: source ~/qnx800/qnxsdp-env.sh

QNX_BASE="${QNX_BASE:-$HOME/qnx800}"
if [ ! -d "$QNX_BASE/host/win64" ]; then
    echo "qnx-env: no QNX SDP for Windows found in $QNX_BASE" >&2
    return 1 2>/dev/null || exit 1
fi

# qcc wants Windows-style paths in its variables, bash wants /c/... on PATH.
win_base="$(cygpath -m "$QNX_BASE")"
export QNX_HOST="$win_base/host/win64/x86_64"
export QNX_TARGET="$win_base/target/qnx"
export QNX_CONFIGURATION="$(cygpath -m "$HOME")/.qnx"
export QNX_CONFIGURATION_EXCLUSIVE="$QNX_CONFIGURATION"
export PYTHONDONTWRITEBYTECODE=1
export PATH="$QNX_BASE/host/win64/x86_64/usr/bin:$QNX_BASE/host/common/bin:$PATH"

echo "QNX SDP 8.0 ready: $(qcc -V 2>&1 | grep default | tr -d '\t')"
