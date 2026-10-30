import socket
import time
import subprocess
import re

# 1. Start Renode headless on port 12348
proc = subprocess.Popen([
    "/home/fbetancourt/Applications/renode/src/renode/renode",
    "--disable-gui", "--plain", "--port", "12348"
], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

try:
    # 2. Wait for socket to become available
    s = None
    for _ in range(25):
        time.sleep(0.4)
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            s.connect(("127.0.0.1", 12348))
            break
        except Exception:
            s = None

    if not s:
        print("ERROR: Could not connect to Renode port 12348")
        exit(1)

    time.sleep(0.5)

    def send_cmd(cmd_str, wait_sec=0.2):
        s.sendall((cmd_str + "\n").encode("utf-8"))
        time.sleep(wait_sec)
        out = ""
        s.settimeout(1.0)
        while True:
            try:
                data = s.recv(4096).decode("utf-8", errors="ignore")
                if not data:
                    break
                out += data
                if "(ATSAME70Q21B_Demo)" in out or "(monitor)" in out:
                    break
            except socket.timeout:
                break
        return out

    # Flush banner
    s.recv(4096)

    # 3. Load script
    load_out = send_cmd("s @/home/fbetancourt/Gemini/atsame70_demo/atsame70q21b_led.resc", 1.2)
    print("Platform script loaded successfully.")

    # 4. Check Initial state
    send_cmd("pause", 0.2)
    pc_out = send_cmd("cpu PC", 0.2)
    sp_out = send_cmd("cpu SP", 0.2)
    led_out = send_cmd("UserLED State", 0.2)

    def extract_val(text):
        for line in text.splitlines():
            line = line.strip()
            if line and not line.startswith("(") and not line.startswith("cpu") and not line.startswith("UserLED") and not line.startswith("Pausing"):
                return line
        return text.strip()

    print(f"[*] Initial PC  : {extract_val(pc_out)}")
    print(f"[*] Initial SP  : {extract_val(sp_out)}")
    print(f"[*] Initial LED : {extract_val(led_out)}")

    # 5. Run simulation across several toggle intervals
    states = []
    print("\n[+] Running simulation and sampling UserLED state...")
    for step in range(1, 7):
        send_cmd("start", 0.1)
        time.sleep(0.3)  # Emulate for 300ms of real/virtual time
        send_cmd("pause", 0.1)
        curr_pc = extract_val(send_cmd("cpu PC", 0.2))
        curr_led = extract_val(send_cmd("UserLED State", 0.2))
        states.append(curr_led)
        print(f"  Sample #{step:02d} -> UserLED State = {curr_led:<6} | PC = {curr_pc}")

    # 6. Verify toggling occurred
    print("\n[RESULT]")
    if "True" in states and "False" in states:
        print(">>> SUCCESS: UserLED blinked successfully in Renode! Both True (ON) and False (OFF) states observed.")
    else:
        print(f">>> States observed: {states}")

    send_cmd("q", 0.2)
    s.close()

finally:
    proc.terminate()
    try:
        proc.wait(timeout=2)
    except Exception:
        proc.kill()
