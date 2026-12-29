# FunctionFS device, libusb examples and th1ctl.
. /usb/th1/lab/tests/lib.sh
gadget.sh up ffs
wait_for 5 dev_is 1209:0001 || fail "no enumeration"
run lsusb -t
run 01-enum
run th1ctl info
run th1ctl led on
run th1ctl stream 4
run th1ctl read
run th1ctl period 20; th1ctl period 20 2>/dev/null && fail "20 ms accepted"
run th1ctl period 100
run th1ctl info | tee /tmp/i; grep -q 'period 100 ms  led 1' /tmp/i || fail "state"
run th1ctl period 70000 && fail "70000 accepted"
s=$(cat /sys/kernel/config/usb_gadget/th1/strings/0x409/serialnumber)
check "open by serial" th1ctl -s "$s" info
th1ctl -s nope info 2>/dev/null && fail "wrong serial accepted"

echo "== valgrind, SIGTERM while streaming"
valgrind -q --leak-check=full --show-leak-kinds=definite,possible --error-exitcode=9 \
	th1ctl stream >/tmp/s 2>/tmp/v & p=$!
sleep 6; kill -TERM $p; wait $p; rc=$?
[ $rc -eq 0 ] && [ -s /tmp/s ] && ok "clean stop, $(wc -l </tmp/s) samples" || { fail "valgrind rc $rc"; cat /tmp/v; }

echo "== unplug while streaming"
th1ctl stream >/tmp/s 2>/tmp/e & p=$!
sleep 1; t0=$(date +%s%N); echo "" > /sys/kernel/config/usb_gadget/th1/UDC; wait $p; rc=$?
ms=$((($(date +%s%N) - t0) / 1000000)); cat /tmp/e
[ $rc -ne 0 ] && [ $ms -lt 1000 ] && ok "returned after $ms ms" || fail "rc $rc after $ms ms"

echo "== hotplug"
02-hotplug 3 > /tmp/h & p=$!
sleep 1; dummy=$(ls /sys/class/udc | head -1); echo "$dummy" > /sys/kernel/config/usb_gadget/th1/UDC
sleep 2; gadget.sh replug 1; wait_for 8 sh -c "! kill -0 $p"; cat /tmp/h
[ "$(grep -c arrived /tmp/h)" = 2 ] && ok hotplug || fail hotplug
kill $p 2>/dev/null

echo "== libusb 1.0.30"
LD_LIBRARY_PATH=/opt/libusb/lib run th1ctl stream 2
check "unit tests" test_decode
finish
