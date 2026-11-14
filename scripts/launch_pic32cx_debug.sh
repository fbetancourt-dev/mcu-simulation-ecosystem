#!/usr/bin/env bash
# ==============================================================================
# PIC32CX / SAMD51 QEMU GDB Server & Serial Monitor Launcher
# ==============================================================================

# Kill previous debug sessions if port 1234 is still bound
fuser -k 1234/tcp 2>/dev/null || true
pkill -f "qemu-system-arm.*pic32cx.*1234" 2>/dev/null || true
sleep 0.2

echo "======================================================================"
echo " 🚀 PIC32CX1025SG41128 QEMU GDB SERVER & SERIAL CONSOLE"
echo " GDB Server:   localhost:1234 (Waiting for VS Code GDB connection...)"
echo " UART Output:  SERCOM3 (Printing live messages below)"
echo " Binary:       demos/pic32cx_demo/build/verify_full_pic32cx.elf"
echo "======================================================================"

exec /home/fbetancourt/Applications/qemu/bin/qemu-system-arm \
    -M pic32cx-sg41-cult \
    -kernel /home/fbetancourt/Gemini/mcu-simulation-ecosystem/demos/pic32cx_demo/build/verify_full_pic32cx.elf \
    -nographic \
    -serial stdio \
    -s -S
