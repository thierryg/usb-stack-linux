# Simulated system suspend, with both devices.
#
# QEMU's 9p shares do not survive a suspend: any later access to /usb blocks for
# ever.  The test copies itself to /tmp and detaches the shares first.
if [ "$0" != /tmp/th1/lab/tests/09-suspend.sh ]; then
	modprobe dummy_hcd; modprobe usb_f_fs; modprobe f_th1; modprobe th1
	cp -r /usb/th1 /tmp/th1
	pkill -f systemd-udevd			# keeps the module index mapped from 9p
	cd /; umount -l /usb "/lib/modules/$(uname -r)"
	T=/tmp/th1 exec sh /tmp/th1/lab/tests/09-suspend.sh
fi
. /tmp/th1/lab/tests/lib.sh
echo devices > /sys/power/pm_test	# suspend the devices, wait 5 s, resume
for kind in ffs kernel; do
	echo "=== $kind"
	gadget.sh up $kind; wait_for 5 hw_ready || fail "no measurement"
	echo 200 > "$(hw)/update_interval"; echo 1 > /sys/class/leds/th1::status/brightness
	h=$(hw); s=$(readlink -f "$h")
	echo freeze > /sys/power/state || { fail "suspend refused"; dmesg | grep -A20 "refusing to freeze"; }
	sleep 1.5
	wait_for 10 hw_ready && ok "$kind: measurements after resume" || fail "$kind: resume"
	[ "$(readlink -f "$(hw)")" = "$s" ] && ok "same hwmon device" || echo "note: the device was enumerated again"
	dmesg | grep -E 'th1 [0-9]|reset high|reset SuperS' | tail -4
	run th1ctl info
	gadget.sh down
done
finish
