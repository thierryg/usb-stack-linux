#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Classify the USB devices of this machine from sysfs, without any USB traffic.

    usbclass.py [--sysfs DIR]

For each device: structure (one interface, several, composite, hub), speed, then the meaning of
each interface and the driver bound to it.  Combinations that deserve a second
look are flagged with "!".
"""
import argparse
import os
import re

# (class, subclass, protocol) -> meaning; None matches anything.  First match wins.
TABLE = [
    ((0x01, 0x01, None), "audio control"), ((0x01, 0x02, None), "audio streaming"),
    ((0x01, 0x03, None), "MIDI"), ((0x01, None, None), "audio"),
    ((0x02, 0x02, 0xFF), "network, RNDIS"), ((0x02, 0x02, None), "serial port, CDC ACM"),
    ((0x02, 0x06, None), "network, CDC ECM"), ((0x02, 0x0C, None), "network, CDC EEM"),
    ((0x02, 0x0D, None), "network, CDC NCM"), ((0x02, 0x0E, None), "mobile broadband, MBIM"),
    ((0x02, None, None), "communications"),
    ((0x03, 0x01, 0x01), "keyboard"), ((0x03, 0x01, 0x02), "mouse"), ((0x03, None, None), "HID"),
    ((0x05, None, None), "physical"), ((0x06, 0x01, 0x01), "camera or phone, PTP/MTP"),
    ((0x06, None, None), "image"), ((0x07, None, None), "printer"),
    ((0x08, 0x06, 0x50), "storage, Bulk-Only"), ((0x08, 0x06, 0x62), "storage, UASP"),
    ((0x08, None, None), "storage"), ((0x09, None, None), "hub"), ((0x0A, None, None), "CDC data"),
    ((0x0B, None, None), "smart card reader"), ((0x0D, None, None), "content security"),
    ((0x0E, 0x01, None), "video control"), ((0x0E, 0x02, None), "video streaming"),
    ((0x0E, None, None), "video"), ((0x0F, None, None), "healthcare"),
    ((0x10, None, None), "audio/video"), ((0x11, None, None), "billboard"),
    ((0x12, None, None), "Type-C bridge"), ((0x14, None, None), "management, MCTP"),
    ((0xDC, None, None), "diagnostic"), ((0xE0, 0x01, 0x01), "Bluetooth"),
    ((0xE0, 0x01, 0x03), "network, RNDIS"), ((0xE0, None, None), "wireless"),
    ((0xEF, 0x04, 0x01), "network, RNDIS"), ((0xEF, None, None), "miscellaneous"),
    ((0xFE, 0x01, None), "firmware update, DFU"), ((0xFE, 0x03, None), "measurement, USBTMC"),
    ((0xFE, None, None), "application specific"), ((0xFF, 0x42, 0x01), "Android debug, ADB"),
    ((0xFF, None, None), "vendor specific"),
]


def meaning(triplet):
    for pattern, text in TABLE:
        if all(p is None or p == t for p, t in zip(pattern, triplet)):
            return text
    return "unknown"


def read(path, name):
    try:
        with open(os.path.join(path, name), encoding="utf-8", errors="replace") as f:
            return f.read().strip()
    except OSError:
        return ""


def warnings(kinds):
    """Suspicious combinations within one device."""
    has = lambda word: any(word in k for k in kinds)  # noqa: E731
    if has("storage") and (has("keyboard") or "HID" in kinds):
        yield "storage and input in one device: the usual shape of a BadUSB"
    if has("network") and (has("keyboard") or has("storage")):
        yield "network adapter combined with input or storage"


def main():
    ap = argparse.ArgumentParser(description="classify USB devices")
    ap.add_argument("--sysfs", default="/sys/bus/usb/devices")
    root = ap.parse_args().sysfs
    names = os.listdir(root)
    order = lambda n: [int(x) for x in re.findall(r"\d+", n)]  # noqa: E731
    for dev in sorted((n for n in names if ":" not in n), key=order):
        path = os.path.join(root, dev)
        interfaces = sorted((n for n in names if n.startswith(dev.replace("usb", "") + ("-0:" if
                             dev.startswith("usb") else ":"))), key=order)
        rows, kinds = [], []
        for i in interfaces:
            p = os.path.join(root, i)
            t = tuple(int(read(p, a) or "0", 16) for a in
                      ("bInterfaceClass", "bInterfaceSubClass", "bInterfaceProtocol"))
            driver = os.path.basename(os.path.realpath(os.path.join(p, "driver"))) \
                if os.path.exists(os.path.join(p, "driver")) else "-"
            kinds.append(meaning(t))
            rows.append("    if %d  %02x/%02x/%02x  %-26s driver %s" % (
                order(i)[-1], *t, kinds[-1], driver))
        drivers = {r.rsplit(" ", 1)[1] for r in rows}
        if read(path, "bDeviceClass") == "09":
            shape = "hub, %s port(s)" % (read(path, "maxchild") or "?")
        elif read(path, "bDeviceClass") == "ef" or len(drivers) > 1:
            shape = "composite"
        elif not rows:
            shape = "not configured"
        else:
            shape = "one interface" if len(rows) == 1 else "several interfaces, one driver"
        print("%-8s %s:%s  %s Mb/s  %s  %s" % (
            dev, read(path, "idVendor"), read(path, "idProduct"), read(path, "speed"), shape,
            read(path, "product")))
        for r in rows:
            print(r)
        for w in warnings(kinds):
            print("  ! " + w)


if __name__ == "__main__":
    main()
