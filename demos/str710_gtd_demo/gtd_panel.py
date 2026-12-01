#!/usr/bin/env python3
"""
Visual UC1608 240x128 LCD & 3x4 GTD Keypad Panel for Renode STR710 Simulation.
Connects to UC1608_Parallel TCP bridge (default 127.0.0.1:12390).
"""

import argparse
import socket
import tkinter as tk
from tkinter import ttk

LCD_WIDTH = 240
LCD_HEIGHT = 128
LCD_PAGES = LCD_HEIGHT // 8
VRAM_SIZE = LCD_WIDTH * LCD_PAGES
FRAME_PACKET_SIZE = 4 + VRAM_SIZE

KEY_LAYOUT = [
    [("F1", 0, 0), ("F2", 1, 0), ("DOWN", 2, 0)],
    [("MENU", 0, 1), ("F3", 1, 1), ("EQUAL", 2, 1)],
    [("DFST", 0, 2), ("ALARM", 1, 2), ("UP", 2, 2)],
    [("SS/CONT", 0, 3), ("F4", 1, 3), None],
]

PALETTES = {
    "Industrial Blue": ((22, 62, 130), (225, 240, 255)),
    "Classic Green": ((154, 184, 120), (24, 38, 18)),
    "Monochrome": ((242, 244, 247), (22, 24, 28)),
}


def recv_exact(sock: socket.socket, n: int) -> bytes:
    buf = bytearray()
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("Socket closed")
        buf.extend(chunk)
    return bytes(buf)


