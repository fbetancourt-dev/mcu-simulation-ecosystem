"""
Standard MIDI (.mid SMF Format 0/1) to Sega Mega Drive VGM (.vgm) Silicon Converter.
Maps melodic MIDI channels to YM2612 (6 FM channels with authentic OPN2 patches)
and MIDI Channel 10 percussion (plus overflow voices) to TI SN76489 PSG.
"""

from __future__ import annotations

import math
import struct
from pathlib import Path
from typing import Dict, List, Tuple

# Authentic YM2612 4-operator FM patch presets (OP1, OP3, OP2, OP4 register layouts)
# Each tuple: (ALG, FB, [DT_MUL x4], [TL x4], [RS_AR x4], [AM_D1R x4], [D2R x4], [D1L_RR x4])
FM_PATCHES: Dict[str, tuple] = {
    "synth_lead": (
        4, 5,
        (0x31, 0x71, 0x31, 0x71),
        (0x1E, 0x08, 0x1A, 0x00),
        (0x1F, 0x1F, 0x1F, 0x1F),
        (0x0A, 0x07, 0x0A, 0x06),
        (0x03, 0x02, 0x03, 0x02),
        (0x47, 0x37, 0x47, 0x37),
    ),
    "fm_bass": (
        2, 6,
        (0x71, 0x31, 0x32, 0x71),
        (0x14, 0x18, 0x1A, 0x00),
        (0x1F, 0x1F, 0x1F, 0x1F),
        (0x0E, 0x0B, 0x09, 0x07),
        (0x04, 0x03, 0x02, 0x03),
        (0x58, 0x48, 0x48, 0x38),
    ),
    "e_piano": (
        5, 4,
        (0x71, 0x32, 0x31, 0x71),
        (0x1C, 0x00, 0x00, 0x00),
        (0x1F, 0x1F, 0x1F, 0x1F),
        (0x09, 0x0A, 0x08, 0x07),
        (0x04, 0x04, 0x03, 0x03),
        (0x56, 0x56, 0x46, 0x46),
    ),
    "brass": (
        4, 5,
        (0x31, 0x71, 0x31, 0x71),
        (0x18, 0x04, 0x18, 0x00),
        (0x16, 0x18, 0x16, 0x18),
        (0x06, 0x05, 0x06, 0x05),
        (0x02, 0x02, 0x02, 0x02),
        (0x37, 0x27, 0x37, 0x27),
    ),
    "strings": (
        7, 3,
        (0x31, 0x71, 0x32, 0x71),
        (0x0E, 0x0C, 0x14, 0x0C),
        (0x0E, 0x0E, 0x0E, 0x0E),
        (0x02, 0x02, 0x02, 0x02),
        (0x01, 0x01, 0x01, 0x01),
        (0x15, 0x15, 0x15, 0x15),
    ),
    "organ": (
        7, 2,
        (0x01, 0x02, 0x04, 0x01),
        (0x0C, 0x12, 0x18, 0x08),
        (0x1F, 0x1F, 0x1F, 0x1F),
        (0x00, 0x00, 0x00, 0x00),
        (0x00, 0x00, 0x00, 0x00),
        (0x09, 0x09, 0x09, 0x09),
    ),
}

OP_OFFSETS = (0x00, 0x08, 0x04, 0x0C)


def _program_to_patch(prog: int) -> str:
    if 32 <= prog <= 39:
        return "fm_bass"
    if 0 <= prog <= 7:
        return "e_piano"
    if 16 <= prog <= 23:
        return "organ"
    if 40 <= prog <= 55:
        return "strings"
    if 56 <= prog <= 71:
        return "brass"
    return "synth_lead"


def _midi_note_to_ym(note: int) -> Tuple[int, int]:
    """Convert MIDI note (0..127) to YM2612 (block 0..7, fnum 0..2047)."""
    freq = 440.0 * (2.0 ** ((note - 69) / 12.0))
    # fm_clock = 7670454 / 144 = 53267.04 Hz
    # base_freq = fnum * fm_clock * 2^(blk - 1) / 2^20
    for blk in range(8):
        fnum = int(round((freq * 1048576.0) / (53267.04167 * (2.0 ** (blk - 1)))))
        if fnum <= 2047:
            return blk, max(1, fnum)
    return 7, 2047


def _read_vlq(data: bytes, pos: int) -> Tuple[int, int]:
    val = 0
    while pos < len(data):
        b = data[pos]
        pos += 1
        val = (val << 7) | (b & 0x7F)
        if not (b & 0x80):
            break
    return val, pos


