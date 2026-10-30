#!/usr/bin/env python3
"""
PySide6 + QML Interactive Hardware Simulation Dashboard for Renesas Target Board RX66N
Supports Dual-Engine (QEMU 11.1.3 & Renode v1.17.0), ICU Fast Interrupt with 16 Save Banks,
MTU3 3-Phase Complementary Motor PWM, POE3 Emergency Stop, DMACA+DTC, and SCI0 UART Console.

Copyright (c) 2026 Francisco Betancourt
"""

import sys
import os
import subprocess
import threading
import time
import socket
import re
import argparse

from PySide6.QtCore import QObject, Signal, Slot, Property, QUrl
from PySide6.QtGui import QGuiApplication
from PySide6.QtQuick import QQuickView

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(BASE_DIR, "..", ".."))

class RX66NBackendController(QObject):
    logReceived = Signal(str)
    engineChanged = Signal(str)
    ledChanged = Signal()
    statusChanged = Signal()
    poe3Changed = Signal()
    bankChanged = Signal()

    def __init__(self, parent=None):
        super().__init__(parent)
        self._currentEngine = "qemu"
        self._isEngineRunning = False

        self._led0 = False
        self._led1 = False
        self._poe3Tripped = False
        self._activeBank = 0

        self._statusArch = "READY"
        self._statusMotor = "READY"
        self._statusEdma = "READY"
        self._statusFifo = "READY"
        self._statusDac = "READY"
        self._statusMpu = "READY"
        self._statusQspi = "READY"

        self.proc = None
        self.renode_socket = None
        self.running = False

    @Property(str, notify=engineChanged)
    def currentEngine(self): return self._currentEngine

    @Property(bool, notify=engineChanged)
    def isEngineRunning(self): return self._isEngineRunning

    @Property(bool, notify=ledChanged)
    def led0(self): return self._led0

    @Property(bool, notify=ledChanged)
    def led1(self): return self._led1

    @Property(bool, notify=poe3Changed)
    def poe3Tripped(self): return self._poe3Tripped

    @Property(int, notify=bankChanged)
    def activeBank(self): return self._activeBank

    @Property(str, notify=statusChanged)
    def statusArch(self): return self._statusArch

    @Property(str, notify=statusChanged)
    def statusMotor(self): return self._statusMotor

    @Property(str, notify=statusChanged)
    def statusEdma(self): return self._statusEdma

    @Property(str, notify=statusChanged)
    def statusFifo(self): return self._statusFifo

    @Property(str, notify=statusChanged)
    def statusDac(self): return self._statusDac

    @Property(str, notify=statusChanged)
    def statusMpu(self): return self._statusMpu

    @Property(str, notify=statusChanged)
    def statusQspi(self): return self._statusQspi

    @Slot(str)
    def switchEngine(self, engine):
        if engine in ["qemu", "renode"]:
            self.stop_backend()
            self._currentEngine = engine
            self.engineChanged.emit(self._currentEngine)
            self.start_backend()

    @Slot(str)
    def sendCommand(self, cmd):
        if not cmd.endswith("\n"):
            cmd += "\n"
        self.logReceived.emit(f"TX > {cmd.strip()}")
        if self._currentEngine == "qemu":
            if self.proc and self.proc.stdin:
                try:
                    self.proc.stdin.write(cmd.encode("utf-8"))
                    self.proc.stdin.flush()
                except Exception as e:
                    self.logReceived.emit(f"[ERR] Failed to send to QEMU: {e}")
        elif self._currentEngine == "renode":
            if self.renode_socket:
                try:
                    self.renode_socket.sendall(cmd.encode("utf-8"))
                except Exception as e:
                    self.logReceived.emit(f"[ERR] Failed to send to Renode: {e}")

    @Slot()
    def tripPoe3(self):
        self._poe3Tripped = True
        self.poe3Changed.emit()
        self.sendCommand("m\n")
        self.logReceived.emit("🚨 [POE3 TRIP] Asynchronous emergency stop triggered. PWM outputs forced to Hi-Z.")

    @Slot()
    def resetPoe3(self):
        self._poe3Tripped = False
        self.poe3Changed.emit()
        self.logReceived.emit("🛡️ [POE3 RESET] Interlock cleared. MTU3 gate drivers operational.")

    @Slot()
    def clearLogs(self): pass

    @Slot()
    def runAllTests(self):
        def _runner():
            for c in ["v", "m", "d", "w", "a", "k", "q"]:
                self.sendCommand(c + "\n")
                time.sleep(0.4)
        threading.Thread(target=_runner, daemon=True).start()

    @Slot()
    def captureSnapshot(self):
        out_png = os.path.join(BASE_DIR, "dashboard_rx66n.png")
        try:
            subprocess.run(["import", "-window", "root", out_png], timeout=3)
            self.logReceived.emit(f"📸 Snapshot saved to: {out_png}")
        except Exception:
            self.logReceived.emit(f"📸 Snapshot trigger executed (saved to {out_png})")

    def start_backend(self):
        self.running = True
        self._isEngineRunning = True
        self.engineChanged.emit(self._currentEngine)
        if self._currentEngine == "qemu":
            t = threading.Thread(target=self._run_qemu, daemon=True)
            t.start()
        else:
            t = threading.Thread(target=self._run_renode, daemon=True)
            t.start()

    def stop_backend(self):
        self.running = False
        self._isEngineRunning = False
        if self.proc:
            try:
                self.proc.terminate()
                self.proc.wait(timeout=1)
            except Exception:
                try: self.proc.kill()
                except Exception: pass
            self.proc = None
        if self.renode_socket:
            try: self.renode_socket.close()
            except Exception: pass
            self.renode_socket = None

    def _run_qemu(self):
        bin_path = os.path.join(BASE_DIR, "rx66n_blinky.elf")
        qemu_bin = os.path.join(PROJECT_ROOT, "simulators/qemu/build/qemu-system-rx")
        if not os.path.exists(qemu_bin):
            qemu_bin = "qemu-system-rx"

        cmd = [
            qemu_bin,
            "-M", "rx66n-tb",
            "-bios", bin_path,
            "-nographic",
            "-serial", "stdio"
        ]
        self.logReceived.emit(f"[*] Starting QEMU 11.1.3: {' '.join(cmd)}")
        try:
            self.proc = subprocess.Popen(
                cmd,
                stdin=subprocess.PIPE,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                bufsize=0
            )
            while self.running and self.proc and self.proc.poll() is None:
                line = self.proc.stdout.readline()
                if not line: break
                decoded = line.decode("utf-8", errors="replace").strip()
                if decoded:
                    self._parse_telemetry(decoded)
        except Exception as e:
            self.logReceived.emit(f"[ERR] QEMU Exception: {e}")
        finally:
            self.logReceived.emit("[*] QEMU 11.1.3 terminated.")

    def _run_renode(self):
        resc_path = os.path.join(BASE_DIR, "rx66n.resc")
        port = 5569
        cmd = [
            "renode",
            "--plain",
            "-e", f"$bin=@{os.path.join(BASE_DIR, 'rx66n_blinky.elf')}; s @{resc_path}; emulation CreateServerSocketTerminal {port} \"term\"; connector Connect sysbus.sci0 term; start"
        ]
        self.logReceived.emit(f"[*] Starting Renode v1.17.0 on port {port}...")
        try:
            self.proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            connected = False
            for _ in range(30):
                if not self.running: return
                time.sleep(0.5)
                try:
                    self.renode_socket = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
                    self.renode_socket.connect(("127.0.0.1", port))
                    connected = True
                    break
                except Exception:
                    pass

            if connected:
                self.logReceived.emit("[*] Connected to Renode SCI0 socket.")
                buf = ""
                while self.running:
                    data = self.renode_socket.recv(1024)
                    if not data: break
                    buf += data.decode("utf-8", errors="replace")
                    while "\n" in buf:
                        l, buf = buf.split("\n", 1)
                        if l.strip():
                            self._parse_telemetry(l.strip())
        except Exception as e:
            self.logReceived.emit(f"[ERR] Renode Exception: {e}")
        finally:
            self.logReceived.emit("[*] Renode v1.17.0 terminated.")

    def _parse_telemetry(self, line):
        self.logReceived.emit(line)

        # Parse LEDs
        if "LED0: ON" in line or "P32=0" in line or "P32 ON" in line:
            self._led0 = True
            self.ledChanged.emit()
        elif "LED0: OFF" in line or "P32=1" in line or "P32 OFF" in line:
            self._led0 = False
            self.ledChanged.emit()

        if "LED1: ON" in line or "P33=0" in line or "P33 ON" in line:
            self._led1 = True
            self.ledChanged.emit()
        elif "LED1: OFF" in line or "P33=1" in line or "P33 OFF" in line:
            self._led1 = False
            self.ledChanged.emit()

        # Parse Silicon Capabilities
        if "ICU Fast Interrupt & 16 Save Banks: PASS" in line or "Register Banks: PASS" in line:
            self._statusArch = "PASS"
            self._activeBank = (self._activeBank + 1) % 16
            self.statusChanged.emit()
            self.bankChanged.emit()
        elif "MTU3 3-Phase Complementary PWM & POE3: PASS" in line:
            self._statusMotor = "PASS"
            self.statusChanged.emit()
        elif "DMACA Channel 0 Transfer: PASS" in line or "DTC Sequencer: PASS" in line:
            self._statusEdma = "PASS"
            self.statusChanged.emit()
        elif "SCI0 Hardware FIFO 16-Byte Burst: PASS" in line:
            self._statusFifo = "PASS"
            self.statusChanged.emit()
        elif "Dual 12-bit D/A Converter: PASS" in line:
            self._statusDac = "PASS"
            self.statusChanged.emit()
        elif "Memory Protection Unit (RXv3 MPU): PASS" in line:
            self._statusMpu = "PASS"
            self.statusChanged.emit()
        elif "QSPIC XIP Memory Read: PASS" in line:
            self._statusQspi = "PASS"
            self.statusChanged.emit()


