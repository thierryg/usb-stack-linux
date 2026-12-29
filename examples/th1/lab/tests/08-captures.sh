# Record the captures analysed in chapters 17 and 18, in /usb/captures.
. /usb/th1/lab/tests/lib.sh
out=/usb/captures; mkdir -p $out
modprobe usbmon
bus=$(for u in /sys/bus/usb/devices/usb*; do grep -q ummy "$u/manufacturer" "$u/product" && cat "$u/busnum"; done | head -1)
echo "dummy bus: $bus"
start() { dumpcap -q -i "usbmon$bus" -B 32 -w "/tmp/$1" 2>/tmp/dc & cap=$!; sleep 1.5; }
stop() { sleep 0.5; kill -INT $cap; wait $cap; cp "/tmp/$1" $out/; ls -l "$out/$1"; }

echo "== TH-1, vendor tool, text and pcapng"
gadget.sh up ffs; wait_for 5 dev_is 1209:0001; modprobe -r th1
cat /sys/bus/usb/devices/"$(usbdev)"/descriptors > $out/th1.descriptors.bin
lsusb -v -d 1209:0001 > $out/th1.lsusb.txt 2>/dev/null
start th1-idle.pcapng; vendor=/usb/th1/vendor/th1-panel; $vendor show; $vendor show; stop th1-idle.pcapng
timeout 20 cat "/sys/kernel/debug/usb/usbmon/${bus}u" > $out/th1.usbmon.txt & t=$!
start th1-actions.pcapng
$vendor show; $vendor light-on; sleep 0.3; $vendor show; $vendor fast; $vendor turbo; $vendor light-off
stop th1-actions.pcapng; kill $t
start th1-stream.pcapng; $vendor fast; timeout 8 th1ctl stream >/dev/null; stop th1-stream.pcapng
gadget.sh down

echo "== enumeration, seen by usbmon"
start enumeration.pcapng; gadget.sh up ffs; wait_for 5 hw_ready; stop enumeration.pcapng; gadget.sh down

echo "== corrupt reports"
gadget.sh up ffs -f csum -n 4; wait_for 5 dev_is 1209:0001; modprobe -r th1
start th1-badcsum.pcapng; $vendor fast; timeout 3 th1ctl stream >/dev/null; stop th1-badcsum.pcapng
gadget.sh down

echo "== keyboard injecting text"
g=/sys/kernel/config/usb_gadget/kbd; mkdir $g; cd $g || exit 1
echo 0x1209 > idVendor; echo 0x0003 > idProduct
mkdir -p strings/0x409 configs/c.1 functions/hid.usb0
echo "Generic Keyboard" > strings/0x409/product; echo LAB-KBD-1 > strings/0x409/serialnumber
echo 1 > functions/hid.usb0/protocol; echo 1 > functions/hid.usb0/subclass; echo 8 > functions/hid.usb0/report_length
printf '\005\001\011\006\241\001\005\007\031\340\051\347\025\000\045\001\165\001\225\010\201\002\225\001\165\010\201\003\225\005\165\001\005\010\031\001\051\005\221\002\225\001\165\003\221\003\225\006\165\010\025\000\045\145\005\007\031\000\051\145\201\000\300' > functions/hid.usb0/report_desc
ln -s functions/hid.usb0 configs/c.1/; modprobe usbhid
start keyboard.pcapng; ls /sys/class/udc | head -1 > UDC
wait_for 5 test -e /sys/bus/hid/devices; sleep 1.5
cp /sys/bus/hid/devices/*:1209:0003.*/report_descriptor $out/keyboard.rd.bin; chmod u+w $out/keyboard.rd.bin
python3 - <<'P'
import time
K = {c: 4 + i for i, c in enumerate("abcdefghijklmnopqrstuvwxyz")}
K.update({" ": 0x2C, "\n": 0x28, "-": 0x2D, "/": 0x38})
with open("/dev/hidg0", "wb", buffering=0) as f:
    f.write(bytes([8, 0, 0x15, 0, 0, 0, 0, 0])); f.write(bytes(8)); time.sleep(0.4)   # GUI-r
    for c in "echo this text was typed by a usb device\n":
        f.write(bytes([0, 0, K[c], 0, 0, 0, 0, 0])); f.write(bytes(8))
P
stop keyboard.pcapng; echo "" > UDC; rm configs/c.1/hid.usb0; rmdir configs/c.1 functions/hid.usb0 strings/0x409; cd /; rmdir $g

echo "== mass storage"
truncate -s 16M /tmp/key.img; mke2fs -q -t ext4 -L EVIDENCE -O ^has_journal /tmp/key.img
modprobe libcomposite; g=/sys/kernel/config/usb_gadget/key; mkdir $g; cd $g || exit 1
echo 0x1209 > idVendor; echo 0x0004 > idProduct
mkdir -p strings/0x409 configs/c.1 functions/mass_storage.0
echo "Lab" > strings/0x409/manufacturer; echo "Lab Key" > strings/0x409/product; echo LAB-KEY-0001 > strings/0x409/serialnumber
echo /tmp/key.img > functions/mass_storage.0/lun.0/file; echo 1 > functions/mass_storage.0/lun.0/removable
ln -s functions/mass_storage.0 configs/c.1/; modprobe usb-storage
start storage.pcapng; ls /sys/class/udc | head -1 > UDC
wait_for 10 test -b /dev/sda || fail "no disk"; mkdir -p /mnt/k; mount /dev/sda /mnt/k
seq 1 20000 > /mnt/k/ledger.txt; echo "quarterly figures, confidential" > /mnt/k/secret.txt
sha256sum /mnt/k/* | sed 's|/mnt/k/||' > $out/storage.sha256; umount /mnt/k; sync; stop storage.pcapng

echo "== acquisition"
/usb/forensic/usb_acquire.sh /dev/sda /tmp/case && cat /tmp/case/report.txt && (cd /tmp/case && sha256sum -c SHA256SUMS)
[ "$(sha256sum </tmp/case/disk.img)" = "$(sha256sum </tmp/key.img)" ] && ok "image identical to the backing file" || fail image
dd if=/dev/zero of=/dev/sda bs=4k count=1 oflag=direct 2>/dev/null && fail "disk still writable" || ok "writes refused"
mount /dev/sda /mnt/k 2>/dev/null; /usb/forensic/usb_acquire.sh /dev/sda /tmp/case2 && fail "mounted disk accepted" || ok "mounted disk refused"
umount /mnt/k
/usb/forensic/usb_evidence.sh /tmp/ev; cat /tmp/ev/interfaces.txt
echo "" > UDC; sleep 1; echo "== history"
dmesg | python3 /usb/forensic/usb_history.py - | tee $out/history.txt; dmesg > $out/kern.log
python3 /usb/forensic/usb_history.py --storage --csv $out/kern.log
rm configs/c.1/mass_storage.0; rmdir configs/c.1 functions/mass_storage.0 strings/0x409; cd /; rmdir $g
finish
