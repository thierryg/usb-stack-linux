# Hotplug without udevd (run with APPEND=lab.udev=0): libusb built with udev is
# silent, libusb built with --disable-udev works.
. /usb/th1/lab/tests/lib.sh
pkill -f systemd-udevd; sleep 1; rm -rf /run/udev
for lib in "" /opt/libusb/lib; do
	echo "== libusb: ${lib:-Debian package, with udev}"
	LD_LIBRARY_PATH=$lib 02-hotplug > /tmp/h & p=$!
	sleep 1; gadget.sh up ffs; sleep 2; gadget.sh down; sleep 1; kill $p; wait $p
	cat /tmp/h; eval "n${lib:+2}=$(grep -c . /tmp/h)"
done
[ "${n:-0}" = 0 ] && [ "$n2" = 2 ] && ok "netlink only" || fail "events: $n / $n2"
finish
