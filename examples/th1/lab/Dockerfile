# USB lab: one image is both the build environment (kernel, modules, libusb
# programs) and, once exported to a disk image, the root file system of the VM.
FROM debian:trixie-slim

RUN apt-get update && apt-get install -y --no-install-recommends \
	bc bison bzip2 ca-certificates curl dwarves flex gcc libc6-dev libelf-dev \
	libssl-dev make perl python3 xz-utils \
	libusb-1.0-0-dev pkg-config valgrind strace \
	e2fsprogs ethtool iproute2 iputils-ping kmod procps udev usbutils \
	tcpdump tshark dosfstools file \
	&& rm -rf /var/lib/apt/lists/*

# Reference version of libusb, next to the Debian one.  Built without udev: it
# then listens to the kernel's netlink events and works without udevd.
ARG LIBUSB=1.0.30
ARG LIBUSB_SHA256=fea36f34f9156400209595e300840767ab1a385ede1dc7ee893015aea9c6dbaf
RUN cd /tmp \
	&& curl -fsSLO https://github.com/libusb/libusb/releases/download/v${LIBUSB}/libusb-${LIBUSB}.tar.bz2 \
	&& echo "${LIBUSB_SHA256}  libusb-${LIBUSB}.tar.bz2" | sha256sum -c \
	&& tar xf libusb-${LIBUSB}.tar.bz2 && cd libusb-${LIBUSB} \
	&& ./configure --prefix=/opt/libusb --disable-udev --disable-static >/dev/null \
	&& make -j"$(nproc)" >/dev/null && make install >/dev/null \
	&& rm -rf /tmp/libusb-*

# No init system in the image: "poweroff" is the reboot(2) system call.
COPY init /sbin/lab-init
RUN printf '%s\n' '#!/usr/bin/python3' 'import ctypes, os' 'os.sync()' \
	'ctypes.CDLL(None).reboot(0x4321FEDC)' > /usr/local/sbin/poweroff \
	&& chmod 755 /sbin/lab-init /usr/local/sbin/poweroff && echo usb-lab > /etc/hostname \
	&& echo 0123456789abcdef0123456789abcdef > /etc/machine-id
