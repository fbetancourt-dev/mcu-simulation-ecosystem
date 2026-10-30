#!/usr/bin/env python3
"""
MCU Simulation Ecosystem - Unified Control Center & Launcher
Dual-Engine Virtual Hardware Framework (QEMU 11.1.3 & Renode v1.17.0)

Targets Supported:
1. NXP Freedom FRDM-K64F (ARM Cortex-M4F @ 120MHz, 1MB Flash, 256KB SRAM)
2. NXP Freedom FRDM-K66F (ARM Cortex-M4F @ 180MHz, 2MB Flash, 256KB SRAM)
3. Microchip ATSAME70Q21B (ARM Cortex-M7 @ 300MHz, 2MB Flash, 384KB SRAM)
4. Renesas Target Board RX66N (RXv3 CISC @ 120MHz, 2MB Flash, 512KB SRAM)
5. STMicroelectronics STR710RZ (ARM7TDMI / ARMv4T @ 66MHz, 256KB Flash, 64KB SRAM)

Features:
- Live Target Dashboard Launcher (Dual-Engine GUI with Hardware Visualizers)
- Integrated Cross-Simulation Verification Suites
- Real-time Multi-MCU Peripheral Telemetry
- Firmware Recompilation & Hot-Reload Triggers
- Dual-Mode: Interactive Graphical Control Center & Headless CLI Runner

Copyright (c) 2026 Francisco Betancourt
"""

import sys
import os
import subprocess
import threading
import argparse
import time

BASE_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))

