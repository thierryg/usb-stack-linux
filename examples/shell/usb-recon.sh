#!/bin/sh
# usb-recon.sh -- read-only inventory of USB devices and their key attributes.
# No dependency beyond usbutils + coreutils + sysfs. Run as root for full detail.
set -eu

echo "== Bus/device tree (lsusb -t) =="
lsusb -t 2>/dev/null || echo "lsusb not installed (package: usbutils)"

echo; echo "== Devices (VID:PID, class, product) =="
lsusb 2>/dev/null

echo; echo "== Per-device sysfs summary =="
for d in /sys/bus/usb/devices/[0-9]*-*; do
  [ -e "$d/idVendor" ] || continue
  vid=$(cat "$d/idVendor" 2>/dev/null); pid=$(cat "$d/idProduct" 2>/dev/null)
  cls=$(cat "$d/bDeviceClass" 2>/dev/null)
  prod=$(cat "$d/product" 2>/dev/null || echo '?')
  ser=$(cat "$d/serial" 2>/dev/null || echo '-')
  spd=$(cat "$d/speed" 2>/dev/null || echo '?')
  auth=$(cat "$d/authorized" 2>/dev/null || echo '?')
  printf '  %-7s %s:%s class=%s speed=%sMb auth=%s serial=%s  (%s)\n' \
    "$(basename "$d")" "$vid" "$pid" "$cls" "$spd" "$auth" "$ser" "$prod"
done

echo; echo "== Authorization policy per host controller =="
for h in /sys/bus/usb/devices/usb*; do
  [ -e "$h/authorized_default" ] || continue
  printf '  %s authorized_default=%s\n' "$(basename "$h")" "$(cat "$h/authorized_default")"
done

echo; echo "== Recent USB kernel messages =="
dmesg 2>/dev/null | grep -iE 'usb|xhci|ehci' | tail -15 || \
  echo "  (dmesg restricted; try: journalctl -k -g usb)"
