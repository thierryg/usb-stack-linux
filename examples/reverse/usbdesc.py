#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Decode raw USB descriptors and point out anomalies.

    usbdesc.py /sys/bus/usb/devices/1-1/descriptors
    usbdesc.py dump.bin

The sysfs file holds the device descriptor followed by every configuration, as
the kernel cached them: reading it causes no bus traffic and needs no privilege.
"""
import struct
import sys

CLASSES = {0x00: "per interface", 0x01: "audio", 0x02: "CDC control", 0x03: "HID",
           0x05: "physical", 0x06: "image", 0x07: "printer", 0x08: "mass storage",
           0x09: "hub", 0x0A: "CDC data", 0x0B: "smart card", 0x0E: "video",
           0x10: "audio/video", 0x11: "billboard", 0xDC: "diagnostic",
           0xE0: "wireless", 0xEF: "miscellaneous", 0xFE: "application",
           0xFF: "vendor specific"}
XFER = ("control", "isochronous", "bulk", "interrupt")


def cls(c):
    return CLASSES.get(c, "class %02x" % c)


def decode(blob):
    warn, pos, cfg_end = [], 0, None
    intf = None                                  # [number, alt, expected, seen]
    seen_eps, n_intf, want_intf = {}, set(), 0

    def close_intf():
        if intf and intf[2] != intf[3]:
            warn.append("interface %d.%d announces %d endpoint(s), has %d" % tuple(intf))

    def close_cfg():
        close_intf()
        if want_intf != len(n_intf):
            warn.append("bNumInterfaces is %d, %d found" % (want_intf, len(n_intf)))

    while pos + 2 <= len(blob):
        size, typ = blob[pos], blob[pos + 1]
        d = blob[pos:pos + size]
        if size < 2 or len(d) < size:
            warn.append("offset %d: bLength %d is impossible" % (pos, size))
            break
        if typ == 1 and size >= 18:
            (usb, c, s, p, mps, vid, pid, rel, *_idx, ncfg) = struct.unpack_from("<HBBBBHHHBBBB", d, 2)
            print("device %04x:%04x  release %x.%02x  USB %x.%02x  class %s  %d configuration(s)"
                  % (vid, pid, rel >> 8, rel & 0xFF, usb >> 8, usb & 0xFF, cls(c), ncfg))
        elif typ == 2 and size >= 9:
            if cfg_end is not None:
                close_cfg()
            intf, n_intf, seen_eps = None, set(), {}
            total, want_intf, val, _, attr, power = struct.unpack_from("<HBBBBB", d, 2)
            cfg_end = pos + total
            if cfg_end > len(blob):
                warn.append("wTotalLength %d exceeds the available data" % total)
            print(" configuration %d  %s%s  bMaxPower %d" % (
                val, "self-powered" if attr & 0x40 else "bus-powered",
                ", remote wakeup" if attr & 0x20 else "", power))
        elif typ == 4 and size >= 9:
            close_intf()
            num, alt, neps, c, s, p = d[2:8]
            intf = [num, alt, neps, 0]
            n_intf.add(num)
            print("  interface %d alt %d  %s (%02x/%02x/%02x)" % (num, alt, cls(c), c, s, p))
        elif typ == 5 and size >= 7:
            addr, attr, mps, interval = struct.unpack_from("<BBHB", d, 2)
            print("   endpoint %02x  %s %s  %d bytes%s  bInterval %d" % (
                addr, XFER[attr & 3], "IN" if addr & 0x80 else "OUT", mps & 0x7FF,
                " x%d" % ((mps >> 11 & 3) + 1) if mps >> 11 & 3 else "", interval))
            if intf is None:
                warn.append("endpoint %02x outside any interface" % addr)
            else:
                intf[3] += 1
                other = seen_eps.setdefault(addr, intf[0])
                if other != intf[0]:
                    warn.append("endpoint %02x used by interfaces %d and %d" % (addr, other, intf[0]))
            if addr & 0x0F == 0 or addr & 0x70:
                warn.append("invalid endpoint address %02x" % addr)
        elif typ == 0x0B and size >= 8:
            print("  association: interfaces %d-%d  %s" % (d[2], d[2] + d[3] - 1, cls(d[4])))
        elif typ == 0x30:
            print("    SuperSpeed companion  burst %d" % (d[2] + 1))
        elif typ == 0x21 and size >= 9 and intf:
            print("    class descriptor 21  report descriptor %d bytes (HID)"
                  % struct.unpack_from("<H", d, 7)[0])
        else:
            print("    descriptor type %02x, %d bytes: %s" % (typ, size, d[2:].hex(" ")))
        pos += size
    if cfg_end is not None:
        close_cfg()
    return warn


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__.strip())
    with open(sys.argv[1], "rb") as f:
        warnings = decode(f.read())
    for w in warnings:
        print("ANOMALY: " + w)
    return 1 if warnings else 0


if __name__ == "__main__":
    sys.exit(main())
