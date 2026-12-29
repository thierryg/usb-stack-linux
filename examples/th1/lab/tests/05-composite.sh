# Lab 2: composite gadget, both ends on the same machine.
. /usb/th1/lab/tests/lib.sh
gadget.sh up composite
wait_for 5 test -e /dev/ttyACM0 || fail "no ttyACM0"
run lsusb -t
run /usb/reverse/usbclass.py
run ls -l /dev/ttyACM0 /dev/ttyGS0
stty -F /dev/ttyGS0 raw -echo; stty -F /dev/ttyACM0 raw -echo
timeout 5 head -n1 /dev/ttyACM0 > /tmp/rx & sleep 0.5; echo "hello from the gadget" > /dev/ttyGS0; wait
grep -q hello /tmp/rx && ok "serial" || fail serial
run ip -br link
g=$(cat /sys/kernel/config/usb_gadget/th1/functions/ncm.usb0/ifname)
h=$(for i in /sys/class/net/*; do [ "$(basename "$(readlink -f "$i/device/driver")")" = cdc_ncm ] && basename "$i"; done)
echo "gadget side: $g, host side: $h"
ip netns add dev; ip link set "$g" netns dev 2>/dev/null || echo "(no network namespaces)"
run modprobe -R "$(cat /sys/bus/usb/devices/"$(usbdev 1d6b | grep -v usb)":1.0/modalias)"
finish
