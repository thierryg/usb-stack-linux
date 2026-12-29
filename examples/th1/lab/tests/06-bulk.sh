# Lab 3: synchronous versus asynchronous throughput (meaningful without DEBUG).
. /usb/th1/lab/tests/lib.sh
gadget.sh up sourcesink
wait_for 5 dev_is 1209:0002 || fail "no enumeration"
for q in 0 1 2 4 8 16 32; do 03-bulk -d 3 -q $q || fail "depth $q"; done
echo "== block size, 8 transfers in flight"
for s in 512 4096 16384 65536 262144; do 03-bulk -d 2 -q 8 -s $s || fail "size $s"; done
finish