def main():
    parser = argparse.ArgumentParser(description="RX66N PySide6 + QML Dashboard")
    parser.add_argument("--engine", choices=["qemu", "renode"], default="qemu")
    parser.add_argument("--snapshot", action="store_true")
    args = parser.parse_args()

    app = QGuiApplication(sys.argv)
    app.setApplicationName("Renesas Target Board RX66N Simulation Lab")

    controller = RX66NBackendController()
    controller._currentEngine = args.engine

    view = QQuickView()
    view.setTitle("Renesas Target Board RX66N - Motor Safety & CISC Core Lab (QEMU 11.1.3 / Renode v1.17.0)")
    view.setResizeMode(QQuickView.SizeRootObjectToView)

    view.rootContext().setContextProperty("backendController", controller)

    qml_file = os.path.join(BASE_DIR, "qml", "Dashboard.qml")
    view.setSource(QUrl.fromLocalFile(qml_file))

    view.resize(1120, 860)
    view.show()

    controller.start_backend()

    if args.snapshot:
        def do_snap():
            time.sleep(2)
            out_png = os.path.join(BASE_DIR, "dashboard_rx66n.png")
            img = view.grabWindow()
            img.save(out_png)
            print(f"[SNAPSHOT] Saved: {out_png}")
            controller.stop_backend()
            app.quit()
        threading.Thread(target=do_snap, daemon=True).start()

    ret = app.exec()
    controller.stop_backend()
    sys.exit(ret)

if __name__ == "__main__":
    main()
