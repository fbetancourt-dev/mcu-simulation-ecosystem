#!/usr/bin/env bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

echo "=== Cleaning previous build ==="
make clean

echo "=== Building RX66N Blinky Demo ==="
make all

echo "=== Build finished successfully! ==="
