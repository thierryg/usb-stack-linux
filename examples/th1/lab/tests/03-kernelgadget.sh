# f_th1.ko in front of the same th1.ko and th1ctl.
. /usb/th1/lab/tests/lib.sh
gadget.sh up kernel
wait_for 5 hw_ready || fail "no measurement"
dmesg | grep -E 'th1 [0-9]' | tail -1
f=/sys/kernel/config/usb_gadget/th1/functions/th1.0
run cat "$(hw)/temp1_input"
echo 100 > "$(hw)/update_interval"
echo -1234 > $f/temp; echo 9999 > $f/hum; sleep 1
run cat "$(hw)/temp1_input" "$(hw)/humidity1_input"
[ "$(cat "$(hw)/temp1_input")" = -12340 ] && ok "negative temperature" || fail sign
echo 10001 > $f/hum 2>/dev/null && fail "range"
run th1ctl info
run th1ctl stream 3
run th1ctl period 20; th1ctl period 20 2>/dev/null && fail "20 ms accepted"
wait_for 5 hw_ready
echo "== 10 set-up/tear-down cycles while streaming"
n=0; while [ $n -lt 10 ]; do
	th1ctl stream >/dev/null 2>&1 & sleep 0.6
	gadget.sh down || fail down; wait; gadget.sh up kernel || fail up; sleep 0.6; n=$((n + 1))
done
wait_for 5 hw_ready && ok "10 cycles" || fail "after the cycles"
echo "== unbind of the host driver at random moments"
i=$(usbdev):1.0; n=0
while [ $n -lt 30 ]; do echo "$i" > /sys/bus/usb/drivers/th1/unbind; echo "$i" > /sys/bus/usb/drivers/th1/bind; n=$((n + 1)); done
finish
