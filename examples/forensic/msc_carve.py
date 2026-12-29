#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Rebuild the content of a USB disk from a capture of its traffic.

    msc_carve.py CAPTURE [--dev BUS.DEV] [-o disk.img] [--writes-only]

Follows the Bulk-Only Transport (CBW, data, CSW) and copies the payload of every
READ(10/16) and WRITE(10/16) to its place in a sparse image.  Sectors never seen
on the bus stay zero; the map file (IMAGE.map) lists what was seen.  Answers
"which files were copied to the key?" when only the capture is left.
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "../reverse"))
from usbcap import add_filters, read_transfers, select  # noqa: E402

NAMES = {0x00: "TEST UNIT READY", 0x03: "REQUEST SENSE", 0x12: "INQUIRY", 0x1A: "MODE SENSE(6)",
         0x1E: "PREVENT/ALLOW REMOVAL", 0x23: "READ FORMAT CAPACITIES", 0x25: "READ CAPACITY(10)",
         0x28: "READ(10)", 0x2A: "WRITE(10)", 0x35: "SYNCHRONIZE CACHE", 0x5A: "MODE SENSE(10)",
         0x88: "READ(16)", 0x8A: "WRITE(16)", 0x9E: "SERVICE ACTION IN(16)"}


def commands(transfers):
    """Yield (cdb, payload, status, truncated) for each SCSI command."""
    cdb, payload, cut = None, bytearray(), False
    for t in transfers:
        if t.submit.xfer != "bulk":
            continue
        d, n = t.data, t.done.length if t.submit.is_in else t.submit.length
        if n == 31 and d[:4] == b"USBC" and not t.submit.is_in:
            cdb, payload, cut = d[15:15 + d[14]], bytearray(), False
        elif n == 13 and d[:4] == b"USBS" and cdb is not None:
            yield cdb, bytes(payload), d[12], cut
            cdb = None
        elif cdb is not None:
            payload += d + bytes(n - len(d))
            cut |= len(d) < n


def main():
    ap = argparse.ArgumentParser(description="rebuild a USB disk from a capture")
    ap.add_argument("capture")
    add_filters(ap)
    ap.add_argument("-o", "--output", metavar="IMAGE")
    ap.add_argument("--writes-only", action="store_true")
    args = ap.parse_args()
    block, count, extents, bad = 512, {}, [], 0
    out = open(args.output, "wb") if args.output else None
    for cdb, data, status, cut in commands(select(read_transfers(args.capture), args)):
        op = cdb[0]
        count[op] = count.get(op, 0) + 1
        if status:
            continue
        if op == 0x25 and len(data) >= 8:
            last, block = struct.unpack(">II", data[:8])
            print("capacity: %d blocks of %d bytes" % (last + 1, block))
        if op == 0x12 and len(data) >= 36 and not cdb[1] & 1:
            print("inquiry:  %s" % " ".join(data[8:36].decode("ascii", "replace").split()))
        if op in (0x28, 0x2A):
            lba, = struct.unpack_from(">I", cdb, 2)
        elif op in (0x88, 0x8A):
            lba, = struct.unpack_from(">Q", cdb, 2)
        else:
            continue
        write = op in (0x2A, 0x8A)
        if cut:
            bad += 1
        if args.writes_only and not write:
            continue
        extents.append((lba, len(data) // block, "W" if write else "R", cut))
        if out:
            out.seek(lba * block)
            out.write(data)
    for op, n in sorted(count.items()):
        print("%6d x %s" % (n, NAMES.get(op, "opcode %02x" % op)))
    for kind, name in (("R", "read"), ("W", "written")):
        print("%s: %d blocks" % (name, sum(e[1] for e in extents if e[2] == kind)))
    if bad:
        print("WARNING: %d command(s) truncated by the capture limit, zero-filled" % bad)
    if out:
        out.close()
        with open(args.output + ".map", "w", encoding="ascii") as m:
            m.write("# lba blocks direction truncated\n")
            m.writelines("%d %d %s %d\n" % e for e in extents)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as e:
        sys.exit("msc_carve.py: %s" % e)
