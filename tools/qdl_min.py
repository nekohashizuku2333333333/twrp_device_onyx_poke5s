#!/usr/bin/env python3
"""Minimal Sahara + Firehose client for the Poke5S (SDM662 / scuba).

Uploads a caller-supplied firehose loader to a device sitting in Qualcomm 9008
(Sahara) mode, then switches it into firehose and optionally reboots it out of
EDL. Standard library only (ctypes); run as root for the raw USB node.
"""
import ctypes
import ctypes.util
import os
import struct
import sys
import time

libc = ctypes.CDLL(ctypes.util.find_library("c"), use_errno=True)

USBDEVFS_CONTROL = 0xC0185500
USBDEVFS_BULK = 0xC0185502
USBDEVFS_CLAIMINTERFACE = 0x8004550F
USBDEVFS_RELEASEINTERFACE = 0x80045510
USBDEVFS_SETCONFIGURATION = 0x80045505
USBDEVFS_CLEAR_HALT = 0x80045515

USB_DIR_IN = 0x80
USB_TYPE_STANDARD, USB_TYPE_CLASS = 0x00, 0x20
USB_RECIP_INTERFACE, USB_RECIP_DEVICE = 0x01, 0x00


class bulktransfer(ctypes.Structure):
    _fields_ = [
        ("ep", ctypes.c_uint),
        ("len", ctypes.c_uint),
        ("timeout", ctypes.c_uint),
        ("data", ctypes.c_void_p),
    ]


class ctrltransfer(ctypes.Structure):
    _fields_ = [
        ("requesttype", ctypes.c_uint8),
        ("request", ctypes.c_uint8),
        ("value", ctypes.c_uint16),
        ("index", ctypes.c_uint16),
        ("length", ctypes.c_uint16),
        ("data", ctypes.c_void_p),
        ("timeout", ctypes.c_uint),
    ]


def _ioctl(fd, req, ptr):
    libc.ioctl.restype = ctypes.c_int
    libc.ioctl.argtypes = [ctypes.c_int, ctypes.c_ulong, ctypes.c_void_p]
    ctypes.set_errno(0)
    r = libc.ioctl(fd, req, ptr)
    if r < 0:
        e = ctypes.get_errno()
        raise OSError(e, os.strerror(e))
    return r


SAHARA_HELLO = 0x01
SAHARA_HELLO_RESP = 0x02
SAHARA_READ_DATA = 0x03
SAHARA_END_IMAGE_TX = 0x04
SAHARA_DONE = 0x05
SAHARA_DONE_RESP = 0x06
SAHARA_RESET = 0x07
SAHARA_RESET_RESP = 0x08
SAHARA_EXEC_CMD = 0x0D
SAHARA_EXEC_RESP = 0x0E
SAHARA_CMD_READY = 0x0B
SAHARA_64B_READ_REQ = 0x12
SAHARA_64B_READ_RESP = 0x13

MODE_IMAGE_TX_PENDING = 0


class Usb:
    def __init__(self, path, intf=0):
        self.fd = os.open(path, os.O_RDWR)
        self.intf = intf
        self._claim()

    def _claim(self):
        v = ctypes.c_uint(self.intf)
        try:
            _ioctl(self.fd, USBDEVFS_CLAIMINTERFACE, ctypes.byref(v))
        except OSError as e:
            if e.errno != 16:
                raise

    def close(self):
        try:
            v = ctypes.c_uint(self.intf)
            _ioctl(self.fd, USBDEVFS_RELEASEINTERFACE, ctypes.byref(v))
        except OSError:
            pass
        os.close(self.fd)

    def bulk(self, data, ep, timeout=5000):
        buf = ctypes.create_string_buffer(bytes(data), max(len(data), 1))
        t = bulktransfer(ep, len(data), timeout, ctypes.addressof(buf))
        return _ioctl(self.fd, USBDEVFS_BULK, ctypes.byref(t))

    def bulk_out(self, data, ep=0x01, timeout=5000):
        # usbfs wants the endpoint address without the direction bit for OUT
        self.bulk(data, ep & 0x0F, timeout)

    def bulk_in(self, length, ep=0x81, timeout=5000):
        buf = ctypes.create_string_buffer(length)
        t = bulktransfer(ep, length, timeout, ctypes.addressof(buf))
        n = _ioctl(self.fd, USBDEVFS_BULK, ctypes.byref(t))
        return buf.raw[:n]

    def set_config(self, n=1):
        v = ctypes.c_uint(n)
        try:
            _ioctl(self.fd, USBDEVFS_SETCONFIGURATION, ctypes.byref(v))
        except OSError:
            pass


