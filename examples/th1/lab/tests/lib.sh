# Helpers shared by the VM tests.  Sourced, not executed.
# shellcheck shell=sh disable=SC2034
T=${T:-/usb/th1}
PATH=$T/libusb:$T/scripts:$PATH
R=0
fail() { echo "FAIL: $*"; R=1; }
ok() { echo "ok: $*"; }
check() { d=$1; shift; if "$@" >/tmp/out 2>&1; then ok "$d"; else fail "$d (rc $?)"; cat /tmp/out; fi; }
run() { echo "\$ $*"; "$@" 2>&1; }		# show a command and its output
# wait_for SECONDS COMMAND...
wait_for() {
	n=$(($1 * 10)); shift
	until "$@" >/dev/null 2>&1; do
		n=$((n - 1)); [ $n -gt 0 ] || return 1
		sleep 0.1
	done
}
dev_is() { lsusb -d "$1" >/dev/null; }
hw() { for d in /sys/class/hwmon/hwmon*; do [ "$(cat "$d/name")" = th1 ] && echo "$d"; done; }
hw_ready() { [ -n "$(hw)" ] && cat "$(hw)/temp1_input"; }
usbdev() { for d in /sys/bus/usb/devices/*; do [ "$(cat "$d/idVendor" 2>/dev/null)" = "${1:-1209}" ] && basename "$d"; done; }
finish() {	# leave nothing loaded, then let the checkers speak
	gadget.sh down
	for m in th1 f_th1 dummy_hcd; do modprobe -r $m 2>/dev/null || rmmod $m 2>/dev/null; done
	if [ -w /sys/kernel/debug/kmemleak ]; then
		echo scan > /sys/kernel/debug/kmemleak; sleep 6
		echo scan > /sys/kernel/debug/kmemleak
		cat /sys/kernel/debug/kmemleak
	fi
	dmesg | grep -vE 'Kernel command line|Command line' | grep -E 'BUG|WARNING|KASAN|UBSAN|possible .* lock|DEBUG_LOCKS|unreferenced|Oops|hung' && R=1
	exit $R
}
modprobe dummy_hcd
