#!/bin/sh
# SPDX-License-Identifier: MIT
# usb_acquire.sh - forensic image of a USB disk: read-only, hashed, documented.
#
#   sudo usb_acquire.sh /dev/sdX OUTPUT_DIR
#
# 1. refuses a mounted disk, and anything that is not a whole USB disk;
# 2. sets the kernel's read-only flag on the disk and its partitions;
# 3. records the identity of the device and its descriptors;
# 4. images it, hashes the image, then hashes the disk again and compares.
#
# The read-only flag stops this kernel from writing.  It is not a hardware write
# blocker: the desktop's automounter may act BEFORE this script runs.  Stop it
# first (see forensic/99-usb-readonly.rules) or use a blocker for real evidence.
set -eu

die() { echo "usb_acquire.sh: $*" >&2; exit 1; }

[ $# -eq 2 ] || { sed -n '3,16p' "$0"; exit 2; }
[ "$(id -u)" = 0 ] || die "must run as root"
disk=$(readlink -f "$1") out=$2
name=$(basename "$disk")
sys=/sys/class/block/$name
[ -b "$disk" ] || die "$disk is not a block device"
[ -e "$sys/device" ] || die "$disk is a partition: image the whole disk"
case $(readlink -f "$sys/device") in */usb[0-9]*) ;; *) die "$disk is not a USB disk" ;; esac
if grep -qE "^${disk}[0-9p]* " /proc/mounts; then die "$disk is mounted: unmount it first"; fi
if [ -d "$out" ] && [ -n "$(ls -A "$out")" ]; then die "$out is not empty"; fi

need=$(blockdev --getsize64 "$disk")
mkdir -p "$out"
free=$(($(df -Pk "$out" | awk 'NR==2 {print $4}') * 1024))
[ "$free" -gt "$need" ] || die "not enough space: $need bytes needed, $free available"

for d in "$disk" "$disk"[0-9]*; do
	[ -b "$d" ] && blockdev --setro "$d"
done
[ "$(blockdev --getro "$disk")" = 1 ] || die "cannot set $disk read-only"

# the USB device is the first parent directory that has an idVendor file
usb=$(readlink -f "$sys/device")
while [ "$usb" != / ] && [ ! -e "$usb/idVendor" ]; do usb=$(dirname "$usb"); done

{
	echo "start:    $(date -u +%FT%TZ)"
	echo "host:     $(uname -srm)"
	echo "disk:     $disk, $need bytes"
	for a in idVendor idProduct bcdDevice manufacturer product serial speed; do
		[ -r "$usb/$a" ] && printf '%-9s %s\n' "$a:" "$(cat "$usb/$a")"
	done
	echo "port:     $(basename "$usb")"
} > "$out/report.txt"
cp "$usb/descriptors" "$out/descriptors.bin"

echo "imaging $disk ($need bytes)..."
# noerror,sync keeps offsets right: an unreadable block becomes zeros
rc=0
dd if="$disk" of="$out/disk.img" bs=64K iflag=fullblock conv=noerror,sync 2> "$out/dd.log" || rc=$?
truncate -s "$need" "$out/disk.img"		# sync pads the last block
if [ $rc -ne 0 ] || grep -qi 'error' "$out/dd.log"; then
	echo "read errors: yes, see dd.log" >> "$out/report.txt"
fi

img=$(sha256sum < "$out/disk.img" | cut -d' ' -f1)
echo 3 > /proc/sys/vm/drop_caches		# read the disk again, not the page cache
dev=$(sha256sum < "$disk" | cut -d' ' -f1)
{
	echo "sha256 image: $img"
	echo "sha256 disk:  $dev"
	echo "end:      $(date -u +%FT%TZ)"
} >> "$out/report.txt"
(cd "$out" && sha256sum report.txt descriptors.bin disk.img dd.log > SHA256SUMS)
chmod -R a-w "$out"/*
[ "$img" = "$dev" ] || die "the hashes differ: read errors, or the disk changed"
echo "verified: $img"