class Sahara:
    def __init__(self, usb):
        self.usb = usb

    def recv(self):
        hdr = self.usb.bulk_in(8)
        if len(hdr) < 8:
            raise IOError("short sahara header: %d" % len(hdr))
        cmd, ln = struct.unpack("<II", hdr)
        body = b""
        while len(body) < ln - 8:
            body += self.usb.bulk_in(ln - 8 - len(body))
        return cmd, body

    def send(self, cmd, body=b""):
        self.usb.bulk_out(struct.pack("<II", cmd, 8 + len(body)) + body)

    def hello(self):
        cmd, body = self.recv()
        if cmd != SAHARA_HELLO:
            raise IOError("expected HELLO, got 0x%x" % cmd)
        f = struct.unpack("<IIIIIIIIII", body[:40])
        print("hello: ver=0x%x minver=0x%x maxcmd=%d mode=%d" % (f[0], f[1], f[2], f[3]))
        # version, version_min, max_cmd_len, mode, reserved[4]
        self.send(SAHARA_HELLO_RESP,
                  struct.pack("<IIIIIIII", 2, 1, 0, MODE_IMAGE_TX_PENDING, 0, 0, 0, 0))

    def upload(self, path):
        data = open(path, "rb").read()
        print("loader: %d bytes" % len(data))
        while True:
            cmd, body = self.recv()
            if cmd == SAHARA_READ_DATA:
                addr, ln, off = struct.unpack("<III", body[:12])
                chunk = data[off:off + ln]
                if len(chunk) < ln:
                    chunk += b"\x00" * (ln - len(chunk))
                self.usb.bulk_out(chunk)
                continue
            if cmd == SAHARA_64B_READ_REQ:
                (addr,) = struct.unpack("<Q", body[:8])
                (ln,) = struct.unpack("<I", body[8:12])
                (off,) = struct.unpack("<Q", body[12:20])
                chunk = data[off:off + ln]
                if len(chunk) < ln:
                    chunk += b"\x00" * (ln - len(chunk))
                self.usb.bulk_out(chunk)
                continue
            if cmd == SAHARA_END_IMAGE_TX:
                code, reason = struct.unpack("<II", body[:8])
                print("end image tx: status=%d" % code)
                self.send(SAHARA_END_IMAGE_TX, struct.pack("<II", code, reason))
                continue
            if cmd == SAHARA_DONE:
                self.send(SAHARA_DONE_RESP)
                print("sahara done")
                break
            if cmd == SAHARA_EXEC_CMD:
                self.send(SAHARA_EXEC_RESP, body)
                continue
            print("unhandled sahara cmd 0x%x" % cmd)
            break


def find_9008():
    for bus in sorted(os.listdir("/dev/bus/usb")):
        bdir = os.path.join("/dev/bus/usb", bus)
        for dnum in sorted(os.listdir(bdir)):
            node = os.path.join(bdir, dnum)
            for d in os.listdir("/sys/bus/usb/devices"):
                base = "/sys/bus/usb/devices/" + d
                try:
                    if int(open(base + "/busnum").read()) != int(bus):
                        continue
                    if int(open(base + "/devnum").read()) != int(dnum):
                        continue
                    vid = open(base + "/idVendor").read().strip()
                    pid = open(base + "/idProduct").read().strip()
                except (OSError, ValueError):
                    continue
                if vid == "05c6" and pid.startswith("900"):
                    return node, pid
    return None, None


def usb_reset(node):
    fd = os.open(node, os.O_RDWR)
    try:
        libc.ioctl(ctypes.c_int(fd), ctypes.c_ulong(0x5514), ctypes.c_void_p(0))
    finally:
        os.close(fd)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    loader = sys.argv[1]
    node, pid = find_9008()
    if not node:
        print("no 9008 device")
        return 1
    print("device node %s (%s)" % (node, pid))
    last = None
    for attempt in range(1, 9):
        node, pid = find_9008()
        if not node:
            print("attempt %d: device not present, waiting" % attempt)
            time.sleep(2)
            continue
        print("attempt %d on %s (%s)" % (attempt, node, pid))
        usb = Usb(node)
        try:
            s = Sahara(usb)
            s.hello()
            s.upload(loader)
            last = None
            break
        except OSError as e:
            last = e
            print("  failed: %s" % e)
        finally:
            usb.close()
        time.sleep(1.5)
        try:
            usb_reset(node)
        except OSError as e:
            print("  reset failed: %s" % e)
        time.sleep(2.0)
    if last is not None:
        print("giving up: %s" % last)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
