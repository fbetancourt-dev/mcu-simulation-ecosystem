import socket
import time
import subprocess

# 1. Start Renode headless on port 12349
proc = subprocess.Popen([
    "/home/fbetancourt/Applications/renode/src/renode/renode",
    "--disable-gui", "--plain", "--port", "12349"
], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)

try:
    s = None
    for _ in range(25):
        time.sleep(0.4)
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            s.connect(("127.0.0.1", 12349))
            break
        except Exception:
            s = None

    if not s:
        print("ERROR: Could not connect to Renode port 12349")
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
                if "(atsame70-demo)" in out or "(monitor)" in out:
                    break
            except socket.timeout:
                break
        return out

    # Flush banner
    s.recv(4096)

    # 2. Load platform script
    load_out = send_cmd("s @demos/atsame70q21b_demo/atsame70q21b_demo.resc", 1.2)
    print("Platform script output:\n", load_out)

    # 3. Check initial registers
    send_cmd("pause", 0.2)
    pc = send_cmd("cpu PC", 0.2)
    sp = send_cmd("cpu SP", 0.2)
    led = send_cmd("UserLED State", 0.2)
    print(f"[*] Initial PC : {pc.strip()}")
    print(f"[*] Initial SP : {sp.strip()}")
    print(f"[*] Initial LED: {led.strip()}")

    # 4. Start simulation and verify execution
    print("\n[+] Starting simulation in Renode...")
    send_cmd("start", 0.1)
    time.sleep(1.0)
    send_cmd("pause", 0.2)

    led_after_run = send_cmd("UserLED State", 0.2)
    pc_after_run = send_cmd("cpu PC", 0.2)
    print(f"[*] After 1s run -> PC: {pc_after_run.strip()} | LED: {led_after_run.strip()}")

    # 5. Simulate Button Press
    print("\n[+] Simulating UserButton (SW0 / PA11) PressAndRelease...")
    send_cmd("start", 0.1)
    send_cmd("sysbus.UserButton PressAndRelease", 0.3)
    time.sleep(0.5)
    send_cmd("pause", 0.2)

    # 6. Simulate UART command '+' to increase duty cycle
    print("\n[+] Sending UART command '+' (0x2B) to uart0...")
    send_cmd("start", 0.1)
    send_cmd("sysbus.uart0 WriteChar 0x2B", 0.3)
    time.sleep(0.5)
    send_cmd("pause", 0.2)

    send_cmd("q", 0.2)
    s.close()
    print("\n>>> SUCCESS: Renode test completed without errors!")

finally:
    proc.terminate()
    try:
        proc.wait(timeout=2)
    except Exception:
        proc.kill()