TARGETS = {
    "k64f": {
        "id": "k64f",
        "name": "NXP FRDM-K64F",
        "chip": "MK64FN1M0VLL12",
        "core": "ARM Cortex-M4F @ 120 MHz",
        "memory": "1024 KB Flash | 256 KB SRAM",
        "color": "#89b4fa",
        "demo_dir": os.path.join(BASE_DIR, "demos", "frdm_k64f_demo"),
        "qml_script": os.path.join(BASE_DIR, "demos", "frdm_k64f_demo", "qml_demo.py"),
        "gui_script": os.path.join(BASE_DIR, "demos", "frdm_k64f_demo", "gui_demo.py"),
        "verify_script": os.path.join(BASE_DIR, "demos", "frdm_k64f_demo", "verify_full_demo.py"),
        "rebuild_script": os.path.join(BASE_DIR, "demos", "frdm_k64f_demo", "rebuild.sh"),
        "peripherals": "System MPU (12-reg), eDMA 16ch, Dual DAC 12-bit, FTM0 Dead-Time/Fault, DSPI (No QSPI)"
    },
    "k66f": {
        "id": "k66f",
        "name": "NXP FRDM-K66F",
        "chip": "MK66FN2M0VMD18",
        "core": "ARM Cortex-M4F @ 180 MHz",
        "memory": "2048 KB Flash | 256 KB SRAM",
        "color": "#a6e3a1",
        "demo_dir": os.path.join(BASE_DIR, "demos", "frdm_k66f_demo"),
        "qml_script": os.path.join(BASE_DIR, "demos", "frdm_k66f_demo", "qml_demo.py"),
        "gui_script": os.path.join(BASE_DIR, "demos", "frdm_k66f_demo", "gui_demo.py"),
        "verify_script": os.path.join(BASE_DIR, "demos", "frdm_k66f_demo", "verify_full_demo.py"),
        "rebuild_script": os.path.join(BASE_DIR, "demos", "frdm_k66f_demo", "rebuild.sh"),
        "peripherals": "QuadSPI XIP (0x68000000), eDMA 32ch Link, QSPI 64B FIFO, USB 480Mbps, DAC0, FTM0"
    },
    "atsame70": {
        "id": "atsame70",
        "name": "Microchip ATSAME70",
        "chip": "ATSAME70Q21B",
        "core": "ARM Cortex-M7 @ 300 MHz",
        "memory": "2048 KB Flash | 384 KB SRAM",
        "color": "#fab387",
        "demo_dir": os.path.join(BASE_DIR, "demos", "atsame70q21b_demo"),
        "qml_script": os.path.join(BASE_DIR, "demos", "atsame70q21b_demo", "qml_demo.py"),
        "gui_script": os.path.join(BASE_DIR, "demos", "atsame70q21b_demo", "gui_demo.py"),
        "verify_script": os.path.join(BASE_DIR, "demos", "atsame70q21b_demo", "verify_full_demo.py"),
        "rebuild_script": os.path.join(BASE_DIR, "demos", "atsame70q21b_demo", "rebuild.sh"),
        "peripherals": "L1 Cache & TCM, XDMAC Linked-Lists, Stereo DACC (2 MSPS), PWM0 Inverter, QSPI XIP, MPU 16-reg"
    },
    "rx66n": {
        "id": "rx66n",
        "name": "Renesas RX66N",
        "chip": "R5F566ND",
        "core": "Renesas RXv3 CISC @ 120 MHz",
        "memory": "2048 KB Flash | 512 KB SRAM",
        "color": "#f38ba8",
        "demo_dir": os.path.join(BASE_DIR, "demos", "rx66n_blinky"),
        "qml_script": os.path.join(BASE_DIR, "demos", "rx66n_blinky", "qml_demo.py"),
        "gui_script": os.path.join(BASE_DIR, "demos", "rx66n_blinky", "gui_demo.py"),
        "verify_script": os.path.join(BASE_DIR, "demos", "rx66n_blinky", "verify_full_demo.py"),
        "rebuild_script": os.path.join(BASE_DIR, "demos", "rx66n_blinky", "rebuild.sh"),
        "peripherals": "Fast IRQ 16-Banks, MTU3 3-Phase + POE3 E-Stop, DMACA+DTC, SCI0 16B FIFO, Dual D/A, QSPIC"
    },
    "str710": {
        "id": "str710",
        "name": "ST STR710RZ",
        "chip": "STR710FZ2T6",
        "core": "ARM7TDMI / ARMv4T @ 66 MHz",
        "memory": "256 KB Flash | 64 KB SRAM",
        "color": "#cba6f7",
        "demo_dir": os.path.join(BASE_DIR, "demos", "str710_demo"),
        "qml_script": os.path.join(BASE_DIR, "demos", "str710_demo", "qml_demo.py"),
        "gui_script": os.path.join(BASE_DIR, "demos", "str710_demo", "gui_demo.py"),
        "verify_script": os.path.join(BASE_DIR, "demos", "str710_demo", "verify_full_demo.py"),
        "rebuild_script": os.path.join(BASE_DIR, "demos", "str710_demo", "rebuild.sh"),
        "peripherals": "ARM7 Banked FIQ, EIC Hardware Vectoring (0xFFFFF818), BSPI 10W FIFO, TIM0 PWM (No QSPI/DAC/MPU)"
    }
}

AUDIT_SCRIPT = os.path.join(BASE_DIR, "verify_all_ecosystem_peripherals.py")

def check_simulators():
    qemu_ver = "Unknown"
    renode_ver = "v1.17.0"
    try:
        res = subprocess.run(["qemu-system-arm", "--version"], stdout=subprocess.PIPE, text=True, timeout=2)
        if "version 11.1.3" in res.stdout:
            qemu_ver = "11.1.3"
        elif "version" in res.stdout:
            qemu_ver = res.stdout.splitlines()[0].split("version")[-1].strip().split()[0]
    except Exception:
        pass
    return qemu_ver, renode_ver

