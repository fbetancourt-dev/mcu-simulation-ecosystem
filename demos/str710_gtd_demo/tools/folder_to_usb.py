#!/usr/bin/env python3
"""
Convert a local directory into a FAT32 disk image (usb.img) in pure Python.
Cross-platform (Windows, Linux, macOS) with zero external tools or root needed.
"""

import argparse
import math
import os
import struct
import sys

SECTOR_SIZE = 512


def make_short_name(name: str, existing: set[str]) -> bytes:
    base, ext = os.path.splitext(name.upper())
    clean = lambda s: "".join(c if (c.isalnum() or c in "_-$~") else "_" for c in s)
    b = clean(base).strip()[:8] or "FILE"
    e = clean(ext.lstrip(".")).strip()[:3]
    candidate = f"{b:<8}{e:<3}"
    idx = 1
    while candidate in existing:
        suffix = f"~{idx}"
        b_trunc = b[: 8 - len(suffix)] + suffix
        candidate = f"{b_trunc:<8}{e:<3}"
        idx += 1
    existing.add(candidate)
    return candidate.encode("ascii")


def build_blank_fat32(size_mb: int = 16, volume_label: str = "GTD_USB") -> bytearray:
    total_sectors = (size_mb * 1024 * 1024) // SECTOR_SIZE
    bytes_per_sec = SECTOR_SIZE
    sec_per_clus = 1  # 512-byte clusters -> plenty of clusters for FAT32 (> 32700)
    rsvd_sec_cnt = 32
    num_fats = 2
    root_clus = 2

    # Compute FAT32 size in sectors: data_sectors ~= total - rsvd - 2*fat_sz
    tmp_val1 = total_sectors - rsvd_sec_cnt
    tmp_val2 = (256 * sec_per_clus) + num_fats
    tmp_val2 //= 2
    fat_sz_32 = (tmp_val1 + tmp_val2 - 1) // tmp_val2

    data = bytearray(total_sectors * SECTOR_SIZE)

    # Sector 0: Boot Sector (BPB)
    bpb = bytearray(SECTOR_SIZE)
    bpb[0:3] = b"\xEB\x58\x90"
    bpb[3:11] = b"MSDOS5.0"
    struct.pack_into("<H", bpb, 11, bytes_per_sec)
    bpb[13] = sec_per_clus
    struct.pack_into("<H", bpb, 14, rsvd_sec_cnt)
    bpb[16] = num_fats
    struct.pack_into("<H", bpb, 17, 0)  # RootEntCnt (0 for FAT32)
    struct.pack_into("<H", bpb, 19, 0)  # TotSec16
    bpb[21] = 0xF8  # Media (fixed disk)
    struct.pack_into("<H", bpb, 22, 0)  # FATSz16
    struct.pack_into("<H", bpb, 24, 63)  # SecPerTrk
    struct.pack_into("<H", bpb, 26, 255)  # NumHeads
    struct.pack_into("<I", bpb, 28, 0)  # HiddSec
    struct.pack_into("<I", bpb, 32, total_sectors)
    struct.pack_into("<I", bpb, 36, fat_sz_32)
    struct.pack_into("<H", bpb, 40, 0)  # ExtFlags
    struct.pack_into("<H", bpb, 42, 0)  # FSVer
    struct.pack_into("<I", bpb, 44, root_clus)
    struct.pack_into("<H", bpb, 48, 1)  # FSInfo
    struct.pack_into("<H", bpb, 50, 6)  # BkBootSec
    bpb[64] = 0x80  # DrvNum
    bpb[66] = 0x29  # BootSig
    struct.pack_into("<I", bpb, 67, 0x20261130)  # VolID
    bpb[71:82] = f"{volume_label:<11}"[:11].encode("ascii")
    bpb[82:90] = b"FAT32   "
    bpb[510:512] = b"\x55\xAA"

    data[0:512] = bpb
    data[6 * 512 : 7 * 512] = bpb  # Backup boot sector

    # Sector 1: FSInfo
    fsinfo = bytearray(SECTOR_SIZE)
    struct.pack_into("<I", fsinfo, 0, 0x41615252)
    struct.pack_into("<I", fsinfo, 484, 0x61417272)
    struct.pack_into("<I", fsinfo, 488, 0xFFFFFFFF)
    struct.pack_into("<I", fsinfo, 492, 0xFFFFFFFF)
    fsinfo[510:512] = b"\x55\xAA"
    data[512:1024] = fsinfo
    data[7 * 512 : 8 * 512] = fsinfo

    # Initialize FAT0 and FAT1 reserved entries (0, 1, 2)
    for fat_idx in range(num_fats):
        fat_off = (rsvd_sec_cnt + fat_idx * fat_sz_32) * SECTOR_SIZE
        struct.pack_into("<III", data, fat_off, 0x0FFFFFF8, 0x0FFFFFFF, 0x0FFFFFFF)

    return data


