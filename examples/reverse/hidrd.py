#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Decode a HID report descriptor: items, then the layout of each report.

    hidrd.py /sys/bus/hid/devices/0003:046D:C52B.0001/report_descriptor
    hidrd.py --hex "05 01 09 06 a1 01 ..."
"""
import sys

MAIN = {0x8: "Input", 0x9: "Output", 0xB: "Feature", 0xA: "Collection", 0xC: "End Collection"}
GLOBAL = {0: "Usage Page", 1: "Logical Minimum", 2: "Logical Maximum", 3: "Physical Minimum",
          4: "Physical Maximum", 5: "Unit Exponent", 6: "Unit", 7: "Report Size",
          8: "Report ID", 9: "Report Count", 10: "Push", 11: "Pop"}
LOCAL = {0: "Usage", 1: "Usage Minimum", 2: "Usage Maximum", 3: "Designator Index",
         7: "String Index", 10: "Delimiter"}
PAGES = {0x01: "Generic Desktop", 0x07: "Keyboard", 0x08: "LED", 0x09: "Button",
         0x0C: "Consumer", 0x0D: "Digitizer", 0x20: "Sensor", 0xF1D0: "FIDO"}
DESKTOP = {0x01: "Pointer", 0x02: "Mouse", 0x04: "Joystick", 0x05: "Gamepad", 0x06: "Keyboard",
           0x30: "X", 0x31: "Y", 0x32: "Z", 0x38: "Wheel"}
SIGNED = {1, 2, 3, 4, 5}


def page_name(p):
    return PAGES.get(p, "vendor-defined %04x" % p if p >= 0xFF00 else "page %02x" % p)


def items(blob):
    pos = 0
    while pos < len(blob):
        head = blob[pos]
        if head == 0xFE:                                   # long item: skip
            pos += 3 + (blob[pos + 1] if pos + 1 < len(blob) else 0)
            continue
        size = (0, 1, 2, 4)[head & 3]
        raw = blob[pos + 1:pos + 1 + size]
        if len(raw) < size:
            print("ANOMALY: truncated item at offset %d" % pos)
            return
        yield head >> 2 & 3, head >> 4, raw
        pos += 1 + size


def decode(blob):
    glob, stack, usages, depth = {}, [], [], 0
    layout = {}                                            # (kind, id) -> [bits, fields]
    for typ, tag, raw in items(blob):
        val = int.from_bytes(raw, "little")
        if typ == 1:
            if tag == 10:
                stack.append(dict(glob))
            elif tag == 11:
                if not stack:
                    print("ANOMALY: Pop without Push")
                else:
                    glob = stack.pop()
            else:
                if tag in SIGNED:
                    val = int.from_bytes(raw, "little", signed=True)
                glob[tag] = val
            text = "%s %s" % (GLOBAL.get(tag, "global %x" % tag),
                              page_name(val) if tag == 0 else val)
        elif typ == 2:
            page = glob.get(0, 0)
            name = DESKTOP.get(val, "%02x" % val) if page == 1 else "%02x" % val
            usages.append((tag, name))
            text = "%s %s" % (LOCAL.get(tag, "local %x" % tag), name)
        elif typ == 0:
            if tag == 0xC:
                depth -= 1
                if depth < 0:
                    print("ANOMALY: End Collection without Collection")
                    depth = 0
            flags = ""
            if tag in (0x8, 0x9, 0xB):
                bits = glob.get(7, 0) * glob.get(9, 0)
                flags = " (%s, %s, %s)" % ("constant" if val & 1 else "data",
                                           "variable" if val & 2 else "array",
                                           "relative" if val & 4 else "absolute")
                rep = layout.setdefault((MAIN[tag], glob.get(8, 0)), [0, []])
                what = "padding" if val & 1 else "%s: %s" % (
                    page_name(glob.get(0, 0)),
                    "..".join(n for _, n in usages) if usages and usages[0][0] == 1
                    else " ".join(n for _, n in usages) or "-")
                rep[1].append("bits %3d-%-3d  %d x %d bit(s)  %s" % (
                    rep[0], rep[0] + bits - 1, glob.get(9, 0), glob.get(7, 0), what))
                rep[0] += bits
            text = MAIN.get(tag, "main %x" % tag) + flags
            usages = []
        else:
            text = "reserved item"
        print("%-14s %s%s" % (raw.hex(" "), "  " * depth, text))
        if typ == 0 and tag == 0xA:
            depth += 1
    if depth:
        print("ANOMALY: %d collection(s) not closed" % depth)
    for (kind, rid), (bits, fields) in layout.items():
        print("\n%s report%s: %d bits (%d bytes)%s" % (
            kind, " %d" % rid if rid else "", bits, (bits + 7) // 8,
            ", plus the report ID byte" if rid else ""))
        for f in fields:
            print("  " + f)


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--hex":
        blob = bytes.fromhex(sys.argv[2])
    elif len(sys.argv) == 2:
        with open(sys.argv[1], "rb") as f:
            blob = f.read()
    else:
        sys.exit(__doc__.strip())
    decode(blob)


if __name__ == "__main__":
    main()