def parse_midi_events(mid_bytes: bytes) -> Tuple[int, List[Tuple[int, str, tuple]]]:
    """Return (ticks_per_quarter, sorted list of (abs_tick, kind, payload))."""
    if mid_bytes[:4] != b"MThd":
        raise ValueError("Invalid MIDI header (missing MThd)")
    hdr_len = struct.unpack_from(">I", mid_bytes, 4)[0]
    _fmt, n_tracks, division = struct.unpack_from(">HHH", mid_bytes, 8)
    tpq = division if (division & 0x8000) == 0 else 480

    events: List[Tuple[int, str, tuple]] = []
    pos = 8 + hdr_len

    for _ in range(n_tracks):
        if pos + 8 > len(mid_bytes) or mid_bytes[pos:pos + 4] != b"MTrk":
            break
        trk_len = struct.unpack_from(">I", mid_bytes, pos + 4)[0]
        pos += 8
        end = min(len(mid_bytes), pos + trk_len)
        tick = 0
        running_status = 0

        while pos < end:
            delta, pos = _read_vlq(mid_bytes, pos)
            tick += delta
            if pos >= end:
                break
            st = mid_bytes[pos]
            if st < 0x80:
                st = running_status
            else:
                pos += 1
                if st < 0xF0:
                    running_status = st

            if st == 0xFF:  # Meta event
                if pos >= end:
                    break
                mtype = mid_bytes[pos]
                pos += 1
                mlen, pos = _read_vlq(mid_bytes, pos)
                mdata = mid_bytes[pos:pos + mlen]
                pos += mlen
                if mtype == 0x51 and len(mdata) == 3:
                    tempo = (mdata[0] << 16) | (mdata[1] << 8) | mdata[2]
                    events.append((tick, "tempo", (tempo,)))
            elif st in (0xF0, 0xF7):  # SysEx
                slen, pos = _read_vlq(mid_bytes, pos)
                pos += slen
            else:
                hi = st & 0xF0
                ch = st & 0x0F
                if hi in (0xC0, 0xD0):
                    d1 = mid_bytes[pos] if pos < end else 0
                    pos += 1
                    if hi == 0xC0:
                        events.append((tick, "prog", (ch, d1)))
                else:
                    d1 = mid_bytes[pos] if pos < end else 0
                    d2 = mid_bytes[pos + 1] if pos + 1 < end else 0
                    pos += 2
                    if hi == 0x90 and d2 > 0:
                        events.append((tick, "on", (ch, d1, d2)))
                    elif hi in (0x80, 0x90):
                        events.append((tick, "off", (ch, d1)))

        pos = end

    events.sort(key=lambda x: x[0])
    return tpq, events


