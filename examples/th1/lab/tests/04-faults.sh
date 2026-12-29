# Fault injection: every kind of misbehaviour, in front of both drivers.
. /usb/th1/lab/tests/lib.sh
for f in csum short stall flood; do
	echo "=== fault: $f"
	dmesg -C
	gadget.sh up ffs -f $f -n 4
	wait_for 5 hw_ready || fail "$f: no measurement"
	echo 50 > "$(hw)/update_interval"; sleep 2
	hw_ready >/dev/null && ok "th1.ko survives $f" || fail "th1.ko: $f"
	dmesg | grep -E 'th1 .*(malformed|URB|restart|suppressed)' | head -3
	timeout 10 th1ctl stream 12 > /tmp/s 2>/tmp/e; rc=$?
	cat /tmp/e; tail -1 /tmp/s
	[ $rc -eq 0 ] && [ "$(wc -l </tmp/s)" = 12 ] && ok "th1ctl survives $f" || fail "th1ctl: $f rc $rc"
	gadget.sh down
done
finish
