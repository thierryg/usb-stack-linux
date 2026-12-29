#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Read USB captures (pcap or pcapng) without any dependency.

Library shared by the tools of examples/reverse and examples/forensic, and a
small command that prints one line per transfer:

    usbcap.py CAPTURE [--dev BUS.DEV] [--ep 81]

Supported link types: 189 and 220 (Linux usbmon), 249 (USBPcap, Windows).
"""
import argparse
import struct
import sys
from dataclasses import dataclass

LINUX, LINUX_MMAPPED, USBPCAP = 189, 220, 249
XFER = {0: "iso", 1: "int", 2: "ctrl", 3: "bulk"}


@dataclass
class Event:
    time: float          # seconds since the epoch
    submit: bool         # True: host request (S), False: completion (C or E)
    urb: int             # identifier that pairs a submission with its completion
    xfer: str            # iso, int, ctrl, bulk
    bus: int
    dev: int
    ep: int              # address, direction bit included
    status: int          # 0 or -errno (Linux), NTSTATUS-like (USBPcap)
    length: int          # requested (S) or transferred (C)
    setup: bytes         # 8 bytes for a control submission, else empty
    data: bytes          # may be shorter than length: capture limit

    @property
    def is_in(self):
        return bool(self.ep & 0x80)


@dataclass
class Transfer:
    """A submission paired with its completion."""
    submit: Event
    done: Event

    @property
    def data(self):
        return self.done.data if self.submit.is_in else self.submit.data


def _records(f):
    """Yield (linktype, timestamp, packet) from a pcap or pcapng stream."""
    magic = f.read(4)
    if magic == b"\x0a\x0d\x0d\x0a":
        yield from _pcapng(f, magic)
        return
    kinds = {b"\xd4\xc3\xb2\xa1": ("<", 1e6), b"\xa1\xb2\xc3\xd4": (">", 1e6),
             b"\x4d\x3c\xb2\xa1": ("<", 1e9), b"\xa1\xb2\x3c\x4d": (">", 1e9)}
    if magic not in kinds:
        raise ValueError("not a pcap or pcapng file")
    end, res = kinds[magic]
    link = struct.unpack(end + "HHiIII", f.read(20))[5] & 0xFFFF
    while True:
        h = f.read(16)
        if len(h) < 16:
            return
        sec, frac, caplen, _ = struct.unpack(end + "IIII", h)
        yield link, sec + frac / res, f.read(caplen)


def _pcapng(f, first):
    end, links = "<", []
    head = first
    while True:
        head += f.read(8 - len(head))
        if len(head) < 8:
            return
        if head[:4] == b"\x0a\x0d\x0d\x0a":           # section header
            bom = f.read(4)
            end = "<" if bom == b"\x4d\x3c\x2b\x1a" else ">"
            size = struct.unpack(end + "I", head[4:])[0]
            f.read(size - 12)
            links = []
        else:
            kind, size = struct.unpack(end + "II", head)
            if size < 12:
                raise ValueError("corrupt pcapng block")
            body = f.read(size - 8)[:-4]
            if kind == 1:                              # interface description
                res, pos = 1e6, 8
                while pos + 4 <= len(body):
                    opt, olen = struct.unpack_from(end + "HH", body, pos)
                    if opt == 0:
                        break
                    if opt == 9:                       # if_tsresol
                        v = body[pos + 4]
                        res = 2.0 ** (v & 0x7F) if v & 0x80 else 10.0 ** v
                    pos += 4 + (olen + 3) // 4 * 4
                links.append((struct.unpack_from(end + "H", body)[0], res))
            elif kind == 6:                            # enhanced packet
                ifc, hi, lo, caplen, _ = struct.unpack_from(end + "IIIII", body)
                link, res = links[ifc]
                yield link, ((hi << 32) | lo) / res, body[20:20 + caplen]
        head = b""


def _linux(p, hdr):
    # struct usbmon_packet, Documentation/usb/usbmon.rst; host byte order
    urb, typ, xfer, ep, dev, bus, setup_f, data_f, sec, usec, status, length, cap = \
        struct.unpack_from("<QBBBBHBBqiiII", p)
    setup = p[40:48] if setup_f == 0 else b""
    return Event(sec + usec / 1e6, typ == 0x53, urb, XFER.get(xfer, "?"), bus, dev,
                 ep, status, length, setup, p[hdr:hdr + cap] if data_f == 0 else b"")


def _usbpcap(p, ts):
    hlen, urb, status, _func, info, bus, dev, ep, xfer, dlen = \
        struct.unpack_from("<HQiHBHHBBI", p)
    submit, setup, data = not info & 1, b"", p[hlen:hlen + dlen]
    if xfer == 2 and submit and len(data) >= 8:        # setup packet comes first
        setup, data = data[:8], data[8:]
        ep = (ep & 0x0F) | (setup[0] & 0x80)
    return Event(ts, submit, urb, XFER.get(xfer, "?"), bus, dev, ep, status,
                 len(data), setup, data)


def read_events(path):
    with open(path, "rb") as f:
        for link, ts, pkt in _records(f):
            if link == LINUX and len(pkt) >= 48:
                yield _linux(pkt, 48)
            elif link == LINUX_MMAPPED and len(pkt) >= 64:
                yield _linux(pkt, 64)
            elif link == USBPCAP and len(pkt) >= 27:
                yield _usbpcap(pkt, ts)
            elif link not in (LINUX, LINUX_MMAPPED, USBPCAP):
                raise ValueError("link type %d is not USB" % link)


def read_transfers(path):
    """Pair submissions and completions; incomplete pairs are ignored."""
    pending = {}
    for ev in read_events(path):
        key = (ev.bus, ev.dev, ev.ep & 0x0F, ev.urb)
        if ev.submit:
            pending[key] = ev
        elif key in pending:
            yield Transfer(pending.pop(key), ev)


def parse_dev(text):
    bus, dev = text.split(".")
    return int(bus), int(dev)


def add_filters(ap):
    ap.add_argument("--dev", type=parse_dev, metavar="BUS.DEV", help="only this device")
    ap.add_argument("--ep", type=lambda s: int(s, 16), metavar="HEX",
                    help="only this endpoint address")


def select(items, args):
    for t in items:
        s = t.submit if isinstance(t, Transfer) else t
        if args.dev and (s.bus, s.dev) != args.dev:
            continue
        if args.ep is not None and s.ep != args.ep:
            continue
        yield t


def describe_setup(s):
    rt, req, val, idx, length = struct.unpack("<BBHHH", s)
    kind = ("standard", "class", "vendor", "reserved")[rt >> 5 & 3]
    rcpt = ("device", "interface", "endpoint", "other")[min(rt & 31, 3)]
    return "%s/%s bmRequestType=%02x bRequest=%02x wValue=%04x wIndex=%04x wLength=%d" % (
        kind, rcpt, rt, req, val, idx, length)


def main():
    ap = argparse.ArgumentParser(description="list the USB transfers of a capture")
    ap.add_argument("capture")
    add_filters(ap)
    args = ap.parse_args()
    t0 = None
    for t in select(read_transfers(args.capture), args):
        s, d = t.submit, t.done
        t0 = s.time if t0 is None else t0
        line = "%10.6f %d.%d %-4s ep%02x st=%-4d len=%-5d" % (
            s.time - t0, s.bus, s.dev, s.xfer, s.ep, d.status, d.length)
        if s.setup:
            line += " " + describe_setup(s.setup)
        if t.data:
            line += " | " + t.data[:32].hex(" ") + (" ..." if len(t.data) > 32 else "")
        print(line)


if __name__ == "__main__":
    try:
        main()
    except BrokenPipeError:
        sys.stderr.close()
    except (OSError, ValueError) as e:
        sys.exit("usbcap.py: %s" % e)
