#!/bin/sh
# SPDX-License-Identifier: MIT
# gadget.sh - build and tear down the gadgets of the course through configfs.
#
#   gadget.sh up ffs [th1_ffs options]   TH-1 emulated by the FunctionFS daemon
#   gadget.sh up kernel                  TH-1 emulated by f_th1.ko
#   gadget.sh up composite               CDC ACM serial port + CDC NCM network
#   gadget.sh up sourcesink              bulk throughput test function
#   gadget.sh down                       unbind and remove everything
#   gadget.sh replug                     simulate an unplug/replug
#   gadget.sh status
#
# Environment: UDC=name (default: first of /sys/class/udc)
#              TH1_DAEMON=path (default: device-ffs/th1_ffs; lab 4 uses handout/lab4/device)
set -eu

here=$(cd "$(dirname "$0")/.." && pwd)
root=/sys/kernel/config/usb_gadget
g=$root/th1
ffs=/dev/ffs-th1
pidfile=/run/th1_ffs.pid

die() { echo "gadget.sh: $*" >&2; exit 1; }

udc_name() {
	if [ -n "${UDC:-}" ]; then echo "$UDC"; return; fi
	for u in /sys/class/udc/*; do
		[ -e "$u" ] && { basename "$u"; return; }
	done
	die "no USB device controller (try: modprobe dummy_hcd)"
}

bind_udc() { udc_name > "$g/UDC"; }

unbind_udc() {
	if [ -n "$(cat "$g/UDC" 2>/dev/null)" ]; then echo "" > "$g/UDC"; fi
}

create() {	# VID PID bcdDevice PRODUCT
	[ -d "$g" ] && die "a gadget already exists, run: $0 down"
	grep -q '^libcomposite ' /proc/modules || modprobe libcomposite
	[ -d "$root" ] || mount -t configfs none /sys/kernel/config
	mkdir "$g"
	echo "$1" > "$g/idVendor"
	echo "$2" > "$g/idProduct"
	echo "$3" > "$g/bcdDevice"
	mkdir -p "$g/strings/0x409" "$g/configs/c.1/strings/0x409"
	echo "USB lab" > "$g/strings/0x409/manufacturer"
	echo "$4" > "$g/strings/0x409/product"
	# unique per machine, but does not disclose machine-id itself
	{ echo th1; cat /etc/machine-id 2>/dev/null || hostname; } |
		sha256sum | cut -c1-16 > "$g/strings/0x409/serialnumber"
	echo 100 > "$g/configs/c.1/MaxPower"
}

add() {		# FUNCTION.INSTANCE
	mkdir "$g/functions/$1"
	ln -s "$g/functions/$1" "$g/configs/c.1/"
}

prepare_ffs() {
	create 0x1209 0x0001 0x0204 "TH-1"
	add ffs.th1
	mkdir -p "$ffs"
	# mount(8) turns "th1" into a path if ./th1 exists: run it from an empty directory
	(cd "$ffs" && mount -t functionfs th1 "$ffs")
}

up() {
	kind=$1; shift
	case $kind in
	ffs)
		prepare_ffs
		"${TH1_DAEMON:-$here/device-ffs/th1_ffs}" "$@" "$ffs" &
		echo $! > "$pidfile"
		# binding fails until the daemon has written its descriptors
		n=0
		until [ -e "$ffs/ep1" ]; do
			n=$((n + 1))
			[ $n -lt 50 ] || die "th1_ffs did not start"
			sleep 0.1
		done
		;;
	kernel)
		grep -q '^f_th1 ' /proc/modules || modprobe f_th1 || die "f_th1.ko is not installed (make modules)"
		create 0x1209 0x0001 0x0300 "TH-1"
		add th1.0
		;;
	composite)
		create 0x1d6b 0x0104 0x0100 "Console and network"
		# Interface Association Descriptors: Miscellaneous / Common / IAD
		echo 0xEF > "$g/bDeviceClass"
		echo 0x02 > "$g/bDeviceSubClass"
		echo 0x01 > "$g/bDeviceProtocol"
		add acm.usb0
		add ncm.usb0
		;;
	sourcesink)
		create 0x1209 0x0002 0x0100 "SourceSink"
		add SourceSink.0
		;;
	*) die "unknown gadget: $kind" ;;
	esac
	bind_udc
}

# strict reverse order: configfs refuses to remove what is still referenced
down() {
	[ -d "$g" ] || return 0
	unbind_udc
	if [ -f "$pidfile" ]; then
		kill "$(cat "$pidfile")" 2>/dev/null || true
		rm -f "$pidfile"
	fi
	if grep -q " $ffs " /proc/mounts; then
		n=0
		until umount "$ffs" 2>/dev/null; do	# busy until the daemon is gone
			n=$((n + 1))
			[ $n -lt 50 ] || die "$ffs is busy"
			sleep 0.1
		done
	fi
	for l in "$g"/configs/*/*; do
		if [ -L "$l" ]; then rm "$l"; fi
	done
	for d in "$g"/configs/*/strings/* "$g"/configs/* "$g"/functions/* "$g"/strings/*; do
		if [ -d "$d" ]; then rmdir "$d"; fi
	done
	rmdir "$g"
}

case ${1:-} in
up)	[ $# -ge 2 ] || die "which gadget?"; shift; up "$@" ;;
down)	down ;;
prepare)	prepare_ffs ;;	# for systemd/th1-ffs.service, which starts the daemon
bind)	bind_udc ;;
replug)	unbind_udc; sleep "${2:-0.5}"; bind_udc ;;
status)
	if [ -d "$g" ]; then
		echo "UDC: $(cat "$g/UDC")"
		ls "$g/functions"
	else
		echo "no gadget"
	fi ;;
*)	sed -n '3,15p' "$0"; exit 2 ;;
esac
