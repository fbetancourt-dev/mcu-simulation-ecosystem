#!/usr/bin/env bash
# ==============================================================================
# Isolated Sandbox Launcher for Modified sigrok-cli
# ==============================================================================
# Executes sigrok-cli from the local sandbox build using local libsigrok and
# libsigrokdecode libraries, isolated from the official system install.
# ==============================================================================
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SANDBOX_PREFIX="$SCRIPT_DIR/sigrok/install"
BIN="$SANDBOX_PREFIX/bin/sigrok-cli"

if [ ! -f "$BIN" ]; then
    echo "Error: Sandbox sigrok-cli binary not found at $BIN."
    echo "Please build the sandbox first by running: ./tools/sigrok/build_sandbox.sh"
    exit 1
fi

export LD_LIBRARY_PATH="$SANDBOX_PREFIX/lib:${LD_LIBRARY_PATH}"
export SIGROKDECODE_DIR="$SANDBOX_PREFIX/share/libsigrokdecode/decoders"

exec "$BIN" "$@"
