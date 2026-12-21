#!/usr/bin/env python3
"""Recover onyx EPDC / DRM display function names from a raw ARM64 kernel Image.

The compressed kallsyms tables are not directly addressable, but the compiler
emits each function's ``__func__`` literal once into .rodata, in source order.
Those literals are recoverable by scanning printable NUL-terminated runs.

Usage: tools/epdc-funcmap.py <kernel-image> [substring ...]
"""
import re
import sys

KEYWORDS = ('splash', 'commit', 'epdc', 'crtc', 'encoder', 'plane', 'dsi',
            'mdss', 'waveform', 'atomic')


def main(path, filters):
    with open(path, 'rb') as f:
        d = f.read()

    pat = re.compile(rb'[A-Za-z_][A-Za-z0-9_]{5,}\x00')
    rows = []
    for m in pat.finditer(d):
        name = m.group()[:-1].decode()
        if not any(k in name.lower() for k in KEYWORDS):
            continue
        if filters and not any(f in name for f in filters):
            continue
        rows.append((m.start(), name))

    seen = set()
    for addr, name in rows:
        if name in seen:
            continue
        seen.add(name)
        print(f'{addr:#010x}  {name}')
    print(f'\n{len(seen)} unique display-related function names', file=sys.stderr)


if __name__ == '__main__':
    main(sys.argv[1] if len(sys.argv) > 1 else '.build/orig/k_boot.img',
         sys.argv[2:])
