#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Rebuild the history of USB devices from kernel log messages.

    journalctl -k -o short-iso --no-hostname | usb_history.py -
    usb_history.py /mnt/evidence/var/log/kern.log [--csv]
    journalctl -D /mnt/evidence/var/log/journal -o short-iso _TRANSPORT=kernel | usb_history.py -

One line per connection: first and last time seen, port path, VID:PID, serial
number, names, drivers and block devices.  Accepts any line made of a time stamp
followed by the kernel message.  The log is only as complete as its retention:
absence of a device proves nothing.
"""
import argparse
import csv
import re
import sys

NEW = re.compile(r"usb (?P<port>[\d.-]+): new (?P<speed>[\w+ -]+?)(?: Gen \S+)? USB device number (?P<num>\d+)")
IDS = re.compile(r"usb (?P<port>[\d.-]+): New USB device found, idVendor=(?P<vid>\w+), idProduct=(?P<pid>\w+)")
STR = re.compile(r"usb (?P<port>[\d.-]+): (?P<key>Product|Manufacturer|SerialNumber): (?P<val>.*)")
GONE = re.compile(r"usb (?P<port>[\d.-]+): USB disconnect, device number (?P<num>\d+)")
BOUND = re.compile(r"(?P<drv>[\w-]+) (?P<port>\d+-[\d.]+):\d+\.\d+: ")
SCSI = re.compile(r"(?:usb-storage|uas|scsi host(?P<host>\d+)): ?(?P<rest>.*)")
HOST = re.compile(r"scsi host(?P<host>\d+): (?:usb-storage|uas)(?: (?P<port>\d+-[\d.]+):)?")
DISK = re.compile(r"sd (?P<host>\d+):\d+:\d+:\d+: \[(?P<disk>sd\w+)\] (?P<msg>.*)")
STAMP = re.compile(r"^(?P<t>\d{4}-\d\d-\d\dT[\d:.,+Z-]+|[A-Z][a-z]{2} +\d+ [\d:]{8}|\[ *[\d.]+\])\s")


class Conn(dict):
    def __init__(self, port, start):
        super().__init__(first=start, last="", port=port, vid="", pid="", serial="",
                         manufacturer="", product="", speed="", drivers=[], disks=[], size="")


def parse(lines):
    live, hosts, done, last_storage = {}, {}, [], None
    for line in lines:
        m = STAMP.match(line)
        stamp = m["t"].strip("[] ") if m else ""

        def conn(port, stamp=stamp):
            if port not in live:
                live[port] = Conn(port, stamp)
                done.append(live[port])
            return live[port]

        if m := NEW.search(line):
            live.pop(m["port"], None)              # a missed disconnect
            conn(m["port"])["speed"] = m["speed"].split()[0]
        elif m := IDS.search(line):
            c = conn(m["port"])
            c["vid"], c["pid"] = m["vid"], m["pid"]
        elif m := STR.search(line):
            key = {"SerialNumber": "serial"}.get(m["key"], m["key"].lower())
            conn(m["port"])[key] = m["val"].strip()
        elif m := GONE.search(line):
            c = conn(m["port"])
            c["last"] = stamp
            live.pop(m["port"])
        elif m := HOST.search(line):
            port = m["port"] or last_storage
            if port in live:
                hosts[m["host"]] = live[port]
        elif m := DISK.search(line):
            c = hosts.get(m["host"])
            if c is not None:
                if m["disk"] not in c["disks"]:
                    c["disks"].append(m["disk"])
                if s := re.search(r"logical blocks: \((.*)\)", m["msg"]):
                    c["size"] = s[1]
        elif (m := BOUND.search(line)) and m["port"] in live:
            if m["drv"] not in ("usb", "hub") and m["drv"] not in live[m["port"]]["drivers"]:
                live[m["port"]]["drivers"].append(m["drv"])
            if m["drv"] in ("usb-storage", "uas"):
                last_storage = m["port"]
    return done


def main():
    ap = argparse.ArgumentParser(description="history of USB connections from kernel logs")
    ap.add_argument("log", help="text log, or - for the standard input")
    ap.add_argument("--csv", action="store_true")
    ap.add_argument("--storage", action="store_true", help="only devices that exposed a disk")
    args = ap.parse_args()
    if args.log == "-":
        sys.stdin.reconfigure(errors="replace")
        conns = parse(sys.stdin)
    else:
        with open(args.log, encoding="utf-8", errors="replace") as f:
            conns = parse(f)
    if args.storage:
        conns = [c for c in conns if c["disks"]]
    if args.csv:
        w = csv.writer(sys.stdout)
        w.writerow(Conn("", ""))
        for c in conns:
            w.writerow("+".join(v) if isinstance(v, list) else v for v in c.values())
        return
    for c in conns:
        print("%s -> %s  port %s  %s:%s  serial=%s" % (
            c["first"] or "?", c["last"] or "(still connected or log ends)", c["port"],
            c["vid"] or "?", c["pid"] or "?", c["serial"] or "-"))
        print("    %s %s  %s%s%s" % (
            c["manufacturer"] or "-", c["product"] or "-", c["speed"],
            "  drivers: " + ", ".join(c["drivers"]) if c["drivers"] else "",
            "  disks: %s (%s)" % (", ".join(c["disks"]), c["size"]) if c["disks"] else ""))
    print("%d connection(s)" % len(conns))


if __name__ == "__main__":
    main()
