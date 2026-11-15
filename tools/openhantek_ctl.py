#!/usr/bin/env python3
"""
OpenHantek CLI Controller and Telemetry Inspector
Communicates with OpenHantek via UNIX Domain Socket (/tmp/openhantek_ipc.sock).
"""

import sys
import os
import socket
import json
import argparse

SOCKET_PATH = "/tmp/openhantek_ipc.sock"

def send_command(cmd_str):
    if not os.path.exists(SOCKET_PATH):
        print(f"Error: OpenHantek IPC socket not found at {SOCKET_PATH}.", file=sys.stderr)
        print("Ensure OpenHantek is running with IPC enabled.", file=sys.stderr)
        sys.exit(1)

    client = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    try:
        client.settimeout(3.0)
        client.connect(SOCKET_PATH)
        client.sendall((cmd_str.strip() + "\n").encode("utf-8"))

        data = b""
        while True:
            chunk = client.recv(4096)
            if not chunk:
                break
            data += chunk
            if b"\n" in chunk:
                break

        return json.loads(data.decode("utf-8"))
    except socket.timeout:
        print("Error: Socket operation timed out.", file=sys.stderr)
        sys.exit(1)
    except Exception as e:
        print(f"Error communicating with OpenHantek: {e}", file=sys.stderr)
        sys.exit(1)
    finally:
        client.close()

def parse_timebase_str(val_str):
    val_str = val_str.strip().lower()
    if val_str.endswith("ns"):
        return float(val_str[:-2]) * 1e-9
    elif val_str.endswith("us"):
        return float(val_str[:-2]) * 1e-6
    elif val_str.endswith("ms"):
        return float(val_str[:-2]) * 1e-3
    elif val_str.endswith("s"):
        return float(val_str[:-1])
    else:
        return float(val_str)

def format_freq(freq):
    if freq >= 1e6:
        return f"{freq / 1e6:.3f} MHz"
    elif freq >= 1e3:
        return f"{freq / 1e3:.2f} kHz"
    elif freq > 0:
        return f"{freq:.2f} Hz"
    return "0.00 Hz"

def cmd_status(args):
    resp = send_command("status")
    if args.json:
        print(json.dumps(resp, indent=2))
        return

    if resp.get("status") != "ok":
        print(f"Error: {resp}")
        return

    print("=== OpenHantek Scope Telemetry ===")
    horiz = resp.get("horizontal", {})
    tb = horiz.get("timebase", 0.0)
    sr = horiz.get("samplerate", 0.0)
    print(f"Horizontal: Timebase = {tb*1000:.3f} ms/div | SampleRate = {format_freq(sr)}")

    trig = resp.get("trigger", {})
    mode_names = {0: "Auto", 1: "Normal", 2: "Single", 3: "Roll"}
    t_mode = mode_names.get(trig.get("mode", 0), str(trig.get("mode")))
    t_trig = "YES" if trig.get("triggered", False) else "NO"
    print(f"Trigger:    Mode = {t_mode} | Source = CH{trig.get('source', 0) + 1} | Triggered = {t_trig}")
    print("-" * 55)

    for ch_name, label in [("ch1", "Channel 1 (CH1)"), ("ch2", "Channel 2 (CH2)")]:
        ch = resp.get(ch_name, {})
        vmax = ch.get("vmax", 0.0)
        vmin = ch.get("vmin", 0.0)
        vpp = ch.get("vpp", 0.0)
        rms = ch.get("rms", 0.0)
        freq = ch.get("frequency", 0.0)
        dc = ch.get("dc", 0.0)
        samples = ch.get("sample_count", 0)
        print(f"{label}:")
        print(f"  Vpp:  {vpp:+.3f} V   | Vmax: {vmax:+.3f} V   | Vmin: {vmin:+.3f} V")
        print(f"  Vrms: {rms:.3f} V   | DC:   {dc:+.3f} V   | Freq: {format_freq(freq)}")
        print(f"  Samples in buffer: {samples}")
    print("=" * 55)

