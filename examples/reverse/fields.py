#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Guess the structure of the fixed-size reports of an endpoint.

    fields.py CAPTURE --ep 81 [--dev BUS.DEV] [--size N]

For each byte: constant, counter, flag, or varying.  For each pair of bytes:
plausible 16-bit little- or big-endian value (small steps between reports).
For the last byte (and the last two): search for a checksum over the preceding
bytes: sum, two's complement, XOR, every CRC-8 polynomial, common CRC-16.
A hypothesis is printed only if it holds for EVERY report.
"""
import argparse
import sys

from usbcap import add_filters, read_transfers, select


def crc8(data, poly, init, refl):
    c = init
    for b in data:
        c ^= b
        for _ in range(8):
            if refl:
                c = c >> 1 ^ poly if c & 1 else c >> 1
            else:
                c = (c << 1 ^ poly if c & 0x80 else c << 1) & 0xFF
    return c


def crc16(data, poly, init, refl):
    c = init
    for b in data:
        c ^= b if refl else b << 8
        for _ in range(8):
            if refl:
                c = c >> 1 ^ poly if c & 1 else c >> 1
            else:
                c = (c << 1 ^ poly if c & 0x8000 else c << 1) & 0xFFFF
    return c


def xor(d):
    x = 0
    for b in d:
        x ^= b
    return x


def checksums(reports):
    found = []

    def check(name, func, size):
        for start in (0, 1):                    # with or without a leading sync byte
            if all(int.from_bytes(r[-size:], "little") == func(r[start:-size]) for r in reports):
                found.append("%s over bytes %d-%d" % (name, start, len(reports[0]) - size - 1))
            elif size == 2 and all(int.from_bytes(r[-2:], "big") == func(r[start:-2]) for r in reports):
                found.append("%s (big-endian) over bytes %d-%d" % (name, start, len(reports[0]) - 3))

    check("sum", lambda d: sum(d) & 0xFF, 1)
    check("two's complement sum", lambda d: -sum(d) & 0xFF, 1)
    check("XOR", xor, 1)
    probe, rest = reports[:3], reports[3:]
    for refl in (False, True):
        for init in (0x00, 0xFF):
            for poly in range(1, 256):          # cheap rejection on three reports
                if init == 0 and poly == (0x80 if refl else 0x01):
                    continue                    # x^8 + 1 with init 0 is the plain XOR
                for start in (0, 1):
                    if all(crc8(r[start:-1], poly, init, refl) == r[-1] for r in probe) and \
                       all(crc8(r[start:-1], poly, init, refl) == r[-1] for r in rest):
                        found.append("CRC-8 poly=%02x init=%02x%s over bytes %d-%d" % (
                            poly, init, " reflected" if refl else "", start, len(reports[0]) - 2))
    if len(reports[0]) > 3:
        check("16-bit sum", lambda d: sum(d) & 0xFFFF, 2)
        for name, p, i, refl in (("CRC-16/CCITT-FALSE", 0x1021, 0xFFFF, False),
                                 ("CRC-16/XMODEM", 0x1021, 0, False),
                                 ("CRC-16/MODBUS", 0xA001, 0xFFFF, True),
                                 ("CRC-16/ARC", 0xA001, 0, True)):
            check(name, lambda d, p=p, i=i, r=refl: crc16(d, p, i, r), 2)
    return found


def classify(col):
    values = sorted(set(col))
    if len(values) == 1:
        return "constant %02x" % values[0]
    steps = {(b - a) & 0xFF for a, b in zip(col, col[1:])}
    if len(steps) == 1:
        return "counter, step %d" % steps.pop()
    if len(values) <= 4:
        return "flags or enum: " + " ".join("%02x" % v for v in values)
    return "varies, %d values in %02x-%02x" % (len(values), values[0], values[-1])


def words(reports, i, order):
    vals = [int.from_bytes(r[i:i + 2], order, signed=True) for r in reports]
    if len(set(vals)) < 3 or len({r[i] for r in reports}) < 2:
        return None
    # A physical quantity moves slowly; the wrong byte order jumps by 256.
    steps = [abs(b - a) for a, b in zip(vals, vals[1:])]
    high = {r[i + 1 if order == "little" else i] for r in reports}
    low = {r[i if order == "little" else i + 1] for r in reports}
    if max(steps) <= 64 and len(high) < len(low):
        return min(vals), max(vals)
    return None


def main():
    ap = argparse.ArgumentParser(description="guess the structure of fixed-size reports")
    ap.add_argument("capture")
    add_filters(ap)
    ap.add_argument("--size", type=int, help="report size (default: the most frequent)")
    args = ap.parse_args()
    if args.ep is None:
        ap.error("--ep is required")
    data = [t.data for t in select(read_transfers(args.capture), args)
            if t.done.status == 0 and t.data]
    if not data:
        sys.exit("no data on this endpoint")
    sizes = [len(d) for d in data]
    size = args.size or max(set(sizes), key=sizes.count)
    reports = [d for d in data if len(d) == size]
    print("%d reports of %d bytes, %d of another size ignored" % (
        len(reports), size, len(data) - len(reports)))
    if len(reports) < 4 or size < 2:
        sys.exit("at least 4 reports of 2 bytes or more are needed")

    for i in range(size):
        print("byte %-2d  %s" % (i, classify([r[i] for r in reports])))
    for i in range(size - 1):
        for order in ("little", "big"):
            r = words(reports, i, order)
            if r:
                print("bytes %d-%d  plausible 16-bit %s-endian value, %d to %d" % (i, i + 1, order, *r))
    found = checksums(reports)
    if not found:
        print("checksum: none found")
    elif len(set(reports)) < 8:
        print("checksum: %d hypotheses, too few distinct reports to conclude" % len(found))
    for h in found:
        print("checksum: last byte(s) = " + h)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as e:
        sys.exit("fields.py: %s" % e)
