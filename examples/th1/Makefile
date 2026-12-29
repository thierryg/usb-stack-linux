# TH-1 project.  Normally run through lab/run.sh, in the lab container.
#
#   make                     user-space programs
#   make modules KDIR=...    th1.ko and f_th1.ko
#   make check               unit tests, no device needed
#   make handout             files given to trainees (stripped programs, skeletons)

CFLAGS  ?= -O2 -g
CFLAGS  += -std=gnu11 -Wall -Wextra
PKGCONF ?= pkg-config
USB_CFLAGS = $(shell $(PKGCONF) --cflags libusb-1.0)
USB_LIBS   = $(shell $(PKGCONF) --libs libusb-1.0)
KDIR    ?= /lib/modules/$(shell uname -r)/build

PROGS = device-ffs/th1_ffs libusb/01-enum libusb/02-hotplug libusb/03-bulk \
	libusb/th1ctl libusb/test_decode vendor/th1-panel

all: $(PROGS)

device-ffs/th1_ffs: device-ffs/th1_ffs.c libusb/th1_proto.h
	$(CC) $(CFLAGS) -pthread -o $@ $<

libusb/th1ctl libusb/test_decode: %: %.c libusb/th1.c libusb/th1.h libusb/th1_proto.h
	$(CC) $(CFLAGS) $(USB_CFLAGS) -o $@ $< libusb/th1.c $(USB_LIBS) -lm

libusb/0%: libusb/0%.c libusb/th1_proto.h
	$(CC) $(CFLAGS) $(USB_CFLAGS) -o $@ $< $(USB_LIBS)

vendor/th1-panel: vendor/th1-panel.c
	$(CC) $(CFLAGS) $(USB_CFLAGS) -o $@ $< $(USB_LIBS)

modules:
	$(MAKE) -C $(KDIR) M=$(CURDIR)/kernel-host modules
	$(MAKE) -C $(KDIR) M=$(CURDIR)/kernel-gadget modules

check: libusb/test_decode
	./libusb/test_decode

handout: all
	rm -rf handout
	mkdir -p handout/lab4 handout/lab5 handout/lab6/kernel-host handout/lab6/libusb
	$(CC) $(CFLAGS) -DBLACKBOX -pthread -s -o handout/lab4/device device-ffs/th1_ffs.c
	strip -s -o handout/lab4/th1-panel vendor/th1-panel
	python3 scripts/mkskeleton.py libusb/th1.c \
		find_endpoint th1_get_status ctrl_out th1_decode report_done th1_stream \
		> handout/lab5/th1.c
	cp libusb/th1.h libusb/th1ctl.c libusb/test_decode.c handout/lab5/
	cp labs/th1_proto_todo.h handout/lab5/th1_proto.h
	python3 scripts/mkskeleton.py kernel-host/th1.c \
		th1_complete th1_retry th1_stop th1_probe th1_led_unregister th1_disconnect \
		> handout/lab6/kernel-host/th1.c
	cp kernel-host/Kbuild handout/lab6/kernel-host/
	cp libusb/th1_proto.h handout/lab6/libusb/

clean:
	rm -f $(PROGS)
	rm -rf handout
	for d in kernel-host kernel-gadget; do \
		(cd $$d && rm -rf *.o *.ko *.mod *.mod.c .*.cmd .tmp* Module.symvers modules.order .module-common.o); \
	done

.PHONY: all modules check handout clean
