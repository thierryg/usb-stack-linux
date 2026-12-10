#!/usr/bin/env python3
"""usbkill-mini.py -- a minimal, safe-by-default USB change watcher.

An educational re-implementation of the idea behind usbkill
(github.com/hephaest0s/usbkill): take a snapshot of connected USB devices,
poll at a short interval, and react when the set changes (a device added or
removed) unless it is on an allow-list.

SAFE BY DEFAULT: the built-in action only logs and (optionally) locks the
session. The destructive actions of the real usbkill -- immediate shutdown,
RAM/swap wipe, secure file deletion -- are NOT implemented here on purpose.
Pair this with full-disk encryption; a kill-switch without FDE is pointless.

Usage:
  python3 usbkill-mini.py                 # watch, log changes
  python3 usbkill-mini.py --lock          # also lock the session on change
  python3 usbkill-mini.py --allow 1d6b:0002,0403:6001
  python3 usbkill-mini.py --interval 0.25 # poll every 250 ms (usbkill default)
  python3 usbkill-mini.py --once          # print the current snapshot and exit

Only the Python standard library is used. Reads /sys/bus/usb/devices (Linux).
"""
import argparse
import glob
import os
import shutil
import subprocess
import sys
import time

SYSFS = "/sys/bus/usb/devices"


def _read(path):
    try:
        with open(path, encoding="ascii", errors="replace") as fh:
            return fh.read().strip()
    except OSError:
        return ""


def snapshot():
    """Return {devpath: 'vid:pid serial product'} for every USB device now present."""
    devs = {}
    for d in glob.glob(os.path.join(SYSFS, "[0-9]*-*")):
        vid = _read(os.path.join(d, "idVendor"))
        if not vid:                      # interfaces, not whole devices
            continue
        pid = _read(os.path.join(d, "idProduct"))
        ser = _read(os.path.join(d, "serial")) or "-"
        prod = _read(os.path.join(d, "product")) or "?"
        devs[os.path.basename(d)] = f"{vid}:{pid} serial={ser} ({prod})"
    return devs


def lock_session():
    """Best-effort session lock, trying the common tools in turn."""
    for cmd in (["loginctl", "lock-sessions"],
                ["xdg-screensaver", "lock"],
                ["gnome-screensaver-command", "-l"]):
        if shutil.which(cmd[0]):
            subprocess.run(cmd, check=False)
            return True
    return False


def log(msg):
    stamp = time.strftime("%Y-%m-%d %H:%M:%S")
    line = f"[{stamp}] usbkill-mini: {msg}"
    print(line, flush=True)
    if shutil.which("logger"):
        subprocess.run(["logger", "-t", "usbkill-mini", msg], check=False)


def parse_allow(spec):
    allow = set()
    for item in (spec or "").split(","):
        item = item.strip().lower()
        if item:
            allow.add(item)
    return allow


def vidpid(desc):
    return desc.split(" ", 1)[0].lower()


def main():
    ap = argparse.ArgumentParser(description="minimal safe USB change watcher")
    ap.add_argument("--interval", type=float, default=0.25, help="poll seconds")
    ap.add_argument("--allow", default="", help="comma list of vid:pid to ignore")
    ap.add_argument("--lock", action="store_true", help="lock the session on change")
    ap.add_argument("--once", action="store_true", help="print snapshot and exit")
    args = ap.parse_args()

    if not os.path.isdir(SYSFS):
        sys.exit(f"{SYSFS} not found (this tool is Linux-only)")

    allow = parse_allow(args.allow)
    base = snapshot()
    if args.once:
        for k, v in sorted(base.items()):
            print(f"{k:10s} {v}")
        return

    log(f"watching {len(base)} USB device(s); interval={args.interval}s; "
        f"allow={sorted(allow) or 'none'}")
    try:
        while True:
            time.sleep(args.interval)
            now = snapshot()
            added = {k: now[k] for k in now.keys() - base.keys()}
            removed = {k: base[k] for k in base.keys() - now.keys()}
            changed = False
            for k, v in added.items():
                if vidpid(v) in allow:
                    log(f"allow-listed device added, ignored: {v}")
                    continue
                log(f"ALERT device ADDED: {k} {v}")
                changed = True
            for k, v in removed.items():
                if vidpid(v) in allow:
                    continue
                log(f"ALERT device REMOVED: {k} {v}")
                changed = True
            if changed and args.lock:
                log("locking session" if lock_session() else "no lock tool found")
            base = now
    except KeyboardInterrupt:
        log("stopped")


if __name__ == "__main__":
    main()