def cmd_waveform(args):
    ch_num = 1 if args.channel == "ch1" else 2
    resp = send_command(f"waveform {ch_num} {args.samples}")
    if args.json:
        print(json.dumps(resp, indent=2))
        return

    samples = resp.get("samples", [])
    total = resp.get("total_samples", 0)
    print(f"=== Waveform CH{ch_num} ({len(samples)} displayed of {total} samples) ===")
    if not samples:
        print("  (No samples available)")
        return

    # ASCII miniature plot
    min_v = min(samples)
    max_v = max(samples)
    span = max_v - min_v if max_v != min_v else 1.0

    print(f"Min: {min_v:.3f} V | Max: {max_v:.3f} V")
    rows = 10
    cols = min(len(samples), 64)
    # Downsample to cols
    step = len(samples) / cols
    sampled = [samples[int(i * step)] for i in range(cols)]

    grid = [[" " for _ in range(cols)] for _ in range(rows)]
    for c, val in enumerate(sampled):
        normalized = (val - min_v) / span
        r = rows - 1 - int(normalized * (rows - 1))
        r = max(0, min(rows - 1, r))
        grid[r][c] = "*"

    for r in range(rows):
        level = max_v - (r / (rows - 1)) * (max_v - min_v)
        row_str = "".join(grid[r])
        print(f"{level:+.2f}V |{row_str}|")

def cmd_set_timebase(args):
    tb_sec = parse_timebase_str(args.value)
    resp = send_command(f"set_timebase {tb_sec}")
    print(f"Timebase set result: {resp}")

def cmd_set_gain(args):
    ch_num = 1 if args.channel == "ch1" else 2
    resp = send_command(f"set_gain {ch_num} {args.step}")
    print(f"Gain set result: {resp}")

def cmd_set_channel(args):
    ch_num = 1 if args.channel == "ch1" else 2
    state = "1" if args.state.lower() in ("on", "1", "true") else "0"
    resp = send_command(f"set_channel {ch_num} {state}")
    print(f"Channel {args.channel} state set result: {resp}")

def cmd_set_trigger(args):
    src = 1 if args.source == "ch1" else 2
    resp = send_command(f"set_trigger {args.mode} {src}")
    print(f"Trigger set result: {resp}")

def cmd_ping(args):
    resp = send_command("ping")
    print(f"Ping result: {resp}")

def main():
    parser = argparse.ArgumentParser(description="OpenHantek Scope Controller & Inspector")
    subparsers = parser.add_subparsers(dest="command", required=True)

    # status
    p_stat = subparsers.add_parser("status", help="Get oscilloscope status and channel telemetry")
    p_stat.add_argument("--json", action="store_true", help="Output raw JSON")
    p_stat.set_defaults(func=cmd_status)

    # waveform
    p_wave = subparsers.add_parser("waveform", help="Retrieve waveform samples and ASCII preview")
    p_wave.add_argument("--channel", choices=["ch1", "ch2"], default="ch1")
    p_wave.add_argument("--samples", type=int, default=128, help="Max samples to fetch")
    p_wave.add_argument("--json", action="store_true", help="Output raw JSON")
    p_wave.set_defaults(func=cmd_waveform)

    # set-timebase
    p_tb = subparsers.add_parser("set-timebase", help="Set oscilloscope timebase (e.g. 1ms, 500us)")
    p_tb.add_argument("value", help="Timebase string (e.g. 1ms, 100us, 0.001)")
    p_tb.set_defaults(func=cmd_set_timebase)

    # set-gain
    p_gain = subparsers.add_parser("set-gain", help="Set vertical gain step index")
    p_gain.add_argument("channel", choices=["ch1", "ch2"])
    p_gain.add_argument("step", type=int, help="Gain step index (0..8)")
    p_gain.set_defaults(func=cmd_set_gain)

    # set-channel
    p_ch = subparsers.add_parser("set-channel", help="Enable or disable a channel")
    p_ch.add_argument("channel", choices=["ch1", "ch2"])
    p_ch.add_argument("state", choices=["on", "off", "1", "0"])
    p_ch.set_defaults(func=cmd_set_channel)

    # set-trigger
    p_trig = subparsers.add_parser("set-trigger", help="Set trigger mode and source")
    p_trig.add_argument("mode", choices=["auto", "normal", "single"])
    p_trig.add_argument("--source", choices=["ch1", "ch2"], default="ch1")
    p_trig.set_defaults(func=cmd_set_trigger)

    # ping
    p_ping = subparsers.add_parser("ping", help="Ping OpenHantek IPC server")
    p_ping.set_defaults(func=cmd_ping)

    args = parser.parse_args()
    args.func(args)

if __name__ == "__main__":
    main()
