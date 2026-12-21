#!/usr/bin/env python3
"""Decode the onyx EPDC ioctl dispatch table from a raw ARM64 kernel Image.

The driver implements one large dispatch function; this script locates it by
pattern, walks its 16-bit jump table, and prints the command -> handler map.
Run against the extracted kernel (``.build/orig/k_boot.img``).

Usage: tools/epdc-ioctl-map.py <kernel-image>
"""
import struct
import sys

# Known anchors for this kernel build. Recompute with
#   objdump -D -b binary -m aarch64 --start-address=... 
IOCTL_BASE = 0x53f4f8   # epdc_ioctl entry
JUMP_TABLE = 0x1621858  # 16-bit relative offset table
JUMP_BASE = 0x53f5a8    # target = JUMP_BASE + off*4
FIRST_CMD = 0x7000
TABLE_LEN = 0x11E       # cmp w8,#0x11d


def main(path):
    with open(path, 'rb') as f:
        d = f.read()

    entry = d[IOCTL_BASE:IOCTL_BASE + 0x20]
    # Sanity: the function starts with sub sp, sp, #0x110 ; stp x29,x30,[sp,#176]
    if struct.unpack('<I', entry[0:4])[0] != 0xF8000000 | (0x110 << 10) | 0x3FF:
        # not fatal: the exact encoding varies, just warn
        print(f'warning: unexpected prologue at {IOCTL_BASE:#x}: {entry.hex()}',
              file=sys.stderr)

    targets = []
    for i in range(TABLE_LEN):
        off = struct.unpack('<H', d[JUMP_TABLE + i * 2:JUMP_TABLE + i * 2 + 2])[0]
        targets.append(JUMP_BASE + off * 4)

    # Collapse runs of identical handlers (the 240 unassigned slots).
    prev = None
    start = 0
    rows = []
    for i, t in enumerate(targets):
        if t != prev:
            if prev is not None:
                rows.append((FIRST_CMD + start, FIRST_CMD + i - 1, prev, i - start))
            prev, start = t, i
    rows.append((FIRST_CMD + start, FIRST_CMD + len(targets) - 1, prev,
                 len(targets) - start))

    print('cmd range            handler   slots')
    for lo, hi, t, n in rows:
        print(f'0x{lo:04X}..0x{hi:04X}  0x{t:08x}  {n}')
    print(f'\n{len(set(targets))} distinct handlers over {TABLE_LEN} table slots')


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else '.build/orig/k_boot.img')
