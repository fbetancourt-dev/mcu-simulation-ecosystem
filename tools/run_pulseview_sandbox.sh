#!/usr/bin/env bash
# ==============================================================================
# Isolated Sandbox Launcher for Modified PulseView
# ==============================================================================
# Executes PulseView from the local sandbox build using local libsigrok and
# libsigrokdecode libraries, isolated from the official system install.
# ==============================================================================
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SANDBOX_PREFIX="$SCRIPT_DIR/sigrok/install"
BIN="$SANDBOX_PREFIX/bin/pulseview"

if [ ! -f "$BIN" ]; then
    BIN="$SCRIPT_DIR/sigrok/pulseview/build/pulseview"
fi

if [ ! -f "$BIN" ]; then
    echo "Error: Sandbox PulseView binary not found at $BIN."
    echo "Please build the sandbox first by running: ./tools/sigrok/build_sandbox.sh"
    exit 1
fi

export LD_LIBRARY_PATH="$SANDBOX_PREFIX/lib:${LD_LIBRARY_PATH}"
export SIGROKDECODE_DIR="$SANDBOX_PREFIX/share/libsigrokdecode/decoders"
export DISPLAY="${DISPLAY:-:0}"

echo "=== Launching Sandbox PulseView (Local Experimental Build) ==="
echo "Binary:  $BIN"
echo "Libs:    $SANDBOX_PREFIX/lib"
echo "Decoders: $SIGROKDECODE_DIR"

exec "$BIN" "$@"
