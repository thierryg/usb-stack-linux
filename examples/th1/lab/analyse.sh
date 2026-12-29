#!/bin/sh
# SPDX-License-Identifier: MIT
# analyse.sh - run every reverse and forensic tool on the captures of test 08,
# and check their conclusions.  No VM needed: python3, tshark, e2fsprogs, gcc.
#   analyse.sh DIRECTORY_OF_CAPTURES
set -u
export LC_ALL=C
c=$(cd "${1:?directory}" && pwd)
ex=$(cd "$(dirname "$0")/../.." && pwd)
r=$ex/reverse f=$ex/forensic tmp=$(mktemp -d) rc=0
trap 'rm -rf "$tmp"' EXIT
expect() {	# TEXT, output on stdin
	tee "$tmp/o"; grep -qF -- "$1" "$tmp/o" && echo "ok: $1" || { echo "FAIL: $1"; rc=1; }
}
echo "== descriptors"; "$r/usbdesc.py" "$c/th1.descriptors.bin" | expect "endpoint 81  interrupt IN  8 bytes"
echo "== inventory"; "$r/requests.py" "$c/th1-actions.pcapng" | expect "(refused)"
echo "== comparison"; "$r/requests.py" "$c/th1-idle.pcapng" --diff "$c/th1-actions.pcapng" | expect "bRequest=03 wValue=0001"
echo "== fields"; "$r/fields.py" "$c/th1-stream.pcapng" --ep 81 | expect "last byte(s) = XOR over bytes 0-6"
echo "== replay"
dev=$("$r/usbcap.py" "$c/th1-actions.pcapng" | awk '/bmRequestType=41/ {print $2; exit}')
"$r/replay.py" "$c/th1-actions.pcapng" --dev "$dev" --id 1209:0001 > "$tmp/replay.c" && cp "$tmp/replay.c" "$c/"
grep -q 'LIBUSB_ERROR_PIPE' "$tmp/replay.c" && echo "ok: replay generated for $dev" || { echo "FAIL: replay"; rc=1; }
echo "== HID report descriptor"; "$r/hidrd.py" "$c/keyboard.rd.bin" | expect "Input report: 64 bits (8 bytes)"
echo "== keystrokes"; "$f/hid_keys.py" "$c/keyboard.pcapng" | expect "INJECTION SUSPECTED"
echo "== disk rebuilt from the capture"
"$f/msc_carve.py" "$c/storage.pcapng" -o "$tmp/disk.img" | expect "written:"
for n in ledger.txt secret.txt; do debugfs -R "cat $n" "$tmp/disk.img" 2>/dev/null > "$tmp/$n"; done
(cd "$tmp" && sha256sum -c "$c/storage.sha256" 2>&1 | grep -v lost+found) | expect "secret.txt: OK"
echo "== Wireshark dissector"
if command -v tshark >/dev/null; then
	tshark -X "lua_script:$r/th1.lua" -r "$c/th1-actions.pcapng" -Y th1 2>/dev/null | head -12 | expect "SET_PERIOD 20"
	tshark -X "lua_script:$r/th1.lua" -r "$c/th1-badcsum.pcapng" -Y th1.csum.bad 2>/dev/null | head -3 | expect "BAD CHECKSUM"
fi
exit $rc
