#!/usr/bin/env bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

echo "=== Launching STR710 GTD 1.5 Display, Keypad & USB Demo on Renode ==="
if ! command -v renode >/dev/null 2>&1; then
    echo "Error: 'renode' binary not found in PATH."
    echo "Please install Renode or add it to PATH."
    exit 1
fi

if [ ! -f "$SCRIPT_DIR/firmware/build/str710_gtd_demo.elf" ]; then
    echo "Building firmware (str710_gtd_demo.elf)..."
    make -C "$SCRIPT_DIR/firmware"
fi

if [ -d "$SCRIPT_DIR/usb_drive" ]; then
    python3 "$SCRIPT_DIR/tools/folder_to_usb.py" "$SCRIPT_DIR/usb_drive" "$SCRIPT_DIR/usb.img"
fi

python3 "$SCRIPT_DIR/gtd_panel.py" &
PANEL_PID=$!
trap 'kill $PANEL_PID 2>/dev/null || true' EXIT

renode -e "i @str710_gtd.resc; start"
