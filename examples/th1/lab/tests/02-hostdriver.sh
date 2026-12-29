# th1.ko against the FunctionFS device.
. /usb/th1/lab/tests/lib.sh
gadget.sh up ffs
wait_for 5 hw_ready || fail "th1.ko not loaded by its alias, or no measurement"
dmesg | grep -E 'th1 [0-9]' | tail -1
h=$(hw)
run lsusb -t
run cat "$h/temp1_input" "$h/humidity1_input" "$h/update_interval"
echo 100 > "$h/update_interval"; [ "$(cat "$h/update_interval")" = 100 ] || fail interval
echo 5 > "$h/update_interval"; [ "$(cat "$h/update_interval")" = 50 ] || fail "clamping"
led=/sys/class/leds/th1::status
echo 1 > $led/brightness; th1ctl info | tee /tmp/i; grep -q 'led 1' /tmp/i || fail "led"
wait_for 5 hw_ready && ok "th1.ko bound again after th1ctl" || fail "not rebound"
h=$(hw)
grep -o 'timer\|heartbeat' $led/trigger | head -2
modprobe ledtrig-timer; echo timer > $led/trigger && sleep 1 && ok "timer trigger" || fail trigger
echo none > $led/trigger

echo "== 50 unbind/bind cycles"
i=$(basename "$(readlink -f "$h/device")"); d=/sys/bus/usb/drivers/th1
n=0; while [ $n -lt 50 ]; do
	echo "$i" > $d/unbind || fail unbind; echo "$i" > $d/bind || fail bind
	n=$((n + 1))
done
wait_for 5 hw_ready && ok "50 cycles" || fail "after the cycles"

echo "== readers during unbind"
(while :; do cat /sys/class/hwmon/hwmon*/temp1_input; done >/dev/null 2>&1) & r1=$!
(while :; do echo 1 > $led/brightness; echo 0 > $led/brightness; done >/dev/null 2>&1) & r2=$!
n=0; while [ $n -lt 20 ]; do echo "$i" > $d/unbind; echo "$i" > $d/bind; n=$((n + 1)); done
kill $r1 $r2; ok "20 cycles under load"

echo "== unplug/replug"
n=0; while [ $n -lt 10 ]; do gadget.sh replug 0.2; sleep 0.5; n=$((n + 1)); done
wait_for 5 hw_ready && ok replug || fail replug

echo "== reset"
wait_for 5 hw_ready; echo 200 > "$(hw)/update_interval"
usbreset 1209:0001; sleep 1
wait_for 5 hw_ready && [ "$(cat "$(hw)/update_interval")" = 200 ] && ok reset || fail reset

finish
