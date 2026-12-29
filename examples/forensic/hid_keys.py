#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Decode the keystrokes of a boot-protocol USB keyboard from a capture, and tell
whether a human typed them.

    hid_keys.py CAPTURE [--dev BUS.DEV] [--ep 81] [--timing]

Purpose: analysing a capture of a suspicious device ("BadUSB", keystroke
injection).  Injected input betrays itself by its rhythm: tens of keys per second
with almost constant intervals.  US layout; the scan codes are layout-independent.
Exit status: 0 human-like or too little data, 1 injection suspected.
"""
import argparse
import os
import statistics
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../reverse"))
from usbcap import add_filters, read_transfers, select  # noqa: E402

PLAIN = {0x28: "<ENTER>\n", 0x29: "<ESC>", 0x2A: "<BKSP>", 0x2B: "<TAB>", 0x2C: " ",
         0x39: "<CAPS>", 0x4F: "<RIGHT>", 0x50: "<LEFT>", 0x51: "<DOWN>", 0x52: "<UP>",
         0x4C: "<DEL>"}
SHIFTED = {}
for i in range(26):
    PLAIN[4 + i], SHIFTED[4 + i] = chr(97 + i), chr(65 + i)
for i, (a, b) in enumerate(zip("1234567890", "!@#$%^&*()")):
    PLAIN[0x1E + i], SHIFTED[0x1E + i] = a, b
for i, (a, b) in enumerate(zip("-=[]\\\0;'`,./", "_+{}|\0:\"~<>?")):
    PLAIN[0x2D + i], SHIFTED[0x2D + i] = a, b
for i in range(12):
    PLAIN[0x3A + i] = "<F%d>" % (i + 1)


def keystrokes(transfers):
    """Yield (time, modifiers, usage) for each key press."""
    held = set()
    for t in transfers:
        d = t.data
        if t.done.status or len(d) != 8 or d[1] != 0:
            continue                           # not a boot keyboard report
        now = {k for k in d[2:] if k > 3}
        for k in d[2:]:                        # keep the order of the report
            if k in now - held:
                yield t.done.time, d[0], k
        held = now


def text(mod, key):
    if mod & 0x22 and key in SHIFTED:
        s = SHIFTED[key]
    else:
        s = PLAIN.get(key, "<%02x>" % key)
    prefix = "".join(n for bit, n in ((0x11, "CTRL-"), (0x44, "ALT-"), (0x88, "GUI-")) if mod & bit)
    return "<%s%s>" % (prefix, s.strip("<>\n")) if prefix else s


def main():
    ap = argparse.ArgumentParser(description="decode USB keyboard input from a capture")
    ap.add_argument("capture")
    add_filters(ap)
    ap.add_argument("--timing", action="store_true", help="one line per key, with its time")
    args = ap.parse_args()
    keys = list(keystrokes(t for t in select(read_transfers(args.capture), args)
                           if t.submit.xfer == "int" and t.submit.is_in))
    if not keys:
        print("no keyboard input")
        return 0
    if args.timing:
        for ts, mod, key in keys:
            print("%9.3f  %s" % (ts - keys[0][0], text(mod, key).strip()))
    else:
        print("".join(text(m, k) for _, m, k in keys))
    gaps = [b[0] - a[0] for a, b in zip(keys, keys[1:])]
    if len(gaps) < 10:
        print("-- %d keys: too few to judge the rhythm" % len(keys))
        return 0
    med = statistics.median(gaps)
    spread = statistics.median(abs(g - med) for g in gaps) / med if med else 0
    # a fast typist reaches about 12 keys per second, with an irregular rhythm
    fast, regular = med < 0.05, spread < 0.15
    print("-- %d keys, median interval %.0f ms, relative spread %.0f %%: %s" % (
        len(keys), med * 1000, spread * 100,
        "INJECTION SUSPECTED" if fast else
        "suspiciously regular" if regular else "compatible with a human"))
    return 1 if fast else 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError) as e:
        sys.exit("hid_keys.py: %s" % e)
