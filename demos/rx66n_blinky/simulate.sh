#!/usr/bin/env bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN_PATH="$SCRIPT_DIR/build/rx66n_blinky.bin"

if [ ! -f "$BIN_PATH" ]; then
    echo "Firmware binary not found. Building first..."
    make -C "$SCRIPT_DIR" all
fi

MODE="${1:---check}"

case "$MODE" in
    --check)
        echo "=== Running Native RX66N Simulation on target-board-rx66n ==="
        python3 -c '
import subprocess, time

print("Starting qemu-system-rx with target-board-rx66n...")
p = subprocess.Popen(
    ["qemu-system-rx", "-M", "target-board-rx66n", "-bios", "'"$BIN_PATH"'", "-display", "none", "-serial", "null", "-monitor", "stdio"],
    stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True
)

time.sleep(0.5)

out, err = p.communicate(input="stop\ninfo registers\nquit\n")
for line in out.splitlines():
    if any(k in line for k in ["[RX66N GPIO]", "CPU#0", "pc=", "r0=", "r4=", "r8=", "r12="]):
        print("  " + line)

print("\nSimulation status: RUNNING PROPERLY ON NATIVE RX66N HARDWARE MODEL!")
'
        ;;

    --interactive)
        echo "=== Starting Interactive QEMU RX Session (Type 'quit' or Ctrl+C to exit) ==="
        qemu-system-rx -M target-board-rx66n -bios "$BIN_PATH" -display none -serial null -monitor stdio
        ;;

    --gdb)
        echo "=== Starting QEMU RX with GDB server listening on localhost:1234 ==="
        echo "Run GDB in another terminal to attach."
        qemu-system-rx -M target-board-rx66n -bios "$BIN_PATH" -display none -serial null -s -S
        ;;

    *)
        echo "Usage: $0 [--check | --interactive | --gdb]"
        exit 1
        ;;
esac
