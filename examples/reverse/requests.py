#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Inventory of the control requests of a capture, or comparison of two captures.

    requests.py CAPTURE                  every distinct vendor/class request
    requests.py CAPTURE --all            standard requests included
    requests.py BEFORE --diff AFTER      requests present only in AFTER

The comparison is the core of the method: capture the idle device, capture again
while doing ONE action, and look at the requests that are new.
"""
import argparse
import struct
import sys

from usbcap import add_filters, describe_setup, read_transfers, select


def inventory(path, args):
    reqs = {}
    for t in select(read_transfers(path), args):
        s = t.submit.setup
        if not s or (not args.all and s[0] >> 5 & 3 == 0):
            continue
        payload = b"" if s[0] & 0x80 else t.submit.data
        entry = reqs.setdefault((s, payload), {"n": 0, "status": set(), "reply": set()})
        entry["n"] += 1
        entry["status"].add(t.done.status)
        if s[0] & 0x80:
            entry["reply"].add(t.done.data)
    return reqs


def show(reqs):
    for (s, payload), e in sorted(reqs.items(), key=lambda kv: struct.unpack("<BBHHH", kv[0][0])):
        note = "".join("  -EPIPE (refused)" if x == -32 else "  status %d" % x
                       for x in sorted(e["status"]) if x)
        print("%4dx  %s%s" % (e["n"], describe_setup(s), note))
        if payload:
            print("       out: " + payload.hex(" "))
        for r in sorted(e["reply"])[:4]:
            print("       in:  " + r.hex(" "))
        if len(e["reply"]) > 4:
            print("       ... %d different replies" % len(e["reply"]))


def main():
    ap = argparse.ArgumentParser(description="inventory of control requests")
    ap.add_argument("capture")
    add_filters(ap)
    ap.add_argument("--all", action="store_true", help="include standard requests")
    ap.add_argument("--diff", metavar="AFTER", help="show what is new in this capture")
    args = ap.parse_args()
    reqs = inventory(args.capture, args)
    if args.diff:
        reqs = {k: v for k, v in inventory(args.diff, args).items() if k not in reqs}
    show(reqs)
    if not reqs:
        print("nothing")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as e:
        sys.exit("requests.py: %s" % e)
