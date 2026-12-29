"""Swappable Renode CPU & Peripheral TCP Bridge (decoupled from UI modules)."""

import os
import socket
import subprocess
import tempfile
import threading
import time
from pathlib import Path
from typing import List, Optional

from PySide6.QtCore import QObject, Signal, Slot


class RenodeCpuBridge(QObject):
    """Launches Renode headless for a chosen CPU/platform/ROM and streams UART bytes."""

    uart_rx = Signal(bytes)
    status_changed = Signal(str)

    def __init__(self, repo_root: Path, parent=None):
        super().__init__(parent)
        self.repo_root = Path(repo_root)
        self.renode_bin = self._find_renode()
        self._proc: Optional[subprocess.Popen] = None
        self._mon_sock: Optional[socket.socket] = None
        self._uart_sock: Optional[socket.socket] = None
        self._stop_event = threading.Event()
        self._tmpdir: Optional[tempfile.TemporaryDirectory] = None

    @staticmethod
    def _find_renode() -> str:
        for candidate in (
            Path.home() / ".local/bin/renode",
            Path.home() / "Applications/renode/renode",
        ):
            if candidate.exists():
                return str(candidate)
        return "renode"

    @staticmethod
    def _free_port() -> int:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
            s.bind(("127.0.0.1", 0))
            return s.getsockname()[1]

    @staticmethod
    def _wait_port(port: int, timeout: float = 15.0) -> socket.socket:
        deadline = time.time() + timeout
        while time.time() < deadline:
            try:
                return socket.create_connection(("127.0.0.1", port), timeout=1.0)
            except OSError:
                time.sleep(0.1)
        raise TimeoutError(f"Renode port {port} did not open")

    def start(
        self,
        cpu_class: str,
        cpu_type: str,
        cs_includes: List[str],
        rom_path: str,
        rom_addr: int = 0xFF00,
        pia_class: str = "Miscellaneous.Mc6821Pia",
        pia_addr: int = 0xD000,
    ):
        self.stop()
        self._stop_event.clear()
        self._tmpdir = tempfile.TemporaryDirectory()
        mon_port = self._free_port()
        uart_port = self._free_port()

        repl_path = Path(self._tmpdir.name) / "machine.repl"
        repl_path.write_text(
            f'cpu: {cpu_class} @ sysbus\n'
            f'    cpuType: "{cpu_type}"\n\n'
            f'ram: Memory.MappedMemory @ sysbus 0x0000\n'
            f'    size: 0x8000\n\n'
            f'pia: {pia_class} @ sysbus 0x{pia_addr:04X}\n\n'
            f'rom: Memory.MappedMemory @ sysbus 0x{rom_addr:04X}\n'
            f'    size: 0x0100\n',
            encoding="utf-8",
        )

        resc_path = Path(self._tmpdir.name) / "boot.resc"
        inc_lines = "\n".join(f"include @{inc}" for inc in cs_includes)
        resc_path.write_text(
            f'using sysbus\n'
            f'mach create "Modular-6502-System"\n'
            f'{inc_lines}\n'
            f'machine LoadPlatformDescription @{repl_path}\n'
            f'sysbus LoadBinary @{rom_path} 0x{rom_addr:04X}\n'
            f'emulation CreateServerSocketTerminal {uart_port} "term" false\n'
            f'connector Connect pia term\n',
            encoding="utf-8",
        )

        self.status_changed.emit(f"Starting Renode ({cpu_type})...")
        self._proc = subprocess.Popen(
            [self.renode_bin, "--disable-xwt", "--port", str(mon_port), "-e", f"include @{resc_path}; start"],
            cwd=str(self.repo_root),
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
        )

        def _connect_worker():
            try:
                self._mon_sock = self._wait_port(mon_port, 20.0)
                self._uart_sock = self._wait_port(uart_port, 25.0)
                self._uart_sock.settimeout(0.1)
                self.status_changed.emit(f"ONLINE: {cpu_type} @ 1.0 MHz + MC6821 PIA")
                while not self._stop_event.is_set():
                    try:
                        chunk = self._uart_sock.recv(4096)
                        if chunk:
                            self.uart_rx.emit(chunk)
                        else:
                            break
                    except socket.timeout:
                        continue
            except Exception as exc:
                self.status_changed.emit(f"Bridge error: {exc}")

        threading.Thread(target=_connect_worker, daemon=True).start()

    @Slot(bytes)
    def send_uart(self, data: bytes):
        if self._uart_sock:
            try:
                self._uart_sock.sendall(data)
            except OSError:
                pass

    @Slot()
    def reset_machine(self):
        if self._mon_sock:
            try:
                self._mon_sock.sendall(b"machine Reset\nstart\n")
                self.status_changed.emit("Hardware RESET pulsed")
            except OSError:
                pass

    def load_binary(self, rel_path: str, addr: int):
        if self._mon_sock:
            try:
                cmd = f"pause\nsysbus LoadBinary @{rel_path} 0x{addr:04X}\nstart\n".encode("ascii")
                self._mon_sock.sendall(cmd)
                self.status_changed.emit(f"Loaded {rel_path} @ ${addr:04X}")
            except OSError:
                pass

    def stop(self):
        self._stop_event.set()
        for sock in (self._uart_sock, self._mon_sock):
            if sock:
                try:
                    sock.close()
                except OSError:
                    pass
        self._uart_sock = None
        self._mon_sock = None
        if self._proc:
            self._proc.terminate()
            try:
                self._proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                self._proc.kill()
            self._proc = None
        if self._tmpdir:
            self._tmpdir.cleanup()
            self._tmpdir = None
