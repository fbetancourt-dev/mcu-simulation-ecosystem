#!/bin/bash
set -e
cd "$(dirname "$0")"
make clean
make all
echo "✅ ST STR710RZ Firmware compiled successfully!"