# ==============================================================================
# GUI Launcher Class (Tkinter)
# ==============================================================================
def run_gui(auto_action=None):
    import tkinter as tk
    from tkinter import ttk, scrolledtext

    class EcosystemLauncherGUI:
        def __init__(self, root, auto_action=None):
            self.root = root
            self.root.title("MCU Simulation Ecosystem - Unified Control Center (QEMU 11.1.3 / Renode v1.17.0)")
            self.root.geometry("1260x820")
            self.root.configure(bg="#181825")

            self.qemu_ver, self.renode_ver = check_simulators()
            self.selected_target = tk.StringVar(value="k64f")
            self.active_proc = None

            self.setup_ui()
            if auto_action == 'audit':
                self.root.after(800, self.on_run_audit)
            elif auto_action and auto_action.startswith('verify:'):
                tgt = auto_action.split(':')[1]
                self.selected_target.set(tgt)
                self.root.after(800, self.on_run_target_verify)

        def setup_ui(self):
            # 1. Header Frame
            hdr = tk.Frame(self.root, bg="#11111b", pady=12, padx=20)
            hdr.pack(fill=tk.X)

            title_box = tk.Frame(hdr, bg="#11111b")
            title_box.pack(side=tk.LEFT)

            tk.Label(
                title_box,
                text="⚡ MCU SIMULATION ECOSYSTEM",
                font=("Helvetica", 16, "bold"),
                fg="#cdd6f4",
                bg="#11111b"
            ).pack(anchor=tk.W)

            tk.Label(
                title_box,
                text="Multi-Target Virtual Hardware Simulation & Verification Architecture",
                font=("Helvetica", 9),
                fg="#a6adc8",
                bg="#11111b"
            ).pack(anchor=tk.W)

            # Badges Frame
            badges = tk.Frame(hdr, bg="#11111b")
            badges.pack(side=tk.RIGHT)

            q_badge = f"QEMU {self.qemu_ver}"
            r_badge = f"Renode {self.renode_ver}"

            tk.Label(badges, text=q_badge, font=("Consolas", 10, "bold"), fg="#11111b", bg="#89b4fa", padx=8, pady=3).pack(side=tk.LEFT, padx=4)
            tk.Label(badges, text=r_badge, font=("Consolas", 10, "bold"), fg="#11111b", bg="#a6e3a1", padx=8, pady=3).pack(side=tk.LEFT, padx=4)

            # 2. Main Container
            main_cnt = tk.Frame(self.root, bg="#181825", padx=15, pady=10)
            main_cnt.pack(fill=tk.BOTH, expand=True)

            # 2.1 Target Selector Grid (4 Cards)
            cards_frame = tk.LabelFrame(
                main_cnt, text=" Select Active Target MCU Platform ",
                font=("Helvetica", 10, "bold"), fg="#cdd6f4", bg="#1e1e2e", padx=10, pady=10
            )
            cards_frame.pack(fill=tk.X, pady=5)

            col = 0
            for tid, tinfo in TARGETS.items():
                card = tk.Frame(cards_frame, bg="#181825", bd=2, relief=tk.GROOVE, padx=10, pady=8)
                card.grid(row=0, column=col, padx=6, sticky="nsew")
                cards_frame.grid_columnconfigure(col, weight=1)

                rb = tk.Radiobutton(
                    card, text=tinfo["name"], variable=self.selected_target, value=tid,
                    font=("Helvetica", 11, "bold"), fg=tinfo["color"], bg="#181825",
                    selectcolor="#11111b", activebackground="#181825", activeforeground=tinfo["color"]
                )
                rb.pack(anchor=tk.W)

                tk.Label(card, text=f"Chip: {tinfo['chip']}", font=("Consolas", 8, "bold"), fg="#bac2de", bg="#181825").pack(anchor=tk.W)
                tk.Label(card, text=tinfo["core"], font=("Helvetica", 8), fg="#a6adc8", bg="#181825").pack(anchor=tk.W)
                tk.Label(card, text=tinfo["memory"], font=("Consolas", 8), fg="#9399b2", bg="#181825").pack(anchor=tk.W)
                
                # Peripherals preview
                tk.Label(card, text=tinfo["peripherals"], font=("Helvetica", 7, "italic"), fg="#fab387", bg="#181825", wraplength=210, justify=tk.LEFT).pack(anchor=tk.W, pady=(4, 0))

                col += 1

            # 2.2 Action Control Toolbar
            actions_frame = tk.Frame(main_cnt, bg="#181825", pady=10)
            actions_frame.pack(fill=tk.X)

            launch_qml_btn = tk.Button(
                actions_frame, text="✨ Launch QML Silicon Lab",
                font=("Helvetica", 10, "bold"), bg="#cba6f7", fg="#11111b",
                activebackground="#f5c2e7", activeforeground="#11111b",
                padx=14, pady=6, bd=0, cursor="hand2", command=self.on_launch_qml
            )
            launch_qml_btn.pack(side=tk.LEFT, padx=5)

            launch_btn = tk.Button(
                actions_frame, text="🖥️ Tkinter GUI",
                font=("Helvetica", 9), bg="#45475a", fg="#cdd6f4",
                activebackground="#585b70", activeforeground="#cdd6f4",
                padx=10, pady=6, bd=0, cursor="hand2", command=self.on_launch_gui
            )
            launch_btn.pack(side=tk.LEFT, padx=5)

            verify_btn = tk.Button(
                actions_frame, text="⚡ Run Target Verification",
                font=("Helvetica", 10, "bold"), bg="#a6e3a1", fg="#11111b",
                activebackground="#94e2d5", activeforeground="#11111b",
                padx=12, pady=6, bd=0, cursor="hand2", command=self.on_run_target_verify
            )
            verify_btn.pack(side=tk.LEFT, padx=5)

            rebuild_btn = tk.Button(
                actions_frame, text="🔨 Rebuild Target Firmware",
                font=("Helvetica", 10, "bold"), bg="#fab387", fg="#11111b",
                activebackground="#f9e2af", activeforeground="#11111b",
                padx=12, pady=6, bd=0, cursor="hand2", command=self.on_rebuild_firmware
            )
            rebuild_btn.pack(side=tk.LEFT, padx=5)

            audit_btn = tk.Button(
                actions_frame, text=f"🌟 Audit All Peripherals ({len(TARGETS)} MCUs)",
                font=("Helvetica", 10, "bold"), bg="#cba6f7", fg="#11111b",
                activebackground="#f5c2e7", activeforeground="#11111b",
                padx=14, pady=6, bd=0, cursor="hand2", command=self.on_run_audit
            )
            audit_btn.pack(side=tk.LEFT, padx=12)

            clear_btn = tk.Button(
                actions_frame, text="🧹 Clear Log",
                font=("Helvetica", 9), bg="#313244", fg="#cdd6f4",
                activebackground="#45475a", activeforeground="#cdd6f4",
                padx=8, pady=6, bd=0, cursor="hand2", command=self.clear_console
            )
            clear_btn.pack(side=tk.RIGHT, padx=5)

            # 2.3 Live Integrated Console Frame
            console_frame = tk.LabelFrame(
                main_cnt, text=" Unified Command & Telemetry Console ",
                font=("Helvetica", 10, "bold"), fg="#f9e2af", bg="#1e1e2e", padx=10, pady=10
            )
            console_frame.pack(fill=tk.BOTH, expand=True, pady=5)

            self.console = scrolledtext.ScrolledText(
                console_frame, bg="#11111b", fg="#cdd6f4", font=("Consolas", 10),
                insertbackground="#cdd6f4", relief=tk.FLAT
            )
            self.console.pack(fill=tk.BOTH, expand=True)

            self.console.tag_config("hdr", foreground="#89b4fa", font=("Consolas", 10, "bold"))
            self.console.tag_config("pass", foreground="#a6e3a1", font=("Consolas", 10, "bold"))
            self.console.tag_config("fail", foreground="#f38ba8", font=("Consolas", 10, "bold"))
            self.console.tag_config("info", foreground="#fab387")
            self.console.tag_config("cmd", foreground="#cba6f7", font=("Consolas", 10, "bold"))

            # 3. Bottom Status Bar
            self.status_bar = tk.Label(
                self.root,
                text=f"Ready. QEMU: {self.qemu_ver} | Renode: {self.renode_ver} | Ready to execute simulations.",
                font=("Helvetica", 9), fg="#6c7086", bg="#11111b", anchor=tk.W, padx=15, pady=4
            )
            self.status_bar.pack(fill=tk.X, side=tk.BOTTOM)

            self.log_header()

        def log_header(self):
            msg = (
                "===================================================================================\n"
                "               MCU SIMULATION ECOSYSTEM - UNIFIED CONTROL CENTER                   \n"
                f"       Supported Emulators: QEMU {self.qemu_ver} & Renode {self.renode_ver}        \n"
                "===================================================================================\n"
                " Select an MCU target above and click a task to launch simulation or verify hardware.\n\n"
            )
            self.append_log(msg, "hdr")

        def append_log(self, text, tag="normal"):
            self.console.insert(tk.END, text, tag)
            self.console.see(tk.END)

        def clear_console(self):
            self.console.delete("1.0", tk.END)
            self.log_header()

        def run_async_cmd(self, cmd, desc, cwd=None):
            def worker():
                self.append_log(f"\n[RUNNING] {desc}\n", "cmd")
                self.append_log(f"$ {' '.join(cmd)}\n\n", "cmd")
                self.status_bar.config(text=f"Status: Running {desc}...")

                start_t = time.time()
                proc = subprocess.Popen(
                    cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, cwd=cwd, bufsize=1
                )
                self.active_proc = proc

                for line in proc.stdout:
                    tag = "normal"
                    if "PASS" in line or "100%" in line or "passed" in line.lower():
                        tag = "pass"
                    elif "FAIL" in line or "Error" in line:
                        tag = "fail"
                    elif "===" in line or ">>>" in line:
                        tag = "hdr"
                    elif "[*]" in line or "Chip:" in line:
                        tag = "info"
                    self.root.after(0, self.append_log, line, tag)

                proc.wait()
                elapsed = time.time() - start_t
                status_txt = "SUCCESS" if proc.returncode == 0 else f"FAILED (exit {proc.returncode})"
                tag = "pass" if proc.returncode == 0 else "fail"
                self.root.after(0, self.append_log, f"\n[COMPLETED] {desc} -> {status_txt} ({elapsed:.2f}s)\n\n", tag)
                self.root.after(0, lambda: self.status_bar.config(text=f"Ready. Last task: {desc} ({status_txt})"))

            thread = threading.Thread(target=worker, daemon=True)
            thread.start()

        def on_launch_qml(self):
            target = TARGETS[self.selected_target.get()]
            qml_script = target.get("qml_script")
            if qml_script and os.path.exists(qml_script):
                self.append_log(f"\n[LAUNCHING QML LAB] {target['name']} QML Silicon Lab ({qml_script})\n", "cmd")
                subprocess.Popen([sys.executable, qml_script], cwd=target["demo_dir"])
                self.status_bar.config(text=f"Launched {target['name']} QML Silicon Lab.")
            else:
                self.append_log(f"\n[ERROR] QML script not found for {target['name']}\n", "fail")

        def on_launch_gui(self):
            target = TARGETS[self.selected_target.get()]
            gui_script = target["gui_script"]
            self.append_log(f"\n[LAUNCHING GUI] {target['name']} Dashboard ({gui_script})\n", "cmd")
            subprocess.Popen([sys.executable, gui_script], cwd=target["demo_dir"])
            self.status_bar.config(text=f"Launched {target['name']} GUI Dashboard.")

        def on_run_target_verify(self):
            target = TARGETS[self.selected_target.get()]
            self.run_async_cmd([sys.executable, target["verify_script"]], f"{target['name']} Cross-Simulation Verification", cwd=target["demo_dir"])

        def on_rebuild_firmware(self):
            target = TARGETS[self.selected_target.get()]
            self.run_async_cmd(["bash", target["rebuild_script"]], f"Rebuild {target['name']} Firmware", cwd=target["demo_dir"])

        def on_run_audit(self):
            self.run_async_cmd([sys.executable, AUDIT_SCRIPT], "Full Ecosystem Master Peripheral Audit", cwd=BASE_DIR)

    root = tk.Tk()
    app = EcosystemLauncherGUI(root, auto_action=auto_action)
    root.mainloop()

