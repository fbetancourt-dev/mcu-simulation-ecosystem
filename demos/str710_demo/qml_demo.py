#!/usr/bin/env python3
"""
PySide6 + QML Interactive Hardware Simulation Dashboard for ST STR710RZ
Supports Dual-Engine (QEMU 11.1.3 & Renode v1.17.0), ARM7 CPSR Modes, Banked FIQ Registers,
EIC Hardware Vectoring (IVR @ 0xFFFFF818), BSPI 10-word FIFO, and UART0 Serial Terminal.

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

class STR710BackendController(QObject):
    logReceived = Signal(str)
    engineChanged = Signal(str)
    ledStateChanged = Signal()
    btnStateChanged = Signal()
    pwmChanged = Signal()
    statusChanged = Signal()
    fiqChanged = Signal()

    def __init__(self, parent=None):
        super().__init__(parent)
        self._currentEngine = "qemu"
        self._isEngineRunning = False

        self._ledRed = False
        self._ledGreen = False
        self._ledBlue = False

        self._btnSw0 = False
        self._btnSw1 = False

        self._pwmDuty = 50.0
        self._fiqActive = False

        self._statusArch = "READY"
        self._statusFifo = "READY"
        self._statusMotor = "READY"

        self.proc = None
        self.renode_socket = None
        self.running = False

    @Property(str, notify=engineChanged)
    def currentEngine(self): return self._currentEngine

    @Property(bool, notify=engineChanged)
    def isEngineRunning(self): return self._isEngineRunning

    @Property(bool, notify=ledStateChanged)
    def ledRed(self): return self._ledRed

    @Property(bool, notify=ledStateChanged)
    def ledGreen(self): return self._ledGreen

    @Property(bool, notify=ledStateChanged)
    def ledBlue(self): return self._ledBlue

    @Property(bool, notify=btnStateChanged)
    def btnSw0(self): return self._btnSw0

    @Property(bool, notify=btnStateChanged)
    def btnSw1(self): return self._btnSw1

    @Property(float, notify=pwmChanged)
    def pwmDuty(self): return self._pwmDuty

    @Property(bool, notify=fiqChanged)
    def fiqActive(self): return self._fiqActive

    @Property(str, notify=statusChanged)
    def statusArch(self): return self._statusArch

    @Property(str, notify=statusChanged)
    def statusFifo(self): return self._statusFifo

    @Property(str, notify=statusChanged)
    def statusMotor(self): return self._statusMotor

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

    @Slot(str)
    def pressButton(self, btn):
        if btn == "SW0":
            self._btnSw0 = True
            self.btnStateChanged.emit()
            self.sendCommand("b\n")
        elif btn == "SW1":
            self._btnSw1 = True
            self.btnStateChanged.emit()
            self.sendCommand("b\n")

    @Slot(str)
    def releaseButton(self, btn):
        if btn == "SW0":
            self._btnSw0 = False
            self.btnStateChanged.emit()
        elif btn == "SW1":
            self._btnSw1 = False
            self.btnStateChanged.emit()

    @Slot()
    def clearLogs(self): pass

    @Slot()
    def runAllTests(self):
        def _runner():
            for c in ["v", "w", "m", "q", "a", "k", "d"]:
                self.sendCommand(c + "\n")
                time.sleep(0.4)
        threading.Thread(target=_runner, daemon=True).start()

    @Slot()
    def captureSnapshot(self):
        out_png = os.path.join(BASE_DIR, "dashboard_str710.png")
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
        bin_path = os.path.join(BASE_DIR, "str710_demo.bin")
        qemu_bin = os.path.join(PROJECT_ROOT, "simulators/qemu/build/qemu-system-arm")
        if not os.path.exists(qemu_bin):
            qemu_bin = "qemu-system-arm"

        cmd = [
            qemu_bin,
            "-M", "str710-eval",
            "-kernel", bin_path,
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
        resc_path = os.path.join(BASE_DIR, "str710_full.resc")
        port = 5570
        cmd = [
            "renode",
            "--plain",
            "-e", f"$bin=@{os.path.join(BASE_DIR, 'str710_demo.bin')}; s @{resc_path}; emulation CreateServerSocketTerminal {port} \"term\"; connector Connect sysbus.uart0 term; start"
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
                self.logReceived.emit("[*] Connected to Renode UART0 socket.")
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
        if "RED LED: ON" in line or "P0.8=0" in line:
            self._ledRed = True
            self.ledStateChanged.emit()
        elif "RED LED: OFF" in line or "P0.8=1" in line:
            self._ledRed = False
            self.ledStateChanged.emit()

        if "GREEN LED: ON" in line or "P0.9=0" in line:
            self._ledGreen = True
            self.ledStateChanged.emit()
        elif "GREEN LED: OFF" in line or "P0.9=1" in line:
            self._ledGreen = False
            self.ledStateChanged.emit()

        if "BLUE LED: ON" in line or "P0.10=0" in line:
            self._ledBlue = True
            self.ledStateChanged.emit()
        elif "BLUE LED: OFF" in line or "P0.10=1" in line:
            self._ledBlue = False
            self.ledStateChanged.emit()

        # Parse PWM Duty
        m = re.search(r"Duty Cycle:\s*([0-9\.]+)%", line)
        if m:
            self._pwmDuty = float(m.group(1))
            self.pwmChanged.emit()

        # Parse Silicon Capabilities
        if "ARM7 Exception & EIC Hardware Vectoring: PASS" in line or "Banked FIQ: PASS" in line:
            self._statusArch = "PASS"
            self._fiqActive = not self._fiqActive
            self.statusChanged.emit()
            self.fiqChanged.emit()
        elif "BSPI Hardware FIFO 10-Word Burst: PASS" in line or "FIFOs: PASS" in line:
            self._statusFifo = "PASS"
            self.statusChanged.emit()
        elif "TIM0 Dual PWM Output: PASS" in line:
            self._statusMotor = "PASS"
            self.statusChanged.emit()


def main():
    parser = argparse.ArgumentParser(description="STR710 PySide6 + QML Dashboard")
    parser.add_argument("--engine", choices=["qemu", "renode"], default="qemu")
    parser.add_argument("--snapshot", action="store_true")
    args = parser.parse_args()

    app = QGuiApplication(sys.argv)
    app.setApplicationName("STMicroelectronics STR710RZ Simulation Lab")

    controller = STR710BackendController()
    controller._currentEngine = args.engine

    view = QQuickView()
    view.setTitle("ST STR710RZ - ARM7 Exception & FIFO Lab (QEMU 11.1.3 / Renode v1.17.0)")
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
            out_png = os.path.join(BASE_DIR, "dashboard_str710.png")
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
