#!/bin/sh
# SPDX-License-Identifier: MIT
# usb_evidence.sh - snapshot of the USB state of a live system, without touching
# the devices: only sysfs, procfs and the logs are read, no transfer is sent.
#
#   sudo usb_evidence.sh OUTPUT_DIR
#
# Most volatile first: what an unplug would destroy is saved before the logs.
set -eu

[ $# -eq 1 ] || { sed -n '3,8p' "$0"; exit 2; }
out=$1
if [ -d "$out" ] && [ -n "$(ls -A "$out")" ]; then echo "$out is not empty" >&2; exit 1; fi
mkdir -p "$out/devices"
date -u +%FT%TZ > "$out/start.txt"

for d in /sys/bus/usb/devices/*; do
	n=$(basename "$d")
	if [ -r "$d/descriptors" ]; then
		cat "$d/descriptors" > "$out/devices/$n.descriptors.bin"
		for a in busnum devnum devpath idVendor idProduct bcdDevice manufacturer product \
			 serial speed authorized removable bMaxPower urbnum power/connected_duration; do
			[ -r "$d/$a" ] && printf '%s=%s\n' "$a" "$(cat "$d/$a" 2>/dev/null)"
		done > "$out/devices/$n.txt"
	else			# interface: which driver holds it?
		drv=none
		[ -e "$d/driver" ] && drv=$(basename "$(readlink -f "$d/driver")")
		echo "$n class=$(cat "$d/bInterfaceClass") driver=$drv modalias=$(cat "$d/modalias")"
	fi
done > "$out/interfaces.txt"

# who has a USB device open right now (usbfs, input, hidraw, block)
for fd in /proc/[0-9]*/fd/*; do
	t=$(readlink "$fd" 2>/dev/null) || continue
	case $t in
	/dev/bus/usb/*|/dev/hidraw*|/dev/ttyUSB*|/dev/ttyACM*|/dev/usbmon*)
		p=${fd#/proc/}; p=${p%%/*}
		echo "$t pid=$p $(tr '\0' ' ' < "/proc/$p/cmdline" 2>/dev/null)" ;;
	esac
done > "$out/open-files.txt"

cat /proc/mounts > "$out/mounts.txt"
cat /proc/modules > "$out/modules.txt"
cat /proc/bus/input/devices > "$out/input.txt" 2>/dev/null || true
dmesg > "$out/dmesg.txt" 2>/dev/null || true
if command -v journalctl >/dev/null; then
	journalctl -k -o short-iso --no-pager > "$out/journal-kernel.txt" 2>/dev/null || true
fi
for f in /etc/udev/rules.d /etc/usbguard /etc/modprobe.d; do
	[ -d "$f" ] && tar -C / -cf "$out/$(basename "$f").tar" "${f#/}" 2>/dev/null
done
date -u +%FT%TZ > "$out/end.txt"
(cd "$out" && find . -type f ! -name SHA256SUMS -exec sha256sum {} + > SHA256SUMS)
echo "$(find "$out/devices" -name '*.bin' | wc -l) device(s) recorded in $out"
