#!/usr/bin/env bash
# ==============================================================================
# PIC32CX / SAMD51 QEMU GDB Server & Serial Monitor Launcher
# ==============================================================================

# Kill previous debug sessions if port 1234 is still bound
fuser -k 1234/tcp 2>/dev/null || true
pkill -f "qemu-system-arm.*pic32cx.*1234" 2>/dev/null || true
sleep 0.2

cleanup() {
    if [ -n "$QEMU_PID" ]; then
        kill "$QEMU_PID" 2>/dev/null || true
    fi
}
trap cleanup EXIT INT TERM

echo "Starting PIC32CX1025SG41128 QEMU Simulator..."

/home/fbetancourt/Applications/qemu/bin/qemu-system-arm \
    -M pic32cx-sg41-cult \
    -kernel /home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf \
    -nographic \
    -s -S &
QEMU_PID=$!

for i in $(seq 1 30); do
    if ss -tln | grep -q ":1234 "; then
        break
    fi
    sleep 0.05
done

echo "======================================================================"
echo " 🚀 PIC32CX1025SG41128 QEMU GDB SERVER & SERIAL CONSOLE READY"
echo " GDB Server:   localhost:1234 (Listening and Ready)"
echo " UART Output:  SERCOM3 (Printing live messages below)"
echo " Binary:       demos/pic32cx_demo/build/verify_full_pic32cx.elf"
echo "======================================================================"

wait $QEMU_PID