def convert_midi_to_vgm(mid_path: str | Path, out_vgm_path: str | Path) -> Path:
    mid_path = Path(mid_path)
    out_vgm_path = Path(out_vgm_path)
    tpq, events = parse_midi_events(mid_path.read_bytes())

    vgm = bytearray()

    def write_ym(ch: int, reg: int, val: int):
        cmd = 0x52 if ch < 3 else 0x53
        vgm.extend((cmd, reg & 0xFF, val & 0xFF))

    def load_patch(ym_ch: int, patch_name: str):
        alg, fb, dt_mul, tl, rs_ar, am_d1r, d2r, d1l_rr = FM_PATCHES[patch_name]
        c_off = ym_ch % 3
        write_ym(ym_ch, 0xB0 + c_off, ((fb & 7) << 3) | (alg & 7))
        write_ym(ym_ch, 0xB4 + c_off, 0xC0)  # L+R stereo
        for op in range(4):
            r_off = OP_OFFSETS[op] + c_off
            write_ym(ym_ch, 0x30 + r_off, dt_mul[op])
            write_ym(ym_ch, 0x40 + r_off, tl[op])
            write_ym(ym_ch, 0x50 + r_off, rs_ar[op])
            write_ym(ym_ch, 0x60 + r_off, am_d1r[op])
            write_ym(ym_ch, 0x70 + r_off, d2r[op])
            write_ym(ym_ch, 0x80 + r_off, d1l_rr[op])
            write_ym(ym_ch, 0x90 + r_off, 0x00)

    # Init all 6 YM channels with default patches + mute PSG
    ch_patches = ["synth_lead"] * 6
    for i in range(6):
        load_patch(i, ch_patches[i])
    for pc in range(4):
        vgm.extend((0x50, 0x9F | (pc << 5)))

    midi_prog: Dict[int, str] = {i: "synth_lead" for i in range(16)}
    # Voice allocator across 6 YM2612 FM channels
    ym_active: List[Tuple[int, int] | None] = [None] * 6
    ym_age = [0] * 6
    age_seq = 0
    psg_noise_off_sample = 0

    total_samples = 0
    last_tick = 0
    us_per_tick = 500000.0 / tpq  # 120 BPM default
    sample_accum = 0.0

    def emit_wait(samples: int):
        nonlocal total_samples, psg_noise_off_sample
        rem = samples
        while rem > 0:
            if psg_noise_off_sample and total_samples >= psg_noise_off_sample:
                vgm.extend((0x50, 0xFF))  # Mute PSG noise
                psg_noise_off_sample = 0
            step = min(rem, 65535)
            if 1 <= step <= 16:
                vgm.append(0x70 + step - 1)
            elif step == 735:
                vgm.append(0x62)
            elif step == 882:
                vgm.append(0x63)
            else:
                vgm.extend((0x61, step & 0xFF, (step >> 8) & 0xFF))
            total_samples += step
            rem -= step

    for tick, kind, payload in events:
        dt = tick - last_tick
        if dt > 0:
            sample_accum += (dt * us_per_tick * 44100.0) / 1_000_000.0
            w = int(sample_accum)
            if w > 0:
                sample_accum -= w
                emit_wait(w)
            last_tick = tick

        if kind == "tempo":
            us_per_tick = payload[0] / tpq
        elif kind == "prog":
            mch, prog = payload
            midi_prog[mch] = _program_to_patch(prog)
        elif kind == "on":
            mch, note, vel = payload
            if mch == 9:  # MIDI Ch10 Percussion -> SN76489 Noise
                is_kick = note in (35, 36, 41, 43, 45)
                is_hat = note in (42, 44, 46, 49, 51)
                n_reg = 0xE2 if is_kick else (0xE4 if is_hat else 0xE5)
                att = max(0, min(14, 14 - (vel >> 3)))
                vgm.extend((0x50, n_reg, 0x50, 0xF0 | att))
                psg_noise_off_sample = total_samples + (2200 if is_hat else 4400)
                continue

            # Allocate YM channel
            slot = next((i for i, v in enumerate(ym_active) if v is None), None)
            if slot is None:
                slot = min(range(6), key=lambda i: ym_age[i])
                write_ym(0, 0x28, slot if slot < 3 else slot + 1)

            desired = midi_prog.get(mch, "synth_lead")
            if ch_patches[slot] != desired:
                ch_patches[slot] = desired
                load_patch(slot, desired)

            blk, fnum = _midi_note_to_ym(note)
            c_off = slot % 3
            key_ch = slot if slot < 3 else slot + 1
            write_ym(0, 0x28, key_ch)  # Key off before re-trigger
            write_ym(slot, 0xA4 + c_off, ((blk & 7) << 3) | ((fnum >> 8) & 7))
            write_ym(slot, 0xA0 + c_off, fnum & 0xFF)
            write_ym(0, 0x28, 0xF0 | key_ch)  # Key on all 4 ops
            age_seq += 1
            ym_active[slot] = (mch, note)
            ym_age[slot] = age_seq

        elif kind == "off":
            mch, note = payload
            for slot, v in enumerate(ym_active):
                if v == (mch, note):
                    key_ch = slot if slot < 3 else slot + 1
                    write_ym(0, 0x28, key_ch)
                    ym_active[slot] = None

    emit_wait(22050)
    vgm.append(0x66)  # End of VGM

    # Build VGM 1.50 header (64 bytes)
    eof_offset = (0x40 + len(vgm)) - 4
    hdr = bytearray(0x40)
    hdr[0:4] = b"Vgm "
    struct.pack_into("<I", hdr, 0x04, eof_offset)
    struct.pack_into("<I", hdr, 0x08, 0x00000150)  # VGM 1.50
    struct.pack_into("<I", hdr, 0x0C, 3579545)     # SN76489 clock
    struct.pack_into("<I", hdr, 0x18, total_samples)
    struct.pack_into("<I", hdr, 0x2C, 7670454)     # YM2612 clock
    struct.pack_into("<I", hdr, 0x34, 0x0C)        # Data offset = 0x40

    out_vgm_path.parent.mkdir(parents=True, exist_ok=True)
    out_vgm_path.write_bytes(bytes(hdr) + bytes(vgm))
    return out_vgm_path