class GTDPanelApp:
    def __init__(self, root: tk.Tk, host: str, port: int, scale: int) -> None:
        self.root = root
        self.host = host
        self.port = port
        self.scale = scale
        self.sock: socket.socket | None = None
        self.last_payload: bytes | None = None
        self.palette_name = tk.StringVar(value="Industrial Blue")
        self.status_var = tk.StringVar(value=f"Connecting to {host}:{port}...")

        self.root.title("STR710 GTD 1.5 — UC1608 240x128 & Keypad")
        self.root.resizable(False, False)
        self.root.configure(bg="#1e222a")

        self._build_ui()
        self.root.protocol("WM_DELETE_WINDOW", self._on_close)
        self._poll_loop()

    def _build_ui(self) -> None:
        outer = tk.Frame(self.root, bg="#1e222a", padx=14, pady=12)
        outer.pack(fill=tk.BOTH, expand=True)

        header = tk.Frame(outer, bg="#1e222a")
        header.pack(fill=tk.X, pady=(0, 8))

        tk.Label(
            header,
            text="GTD 1.5 DISPLAY (UC1608 240x128)",
            fg="#e6edf3",
            bg="#1e222a",
            font=("TkDefaultFont", 11, "bold"),
        ).pack(side=tk.LEFT)

        palette_menu = ttk.Combobox(
            header,
            textvariable=self.palette_name,
            values=list(PALETTES.keys()),
            state="readonly",
            width=16,
        )
        palette_menu.pack(side=tk.RIGHT)
        palette_menu.bind("<<ComboboxSelected>>", lambda _e: self._force_redraw())

        bezel = tk.Frame(outer, bg="#0d1117", bd=4, relief=tk.SUNKEN)
        bezel.pack(pady=(0, 10))

        self.lcd_label = tk.Label(bezel, bg="#0d1117", bd=0)
        self.lcd_label.pack()

        self.photo = tk.PhotoImage(width=LCD_WIDTH * self.scale, height=LCD_HEIGHT * self.scale)
        self.lcd_label.configure(image=self.photo)

        keypad_frame = tk.LabelFrame(
            outer,
            text=" GTD 3x4 Matrix Keypad (IOPORT1) ",
            fg="#9da7b3",
            bg="#1e222a",
            padx=10,
            pady=8,
        )
        keypad_frame.pack(fill=tk.X, pady=(0, 8))

        for r_idx, row in enumerate(KEY_LAYOUT):
            keypad_frame.grid_rowconfigure(r_idx, weight=1)
            for c_idx, cell in enumerate(row):
                keypad_frame.grid_columnconfigure(c_idx, weight=1)
                if cell is None:
                    continue
                label, col, row_num = cell
                btn = tk.Button(
                    keypad_frame,
                    text=label,
                    width=12,
                    height=2,
                    bg="#2d333b",
                    fg="#f0f6fc",
                    activebackground="#3b82f6",
                    activeforeground="#ffffff",
                    relief=tk.RAISED,
                    bd=2,
                    font=("TkDefaultFont", 9, "bold"),
                )
                btn.grid(row=r_idx, column=c_idx, padx=5, pady=4, sticky="ew")
                btn.bind("<ButtonPress-1>", lambda _e, c=col, r=row_num: self._send_key(c, r, 1))
                btn.bind("<ButtonRelease-1>", lambda _e, c=col, r=row_num: self._send_key(c, r, 0))

        status_bar = tk.Label(
            outer,
            textvariable=self.status_var,
            fg="#8b949e",
            bg="#1e222a",
            anchor="w",
            font=("TkFixedFont", 9),
        )
        status_bar.pack(fill=tk.X)

    def _ensure_connected(self) -> bool:
        if self.sock is not None:
            return True
        try:
            s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            s.settimeout(0.5)
            s.connect((self.host, self.port))
            self.sock = s
            self.status_var.set(f"Connected to Renode UC1608 bridge ({self.host}:{self.port})")
            return True
        except OSError:
            self.sock = None
            self.status_var.set(f"Waiting for Renode on {self.host}:{self.port}...")
            return False

    def _disconnect(self) -> None:
        if self.sock is not None:
            try:
                self.sock.close()
            except OSError:
                pass
            self.sock = None

    def _send_key(self, col: int, row: int, state: int) -> None:
        if not self._ensure_connected():
            return
        try:
            assert self.sock is not None
            self.sock.sendall(f"KEY {col} {row} {state}\n".encode("ascii"))
        except OSError:
            self._disconnect()

    def _force_redraw(self) -> None:
        if self.last_payload is not None:
            self._render_vram(self.last_payload)

    def _render_vram(self, payload: bytes) -> None:
        flags = payload[3]
        display_on = (flags & 0x01) != 0
        inverse = (flags & 0x02) != 0
        all_on = (flags & 0x04) != 0
        vram = payload[4:]

        bg_rgb, fg_rgb = PALETTES[self.palette_name.get()]
        if not display_on:
            fg_rgb = bg_rgb
        elif inverse:
            bg_rgb, fg_rgb = fg_rgb, bg_rgb

        bg_bytes = bytes(bg_rgb)
        fg_bytes = bytes(fg_rgb)

        rgb = bytearray(LCD_WIDTH * LCD_HEIGHT * 3)
        for y in range(LCD_HEIGHT):
            page = y >> 3
            bit = 1 << (y & 7)
            page_off = page * LCD_WIDTH
            row_off = y * LCD_WIDTH * 3
            for x in range(LCD_WIDTH):
                pixel_on = all_on or ((vram[page_off + x] & bit) != 0)
                idx = row_off + x * 3
                rgb[idx : idx + 3] = fg_bytes if pixel_on else bg_bytes

        ppm_header = f"P6\n{LCD_WIDTH} {LCD_HEIGHT}\n255\n".encode("ascii")
        base_img = tk.PhotoImage(data=ppm_header + bytes(rgb), format="PPM")
        if self.scale > 1:
            scaled = base_img.zoom(self.scale, self.scale)
            self.photo = scaled
        else:
            self.photo = base_img
        self.lcd_label.configure(image=self.photo)

    def _poll_loop(self) -> None:
        if self._ensure_connected():
            try:
                assert self.sock is not None
                self.sock.sendall(b"FRAME\n")
                pkt = recv_exact(self.sock, FRAME_PACKET_SIZE)
                if pkt[:3] == b"FRM" and pkt != self.last_payload:
                    self.last_payload = pkt
                    self._render_vram(pkt)
            except (OSError, ConnectionError):
                self._disconnect()

        self.root.after(40, self._poll_loop)

    def _on_close(self) -> None:
        if self.sock is not None:
            try:
                self.sock.sendall(b"RELEASE_ALL\n")
            except OSError:
                pass
        self._disconnect()
        self.root.destroy()


def main() -> None:
    parser = argparse.ArgumentParser(description="Renode STR710 GTD UC1608 + Keypad Panel")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=12390)
    parser.add_argument("--scale", type=int, default=3)
    args = parser.parse_args()

    root = tk.Tk()
    GTDPanelApp(root, args.host, args.port, args.scale)
    root.mainloop()


if __name__ == "__main__":
    main()