class Fat32ImageWriter:
    def __init__(self, img_path: str, size_mb: int = 16) -> None:
        self.img_path = img_path
        self.data = build_blank_fat32(size_mb=size_mb)

        bpb = self.data[:512]
        self.bytes_per_sec = struct.unpack_from("<H", bpb, 11)[0]
        self.sec_per_clus = bpb[13]
        self.rsvd_sec_cnt = struct.unpack_from("<H", bpb, 14)[0]
        self.num_fats = bpb[16]
        self.fat_sz_32 = struct.unpack_from("<I", bpb, 36)[0]
        self.root_clus = struct.unpack_from("<I", bpb, 44)[0]

        self.cluster_size = self.bytes_per_sec * self.sec_per_clus
        self.fat_offset = self.rsvd_sec_cnt * self.bytes_per_sec
        self.data_offset = (self.rsvd_sec_cnt + self.num_fats * self.fat_sz_32) * self.bytes_per_sec
        self.next_free_clus = self.root_clus + 1

    def _clus_offset(self, clus: int) -> int:
        return self.data_offset + (clus - 2) * self.cluster_size

    def _set_fat(self, clus: int, val: int) -> None:
        for fat_idx in range(self.num_fats):
            off = self.fat_offset + fat_idx * self.fat_sz_32 * self.bytes_per_sec + clus * 4
            struct.pack_into("<I", self.data, off, val & 0x0FFFFFFF)

    def _alloc_chain(self, payload: bytes) -> int:
        if not payload:
            return 0
        num_clus = max(1, math.ceil(len(payload) / self.cluster_size))
        first = self.next_free_clus
        for i in range(num_clus):
            c = first + i
            nxt = (c + 1) if (i + 1 < num_clus) else 0x0FFFFFFF
            self._set_fat(c, nxt)
            chunk = payload[i * self.cluster_size : (i + 1) * self.cluster_size]
            off = self._clus_offset(c)
            self.data[off : off + len(chunk)] = chunk
        self.next_free_clus += num_clus
        return first

    def _write_dir(self, dir_clus: int, host_dir: str) -> None:
        entries = bytearray()
        used_names: set[str] = set()

        for entry_name in sorted(os.listdir(host_dir)):
            full = os.path.join(host_dir, entry_name)
            short_name = make_short_name(entry_name, used_names)
            if os.path.isdir(full):
                sub_clus = self.next_free_clus
                self.next_free_clus += 1
                self._set_fat(sub_clus, 0x0FFFFFFF)
                self._write_dir(sub_clus, full)
                attr = 0x10
                size = 0
                first_clus = sub_clus
            elif os.path.isfile(full):
                with open(full, "rb") as f:
                    content = f.read()
                attr = 0x20
                size = len(content)
                first_clus = self._alloc_chain(content)
            else:
                continue

            rec = bytearray(32)
            rec[0:11] = short_name
            rec[11] = attr
            struct.pack_into("<H", rec, 20, (first_clus >> 16) & 0xFFFF)
            struct.pack_into("<H", rec, 26, first_clus & 0xFFFF)
            struct.pack_into("<I", rec, 28, size)
            entries.extend(rec)

        off = self._clus_offset(dir_clus)
        if len(entries) > self.cluster_size:
            raise RuntimeError("Directory exceeds single cluster limit in simple writer")
        self.data[off : off + len(entries)] = entries

    def populate(self, host_dir: str) -> None:
        self._write_dir(self.root_clus, host_dir)
        with open(self.img_path, "wb") as f:
            f.write(self.data)


def main() -> None:
    parser = argparse.ArgumentParser(description="Build FAT32 usb.img from a host folder")
    parser.add_argument("folder", help="Source directory to pack into FAT32")
    parser.add_argument("output", nargs="?", default="usb.img", help="Output .img path")
    parser.add_argument("--size-mb", type=int, default=33, help="Image size in MB (default 33 for >=65525 FAT32 clusters)")
    args = parser.parse_args()

    if not os.path.isdir(args.folder):
        print(f"Error: folder not found: {args.folder}", file=sys.stderr)
        sys.exit(1)

    writer = Fat32ImageWriter(args.output, size_mb=args.size_mb)
    writer.populate(args.folder)
    print(f"Generated FAT32 image '{args.output}' ({args.size_mb} MB) from '{args.folder}'")


if __name__ == "__main__":
    main()
