#!/usr/bin/env bash
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BIN_PATH="$SCRIPT_DIR/build/rx66n_gui_keypad.bin"
RESC_PATH="/home/fbetancourt/Gemini/renesas-rx-ecosystem/renode/target_board_rx66n_gui.resc"

# Always ensure firmware binary is up-to-date with source code
make -C "$SCRIPT_DIR" all

MODE="${1:---renode}"

case "$MODE" in
    --renode)
        echo "=== Running Renode Simulation (RX66N UC1608 GUI & Keypad) ==="
        /home/fbetancourt/Applications/renode/src/renode/renode --plain -e "s @$RESC_PATH; start"
        ;;

    --renode-test)
        echo "=== Running Automated Renode Keypad Test (F1 -> MENU) ==="
        /home/fbetancourt/Applications/renode/src/renode/renode --plain -e "s @$RESC_PATH; start; sleep 1; runMacro \$press_f1; sleep 1; runMacro \$release_keys; sleep 1; runMacro \$press_menu; sleep 1; runMacro \$release_keys; sleep 1; q"
        ;;

    --qemu)
        echo "=== Running QEMU RX Simulation on target-board-rx66n ==="
        qemu-system-rx -M target-board-rx66n -bios "$BIN_PATH" -display none -serial null -monitor stdio
        ;;

    --gdb)
        echo "=== Starting QEMU RX with GDB server on localhost:1234 ==="
        qemu-system-rx -M target-board-rx66n -bios "$BIN_PATH" -display none -serial null -s -S
        ;;

    --gui)
        echo "=== Launching Renode Simulation + PySide6 Virtual LCD Console ==="
        RENODE_BIN="/home/fbetancourt/Applications/renode/src/renode/renode"
        VISUALIZER="/home/fbetancourt/Gemini/renesas-rx-ecosystem/tools/lcd_gui_visualizer.py"
        
        # Kill any lingering previous Renode or visualizer processes
        pkill -f "Renode.dll.*target_board_rx66n_gui" 2>/dev/null || true
        pkill -f "lcd_gui_visualizer.py" 2>/dev/null || true
        sleep 0.5

        # Cleanup trap on exit
        cleanup() {
            exec 3>&- 2>/dev/null || true
            if [ -n "$RENODE_PID" ]; then
                pkill -P $RENODE_PID 2>/dev/null || true
                kill $RENODE_PID 2>/dev/null || true
            fi
            pkill -f "Renode.dll.*target_board_rx66n_gui" 2>/dev/null || true
            echo "=== Simulation Stopped ==="
        }
        trap cleanup EXIT INT TERM
        
        # Start Renode in background keeping stdin alive via FIFO
        FIFO=$(mktemp -u /tmp/renode_gui_fifo.XXXXXX)
        mkfifo "$FIFO"
        rm -f /tmp/renode_gui.log
        $RENODE_BIN --disable-gui -e "s @$RESC_PATH; start" < "$FIFO" > /tmp/renode_gui.log 2>&1 &
        RENODE_PID=$!
        exec 3>"$FIFO"
        rm -f "$FIFO"
        
        # Wait dynamically for Renode to finish compiling C# and start machine
        echo "Waiting for Renode emulation machine to start..."
        for i in {1..40}; do
            if grep -q "Machine started" /tmp/renode_gui.log 2>/dev/null; then
                echo "Renode machine started successfully."
                break
            fi
            sleep 0.5
        done
        sleep 1.0
        
        # Launch PySide6 GUI Console (foreground)
        python3 "$VISUALIZER" "${@:2}" || true
        ;;

    *)
        echo "Usage: $0 [--gui | --renode | --renode-test | --qemu | --gdb]"
        exit 1
        ;;
esac
