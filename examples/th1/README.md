# TH-1: from an unknown USB device to a kernel driver

Project of the course *The Linux USB Stack* ([book](../../docs/usb-stack-linux.md), Parts V and VII).
A fictional USB thermo-hygrometer is emulated, analysed, driven with libusb, driven by a kernel module, and
rebuilt as a kernel gadget. No hardware is needed.

| Path | Content |
|---|---|
| `libusb/th1_proto.h` | the protocol, shared by the four programs |
| `device-ffs/th1_ffs.c` | the emulated device (FunctionFS), with fault injection |
| `libusb/01-enum.c`, `02-hotplug.c`, `03-bulk.c` | libusb examples |
| `libusb/th1.c`, `th1.h`, `th1ctl.c`, `test_decode.c` | user-space driver, tool, unit tests |
| `kernel-host/th1.c` | host driver: hwmon and LED class |
| `kernel-gadget/f_th1.c` | gadget function, with configfs attributes |
| `scripts/gadget.sh` | builds and removes the gadgets through configfs |
| `scripts/mkskeleton.py`, `labs/`, `vendor/` | material for the labs (`make handout`) |
| `systemd/` | boot integration of a gadget |
| `lab/` | Dockerfile, kernel configuration, VM launcher, tests |

## Quick start

```sh
lab/lab.sh setup        # container image, kernel 7.3.11, programs, modules
lab/lab.sh vm           # shell in the VM; the examples are in /usb
```

In the VM:

```sh
modprobe dummy_hcd
cd /usb/th1
scripts/gadget.sh up ffs                 # the TH-1 appears, th1.ko loads by itself
cat /sys/class/hwmon/hwmon0/temp1_input
libusb/th1ctl stream 5
scripts/gadget.sh down
scripts/gadget.sh up kernel              # same thing with f_th1.ko
```

## Tests

```sh
lab/lab.sh test                          # every test, one VM each
DEBUG=1 lab/lab.sh kernel                # kernel with KASAN, lockdep, kmemleak...
DEBUG=1 lab/lab.sh build && DEBUG=1 lab/lab.sh test
SS=1 lab/lab.sh test 01-userspace        # SuperSpeed bus
KVER=6.8.12 DEBUG=1 lab/lab.sh kernel    # another kernel version
lab/analyse.sh ~/.cache/usb-lab/src/captures   # after test 08: reverse and forensic tools
```

A test fails on a wrong result **and** on any kernel warning. One known failure: `05-composite` with `DEBUG=1` on
7.3.11, a leak in the kernel's own network gadget code (Section 15.7 of the book). Results: Section 29.4 of the book.

Requirements: Docker, `qemu-system-x86_64`, `/dev/kvm`. The work directory is `~/.cache/usb-lab`
(`WORK=` to change it); the repository itself receives no build product.

The sources are MIT or GPL-2.0-only, as stated on the first line of each file.
