#!/usr/bin/env python3
"""Patch the Poke5S kernel to drop the EPDC panel-size gate.

__sde_plane_atomic_update_epdc() compares the submitted plane's framebuffer
width/height against the panel geometry and rejects any mismatch with
"-7"/silent drop. That gate is why a normal userspace plane commit can never
reach mdp_fb_info_update(), which is the only writer of mdp_fb.buffer_fd, which
in turn is what onyx_epdc_ext_buf_sync_with_fb() needs before it converts the
DRM framebuffer to the 8-bit greyscale buffer the panel actually scans.

We NOP the two conditional branches so any panel-sized-or-not fb is accepted:

    cc0688: ldr  w8, [x27, #0x1360]   ; panel width
    cc068c: cmp  w21, w8             ; w21 = fb width
    cc0690: b.ne 0xcc08e4            ; <-- NOP this
    cc0694: ldr  w8, [x27, #0x1364]  ; panel height
    cc0698: cmp  w20, w8
    cc069c: b.ne 0xcc08e4            ; <-- NOP this

Usage:
    ./patches/kernel-epdc-size-check.py <kernel-image> <out-image>

Input may be the raw ARM64 Image (34,681,344 bytes here) or the gzipped
prebuilt/kernel. If gzipped it is decompressed, patched and re-gzipped.

Risks: this is the boot kernel. A wrong patch = device does not boot; recovery
is EDL (qcs2290.elf + tools/sahara_up.c). Always keep a pristine copy and verify
by re-decompressing and diffing (only 8 bytes must differ).
"""
import gzip
import io
import struct
import sys

PATCHES = [
    (0xCC0690, 0x540012A1, 0xD503201F),  # b.ne -> nop
    (0xCC069C, 0x54001241, 0xD503201F),  # b.ne -> nop
]


def load(path):
    raw = open(path, "rb").read()
    gz = raw[:2] == b"\x1f\x8b"
    if gz:
        raw = gzip.decompress(raw)
    return raw, gz


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(2)
    data, gz = load(sys.argv[1])
    buf = bytearray(data)
    for off, expect, new in PATCHES:
        got = struct.unpack("<I", buf[off:off + 4])[0]
        if got != expect:
            print("offset %#x: expected %#010x, found %#010x "
                  "(already patched, or different kernel build)"
                  % (off, expect, got))
            sys.exit(1)
        buf[off:off + 4] = struct.pack("<I", new)
        print("patched %#x: %#010x -> %#010x" % (off, expect, new))

    out = bytes(buf)
    if gz:
        # -9 -n keeps the gzip header stable (mtime=0, no name)
        b = io.BytesIO()
        with gzip.GzipFile(fileobj=b, mode="wb", compresslevel=9, mtime=0) as f:
            f.write(out)
        out = b.getvalue()
    open(sys.argv[2], "wb").write(out)
    print("wrote %s (%d bytes)" % (sys.argv[2], len(out)))


if __name__ == "__main__":
    main()
