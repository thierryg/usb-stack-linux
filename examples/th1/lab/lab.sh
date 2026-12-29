#!/bin/sh
# SPDX-License-Identifier: MIT
# lab.sh - build and run the USB lab (container for builds, QEMU VM for tests).
#
#   lab.sh image            build the container image and the VM disk
#   lab.sh kernel           download and build the kernel
#   lab.sh build            programs, th1.ko, f_th1.ko, trainee handout
#   lab.sh vm               interactive VM
#   lab.sh test [NAME...]   run lab/tests/NAME.sh in the VM (default: all)
#   lab.sh setup            image + kernel + build
#   lab.sh purge            remove the work directory and the container image
#
# Environment:
#   KVER=7.3.11      kernel version        DEBUG=1   KASAN, lockdep, kmemleak...
#   JOBS=8           parallel jobs         WORK=DIR  work directory (~/.cache/usb-lab)
#   SS=1             dummy_hcd in SuperSpeed mode
#   APPEND="..."     more kernel parameters, e.g. lab.udev=0
#   QEMU_ARGS="..."  more QEMU options, e.g. -device usb-host,...
set -eu

lab=$(cd "$(dirname "$0")" && pwd)
examples=$(cd "$lab/../.." && pwd)
KVER=${KVER:-7.3.11}
WORK=${WORK:-${XDG_CACHE_HOME:-$HOME/.cache}/usb-lab}
JOBS=${JOBS:-$(nproc)}
image=usb-lab
suffix=${DEBUG:+-debug}
out=$WORK/build-$KVER$suffix

mkdir -p "$WORK"
WORK=$(cd "$WORK" && pwd)
src=$WORK/src
top=$src/th1

# Everything is built and run from a copy: the repository stays free of binaries,
# and may sit on a file system that the Docker daemon cannot mount (FUSE, NFS).
sync_src() {
	mkdir -p "$src"
	(
		flock 9			# several builds may start at the same time
		for d in th1 reverse forensic; do
			cp -ru --preserve=timestamps "$examples/$d" "$src/"
		done
		find "$src" -name '.fuse_hidden*' -delete
	) 9> "$WORK/.lock"
}

dock() {
	docker run --rm -u "$(id -u):$(id -g)" -e HOME=/tmp -e KBUILD_BUILD_USER=lab -e KBUILD_BUILD_HOST=lab \
		-v "$WORK:$WORK" -w "$WORK" "$image" "$@"
}

do_image() {
	docker build -t "$image" "$lab"
	# as root in the container, so that the files keep their owners
	docker run --rm -v "$WORK:/out" "$image" sh -c '
		mkdir /r && tar --one-file-system -C / --exclude=./r --exclude=./out \
			--exclude=./proc --exclude=./sys --exclude=./dev -cf - . | tar -C /r -xpf - &&
		mkdir -p /r/proc /r/sys /r/dev && rm -f /out/rootfs.img &&
		mke2fs -q -t ext4 -d /r /out/rootfs.img 2500M &&
		chown '"$(id -u):$(id -g)"' /out/rootfs.img'
}

do_kernel() {
	ksrc=$WORK/linux-$KVER
	if [ ! -d "$ksrc" ]; then
		(cd "$WORK" &&
		 url=https://cdn.kernel.org/pub/linux/kernel/v${KVER%%.*}.x &&
		 curl -fO "$url/linux-$KVER.tar.xz" &&
		 curl -fs "$url/sha256sums.asc" | grep " linux-$KVER.tar.xz\$" | sha256sum -c &&
		 tar xf "linux-$KVER.tar.xz" && rm "linux-$KVER.tar.xz")
	fi
	mkdir -p "$out"
	sync_src
	dock sh -ec "
		cd $ksrc
		make -s O=$out allnoconfig
		scripts/kconfig/merge_config.sh -m -O $out $out/.config \
			$top/lab/kernel.config ${DEBUG:+$top/lab/debug.config} >/dev/null
		make -s O=$out olddefconfig
		cat $top/lab/kernel.config ${DEBUG:+$top/lab/debug.config} | grep '^CONFIG' |
			while read -r l; do grep -qxF \"\$l\" $out/.config || echo \"not set: \$l\"; done
		nice make -s O=$out -j$JOBS bzImage modules
		make -s O=$out INSTALL_MOD_PATH=$out/mod modules_install"
}

do_build() {
	sync_src
	dock make -s -C "$top" all handout check
	# modules: one copy per kernel, so that several versions can coexist
	rm -rf "$out/th1" && mkdir -p "$out/th1"
	cp -r "$top/libusb" "$top/kernel-host" "$top/kernel-gadget" "$top/Makefile" "$out/th1/"
	dock make -s -C "$out/th1" modules KDIR="$out" W=1
	dock sh -ec "install -D -t $(echo "$out"/mod/lib/modules/*)/updates \
		$out/th1/kernel-host/th1.ko $out/th1/kernel-gadget/f_th1.ko
		depmod -b $out/mod $(basename "$out"/mod/lib/modules/*)"
}

vm() {	# extra kernel parameters
	[ -r /dev/kvm ] && accel="-accel kvm -cpu host" || accel="-accel tcg -cpu max"
	sync_src
	# shellcheck disable=SC2086
	qemu-system-x86_64 $accel -smp 4 -m "${MEM:-2048}" -nographic -no-reboot \
		-kernel "$out/arch/x86/boot/bzImage" \
		-append "root=/dev/vda rw console=ttyS0 init=/sbin/lab-init panic=1 \
			lab.kver=$KVER dummy_hcd.is_super_speed=${SS:-0} ${APPEND:-} $*" \
		-drive "file=$WORK/rootfs.img,if=virtio,format=raw,snapshot=on" \
		-virtfs "local,path=$src,mount_tag=usb,security_model=none" \
		-virtfs "local,path=$(echo "$out"/mod/lib/modules/*),mount_tag=modules,security_model=none" \
		-device qemu-xhci ${QEMU_ARGS:-}
}

do_test() {
	[ $# -gt 0 ] || set -- $(cd "$lab/tests" && ls [0-9]*.sh | sed 's/\.sh$//')
	failed=
	for t in "$@"; do
		log=$WORK/log-$KVER$suffix${SS:+-ss}-$t.txt
		if ! timeout "${TIMEOUT:-300}" "$lab/lab.sh" vm-run "$t" </dev/null >"$log" 2>&1; then
			failed="$failed $t"; res=FAILED
		elif grep -q '^LAB-EXIT 0' "$log" && ! grep -qE \
			'BUG:|WARNING:|KASAN|possible (recursive|circular)|suspicious RCU|unreferenced object|Oops|FAIL' "$log"; then
			res=ok
		else
			failed="$failed $t"; res=FAILED
		fi
		echo "$KVER$suffix${SS:+ SS}  $t  $res  ($log)"
	done
	[ -z "$failed" ]
}

cmd=${1:-help}
[ $# -gt 0 ] && shift

case $cmd in
image)	do_image ;;
kernel)	do_kernel ;;
build)	do_build ;;
setup)	do_image; do_kernel; do_build ;;
vm)	vm "$@" ;;
vm-run)	vm "quiet lab.run=th1/lab/tests/$1.sh" ;;
test)	do_test "$@" ;;
purge)	rm -rf "$WORK"; docker rmi "$image" ;;
*)	sed -n '3,20p' "$lab/lab.sh" ;;
esac
