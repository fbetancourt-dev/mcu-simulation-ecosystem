#!/usr/bin/env bash
FIFO_PATH="${1:-/tmp/qemu_dac_out}"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN="$SCRIPT_DIR/openhantek/build/openhantek/OpenHantek"
if [ ! -f "$BIN" ]; then
    BIN="$SCRIPT_DIR/openhantek/openhantek"
fi

if [ ! -f "$BIN" ]; then
    echo "Error: OpenHantek binary not found at $BIN. Please compile tools/openhantek first."
    exit 1
fi

echo "=== Launching OpenHantek with Live FIFO Source ($FIFO_PATH) ==="
DISPLAY="${DISPLAY:-:0}" "$BIN" --fifo "$FIFO_PATH" "$@"