# ==============================================================================
# CLI Entrypoint
# ==============================================================================
def main():
    parser = argparse.ArgumentParser(description="MCU Simulation Ecosystem - Unified Launcher & Control Center")
    parser.add_argument("--audit", action="store_true", help="Run full peripheral audit across all MCUs in QEMU 11.1.3 & Renode v1.17.0")
    parser.add_argument("--verify", choices=list(TARGETS.keys()), help="Run cross-simulation verification for specific target")
    parser.add_argument("--rebuild", choices=list(TARGETS.keys()), help="Rebuild firmware for specific target")
    parser.add_argument("--qml", choices=list(TARGETS.keys()), help="Launch modern PySide6 + QML Silicon Lab for specific target")
    parser.add_argument("--gui", choices=list(TARGETS.keys()), help="Launch interactive Tkinter GUI dashboard for specific target")
    parser.add_argument("--cli", action="store_true", help="Force CLI mode even if DISPLAY is available")
    parser.add_argument("--auto-audit", action="store_true", help="Launch GUI and automatically start full peripheral audit")
    parser.add_argument("--auto-verify", choices=list(TARGETS.keys()), help="Launch GUI and automatically verify target")

    args = parser.parse_args()

    qemu_ver, renode_ver = check_simulators()
    print("=" * 70)
    print("      MCU SIMULATION ECOSYSTEM - CONTROL CENTER")
    print(f"      QEMU Version   : {qemu_ver}")
    print(f"      Renode Version : {renode_ver}")
    print("=" * 70)

    if args.audit:
        print("\n🚀 Executing Master Peripheral Audit...\n")
        res = subprocess.run([sys.executable, AUDIT_SCRIPT], cwd=BASE_DIR)
        sys.exit(res.returncode)

    if args.verify:
        target = TARGETS[args.verify]
        print(f"\n🚀 Running Verification for {target['name']}...\n")
        res = subprocess.run([sys.executable, target["verify_script"]], cwd=target["demo_dir"])
        sys.exit(res.returncode)

    if args.rebuild:
        target = TARGETS[args.rebuild]
        print(f"\n🔨 Rebuilding Firmware for {target['name']}...\n")
        res = subprocess.run(["bash", target["rebuild_script"]], cwd=target["demo_dir"])
        sys.exit(res.returncode)

    if args.qml:
        target = TARGETS[args.qml]
        qml_script = target.get("qml_script")
        print(f"\n✨ Launching QML Silicon Lab for {target['name']}...\n")
        proc = subprocess.Popen([sys.executable, qml_script], cwd=target["demo_dir"])
        proc.wait()
        sys.exit(0)

    if args.gui:
        target = TARGETS[args.gui]
        print(f"\n🚀 Launching GUI Dashboard for {target['name']}...\n")
        proc = subprocess.Popen([sys.executable, target["gui_script"]], cwd=target["demo_dir"])
        proc.wait()
        sys.exit(0)

    # Default: If DISPLAY is set and not --cli, launch graphical control center
    if os.environ.get("DISPLAY") and not args.cli:
        auto_action = 'audit' if args.auto_audit else (f'verify:{args.auto_verify}' if args.auto_verify else None)
        run_gui(auto_action=auto_action)
    else:
        print("\nAvailable Targets:")
        for tid, tinfo in TARGETS.items():
            print(f"  - {tid:<10}: {tinfo['name']:<22} | {tinfo['chip']:<16} | {tinfo['core']}")
        print("\nUse --audit, --verify <target>, --rebuild <target>, or run in desktop environment for GUI.\n")

if __name__ == "__main__":
    main()
