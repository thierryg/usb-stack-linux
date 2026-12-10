#!/bin/sh
# usb2shell-check.sh -- compact, READ-ONLY exposure check for CVE-2026-98232
# ("USB2Shell": out-of-bounds access in scsi_cdl_enable() reachable by plugging
# in a malicious USB mass-storage device).
#
# This is a short companion to the full audit in the usb2shell project; it
# changes nothing, loads no module, and needs only coreutils + sysfs.
#   exit 0 = fixed / not exposed   1 = likely exposed   2 = undetermined
set -eu
KREL="${1:-$(uname -r)}"
base=$(printf '%s' "$KREL" | sed 's/^\([0-9]*\.[0-9]*\(\.[0-9]*\)\{0,1\}\).*/\1/')
maj=$(printf '%s' "$base" | cut -d. -f1); min=$(printf '%s' "$base" | cut -d. -f2)
pat=$(printf '%s' "$base" | cut -d. -f3); [ -n "$pat" ] || pat=0
case $maj in ''|*[!0-9]*) maj=0;; esac
case $min in ''|*[!0-9]*) min=0;; esac
case $pat in ''|*[!0-9]*) pat=0;; esac

verdict=undetermined; rc=2
fixed_in() { if [ "$pat" -ge "$1" ]; then verdict=fixed-upstream; rc=0; else verdict=vulnerable-upstream; rc=1; fi; }
if   [ "$maj" -lt 6 ] || { [ "$maj" -eq 6 ] && [ "$min" -lt 5 ]; }; then
  verdict="code-absent-upstream (note: some distro kernels backported CDL)"; rc=2
elif [ "$maj" -eq 6 ] && [ "$min" -eq 6  ]; then fixed_in 158
elif [ "$maj" -eq 6 ] && [ "$min" -eq 12 ]; then fixed_in 112
elif [ "$maj" -eq 6 ] && [ "$min" -eq 18 ]; then fixed_in 54
elif [ "$maj" -eq 7 ] && [ "$min" -eq 2  ]; then fixed_in 8
elif [ "$maj" -gt 7 ] || { [ "$maj" -eq 7 ] && [ "$min" -ge 3 ]; }; then verdict=fixed-upstream; rc=0
else verdict="vulnerable-upstream (end-of-life branch)"; rc=1
fi
printf 'kernel %s.%s.%s -> %s\n' "$maj" "$min" "$pat" "$verdict"

# USB mass-storage reachability (the trigger path)
sto=blocked
for m in usb_storage uas; do
  if lsmod 2>/dev/null | grep -q "^$m "; then sto=loaded
  elif modinfo "$m" >/dev/null 2>&1; then [ "$sto" = loaded ] || sto=loadable; fi
done
printf 'usb-storage/uas: %s\n' "$sto"

# USB authorization policy (a vulnerable kernel is mitigated if devices are denied)
pol="1 (accept all - default)"
for h in /sys/bus/usb/devices/usb*/authorized_default; do
  [ -e "$h" ] || continue; v=$(cat "$h" 2>/dev/null)
  [ "$v" = 0 ] && pol="0 (deny by default - mitigated)"
done
printf 'authorized_default: %s\n' "$pol"
command -v usbguard >/dev/null 2>&1 && printf 'USBGuard: installed\n'

[ "$rc" -eq 1 ] && [ "$sto" = blocked ] && { printf 'note: vulnerable kernel but usb-storage blocked -> trigger path closed\n'; rc=2; }
[ "$rc" -eq 1 ] && printf '%s\n' "$pol" | grep -q '^0' && { printf 'note: vulnerable kernel but devices denied by policy\n'; rc=2; }
exit "$rc"
