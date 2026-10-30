#!/bin/bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

export PATH=/home/fbetancourt/Applications/rx-elf-gcc/bin:$PATH

echo "=== Building RX66N GUI & Keypad Demo ==="
make clean
make all

echo "=== Build Complete ==="
