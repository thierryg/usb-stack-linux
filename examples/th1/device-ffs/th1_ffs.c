// SPDX-License-Identifier: GPL-2.0-only
/*
 * th1_ffs - emulated TH-1 thermo-hygrometer, FunctionFS daemon.
 *
 * Usage: th1_ffs [-f FAULT] [-n N] FFS_MOUNTPOINT
 *
 *   -f csum    corrupt the checksum of one report out of N
 *   -f short   send one 5-byte report out of N
 *   -f stall   halt the interrupt endpoint once, at report N
 *   -f flood   ignore the period and send reports back to back
 *   -n N       fault period (default 5)
 *
 * The daemon writes its descriptors and strings to ep0, reports readiness
 * (sd_notify protocol, no library needed), then serves ep0 events in the main
 * thread while a second thread feeds the interrupt endpoint.
 */
#include <asm/byteorder.h>
#include <endian.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/usb/functionfs.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "../libusb/th1_proto.h"

#define FW_MAJOR 2
#define FW_MINOR 4

/* ---------- descriptors: one set per speed --------------------------- */

/* htole16() and htole32() are not constant expressions with every libc */
#define LE16(x) __constant_cpu_to_le16(x)
#define LE32(x) __constant_cpu_to_le32(x)

struct func_desc {
	struct usb_interface_descriptor intf;
	struct usb_endpoint_descriptor_no_audio ep;
} __attribute__((packed));

struct func_desc_ss {
	struct usb_interface_descriptor intf;
	struct usb_endpoint_descriptor_no_audio ep;
	struct usb_ss_ep_comp_descriptor comp;
} __attribute__((packed));

#define INTF_DESC {						\
	.bLength = sizeof(struct usb_interface_descriptor),	\
	.bDescriptorType = USB_DT_INTERFACE,			\
	.bNumEndpoints = 1,					\
	.bInterfaceClass = USB_CLASS_VENDOR_SPEC,		\
	.iInterface = 1,					\
}
#define EP_DESC(interval) {						\
	.bLength = sizeof(struct usb_endpoint_descriptor_no_audio),	\
	.bDescriptorType = USB_DT_ENDPOINT,				\
	.bEndpointAddress = 1 | USB_DIR_IN,				\
	.bmAttributes = USB_ENDPOINT_XFER_INT,				\
	.wMaxPacketSize = LE16(sizeof(struct th1_report)), \
	.bInterval = (interval),					\
}

static const struct {
	struct usb_functionfs_descs_head_v2 head;
	__le32 fs_count, hs_count, ss_count;
	struct func_desc fs, hs;
	struct func_desc_ss ss;
} __attribute__((packed)) descriptors = {
	.head = {
		.magic = LE32(FUNCTIONFS_DESCRIPTORS_MAGIC_V2),
		.length = LE32(sizeof(descriptors)),
		.flags = LE32(FUNCTIONFS_HAS_FS_DESC |
				 FUNCTIONFS_HAS_HS_DESC |
				 FUNCTIONFS_HAS_SS_DESC),
	},
	.fs_count = LE32(2),
	.hs_count = LE32(2),
	.ss_count = LE32(3),
	/* the same 8 ms or so, expressed in the unit of each speed */
	.fs = { .intf = INTF_DESC, .ep = EP_DESC(8) },	/* 8 frames of 1 ms */
	.hs = { .intf = INTF_DESC, .ep = EP_DESC(7) },	/* 2^(7-1) * 125 us */
	.ss = {
		.intf = INTF_DESC,
		.ep = EP_DESC(7),
		.comp = {
			.bLength = USB_DT_SS_EP_COMP_SIZE,
			.bDescriptorType = USB_DT_SS_ENDPOINT_COMP,
			.wBytesPerInterval =
				LE16(sizeof(struct th1_report)),
		},
	},
};

#define STR_INTERFACE "TH-1 sensor"

static const struct {
	struct usb_functionfs_strings_head head;
	struct {
		__le16 code;
		char str1[sizeof(STR_INTERFACE)];
	} __attribute__((packed)) lang0;
} __attribute__((packed)) strings = {
	.head = {
		.magic = LE32(FUNCTIONFS_STRINGS_MAGIC),
		.length = LE32(sizeof(strings)),
		.str_count = LE32(1),
		.lang_count = LE32(1),
	},
	.lang0 = { LE16(0x0409), STR_INTERFACE },
};

/* ---------- device state --------------------------------------------- */

enum fault { FAULT_NONE, FAULT_CSUM, FAULT_SHORT, FAULT_STALL, FAULT_FLOOD };

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond;			/* CLOCK_MONOTONIC */
static int enabled;				/* protected by lock */
static unsigned int period_ms = TH1_PERIOD_DEFAULT;	/* protected by lock */
static atomic_int led;
static enum fault fault;
static unsigned int fault_n = 5;

static void set_enabled(int on)
{
	pthread_mutex_lock(&lock);
	enabled = on;
	pthread_cond_broadcast(&cond);
	pthread_mutex_unlock(&lock);
}

/* ---------- control requests ----------------------------------------- */

/*
 * On ep0, the direction of the system call selects the answer:
 *  - IN request:  write() sends the data stage; read() would stall;
 *  - OUT request: read() receives data and acknowledges; write() would stall.
 * A stall requested this way makes the call fail with EL2HLT, on purpose.
 */
static void stall(int ep0, const struct usb_ctrlrequest *c)
{
	ssize_t r;

	if (c->bRequestType & USB_DIR_IN)
		r = read(ep0, NULL, 0);
	else
		r = write(ep0, NULL, 0);
	if (r >= 0 || errno != EL2HLT)
		perror("stall");
}

static void handle_setup(int ep0, const struct usb_ctrlrequest *c)
{
	uint16_t val = le16toh(c->wValue), len = le16toh(c->wLength);

	switch (c->bRequestType << 8 | c->bRequest) {
	case (USB_DIR_IN | USB_TYPE_VENDOR | USB_RECIP_INTERFACE) << 8 |
	     TH1_REQ_GET_INFO: {
		struct th1_info info = {
			.proto = TH1_PROTO_VERSION,
			.fw_major = FW_MAJOR,
			.fw_minor = FW_MINOR,
			.led = atomic_load(&led),
		};

		pthread_mutex_lock(&lock);
		info.period_ms = htole16(period_ms);
		pthread_mutex_unlock(&lock);
		if (len > sizeof(info))
			len = sizeof(info);
		if (write(ep0, &info, len) < 0)
			perror("ep0 reply");
		return;
	}
	case (USB_DIR_OUT | USB_TYPE_VENDOR | USB_RECIP_INTERFACE) << 8 |
	     TH1_REQ_SET_PERIOD:
		if (len || val < TH1_PERIOD_MIN || val > TH1_PERIOD_MAX)
			break;
		pthread_mutex_lock(&lock);
		period_ms = val;
		pthread_cond_broadcast(&cond);
		pthread_mutex_unlock(&lock);
		if (read(ep0, NULL, 0) < 0)
			perror("ep0 reply");
		return;
	case (USB_DIR_OUT | USB_TYPE_VENDOR | USB_RECIP_INTERFACE) << 8 |
	     TH1_REQ_SET_LED:
		if (len || val > 1)
			break;
		atomic_store(&led, val);
		if (read(ep0, NULL, 0) < 0)
			perror("ep0 reply");
		return;
	}
	stall(ep0, c);
}

/* ---------- measurements --------------------------------------------- */

/* Halt an IN endpoint: a read() on it, i.e. the wrong direction, stalls it. */
static void halt_ep(int ep)
{
	char c;

	if (read(ep, &c, 1) < 0 && errno != EBADMSG)
		perror("halt");
}

static void *sensor(void *arg)
{
	int ep = *(int *)arg;
	int16_t temp = 2000;		/* 20.00 C, rising by 0.05 C */
	uint16_t hum = 4500;		/* 45.00 % */
	uint8_t seq = 0;
	unsigned int count = 0;
	int halted = 0;

	for (;;) {
		struct th1_report r = { .sync = TH1_SYNC };
		size_t len = sizeof(r);
		struct timespec ts;

		pthread_mutex_lock(&lock);
		while (!enabled)
			pthread_cond_wait(&cond, &lock);
		if (fault != FAULT_FLOOD) {
			clock_gettime(CLOCK_MONOTONIC, &ts);
			ts.tv_nsec += period_ms % 1000 * 1000000L;
			ts.tv_sec += period_ms / 1000 + ts.tv_nsec / 1000000000L;
			ts.tv_nsec %= 1000000000L;
			/* a new period or a disconnect restarts the wait */
			if (pthread_cond_timedwait(&cond, &lock, &ts) == 0) {
				pthread_mutex_unlock(&lock);
				continue;
			}
		}
		pthread_mutex_unlock(&lock);

		r.seq = seq++;
		r.temp = htole16(temp);
		r.hum = htole16(hum);
		r.flags = atomic_load(&led) ? TH1_FLAG_LED : 0;
		r.csum = th1_csum(&r);
		temp = temp >= 3000 ? 2000 : temp + 5;
		hum = hum >= 6000 ? 4500 : hum + (temp % 10 ? 2 : 3);

		if (++count % fault_n == 0) {
			if (fault == FAULT_CSUM)
				r.csum ^= 0xff;
			else if (fault == FAULT_SHORT)
				len = 5;
			else if (fault == FAULT_STALL && !halted++)
				halt_ep(ep);
		}
		/* blocks until the host has polled the endpoint */
		if (write(ep, &r, len) < 0 && errno != ESHUTDOWN &&
		    errno != EINTR && errno != EAGAIN)
			perror("report");
	}
	return NULL;
}

/* ---------- start-up -------------------------------------------------- */

/* Minimal sd_notify(3): tells systemd that the UDC can now be bound. */
static void notify_ready(void)
{
	const char *path = getenv("NOTIFY_SOCKET");
	struct sockaddr_un sa = { .sun_family = AF_UNIX };
	size_t n;
	int fd;

	if (!path || (path[0] != '/' && path[0] != '@'))
		return;
	n = strlen(path);
	if (n >= sizeof(sa.sun_path))
		return;
	memcpy(sa.sun_path, path, n);
	if (path[0] == '@')
		sa.sun_path[0] = 0;	/* abstract socket */
	fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return;
	if (sendto(fd, "READY=1", 7, 0, (struct sockaddr *)&sa,
		   offsetof(struct sockaddr_un, sun_path) + n) < 0)
		perror("sd_notify");
	close(fd);
}

static void usage(void)
{
#ifdef BLACKBOX		/* executable of lab 4: must not reveal the protocol */
	fprintf(stderr, "usage: device MOUNTPOINT\n");
#else
	fprintf(stderr, "usage: th1_ffs [-f csum|short|stall|flood] [-n N] MOUNTPOINT\n");
#endif
	exit(2);
}

int main(int argc, char **argv)
{
#ifndef BLACKBOX
	static const char * const names[] = { "none", "csum", "short", "stall", "flood" };
	int opt;
#endif
	struct usb_functionfs_event ev[4];
	pthread_condattr_t attr;
	pthread_t thread;
	int ep0, ep1, i;
	ssize_t n;

#ifndef BLACKBOX
	while ((opt = getopt(argc, argv, "f:n:")) != -1) {
		switch (opt) {
		case 'f':
			for (i = 0; i < 5 && strcmp(optarg, names[i]); i++)
				;
			if (i == 5)
				usage();
			fault = i;
			break;
		case 'n':
			fault_n = strtoul(optarg, NULL, 0);
			if (!fault_n)
				usage();
			break;
		default:
			usage();
		}
	}
#endif
	if (optind != argc - 1)
		usage();
	if (chdir(argv[optind])) {
		perror(argv[optind]);
		return 1;
	}

	ep0 = open("ep0", O_RDWR | O_CLOEXEC);
	if (ep0 < 0) {
		perror("ep0");
		return 1;
	}
	if (write(ep0, &descriptors, sizeof(descriptors)) != sizeof(descriptors)) {
		perror("descriptors");
		return 1;
	}
	if (write(ep0, &strings, sizeof(strings)) != sizeof(strings)) {
		perror("strings");
		return 1;
	}
	/* the endpoint files exist from this point on */
	ep1 = open("ep1", O_RDWR | O_CLOEXEC);
	if (ep1 < 0) {
		perror("ep1");
		return 1;
	}

	pthread_condattr_init(&attr);
	pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
	pthread_cond_init(&cond, &attr);
	errno = pthread_create(&thread, NULL, sensor, &ep1);
	if (errno) {
		perror("pthread_create");
		return 1;
	}
	notify_ready();

	for (;;) {
		struct pollfd pfd = { .fd = ep0, .events = POLLIN };

		/*
		 * Never sleep in read(): it holds the mutex that the unbind needs, and
		 * writing an empty line to UDC could then block for ever (seen on 6.8).
		 */
		if (poll(&pfd, 1, -1) < 0 || !(pfd.revents & POLLIN))
			continue;
		n = read(ep0, ev, sizeof(ev));
		if (n < 0) {
			/* EIDRM: a new request cancelled the one being served */
			if (errno == EINTR || errno == EIDRM)
				continue;
			perror("ep0 event");
			return 1;
		}
		for (i = 0; i < n / (ssize_t)sizeof(ev[0]); i++) {
			switch (ev[i].type) {
			case FUNCTIONFS_ENABLE:
				set_enabled(1);
				break;
			case FUNCTIONFS_DISABLE:
			case FUNCTIONFS_UNBIND:
				set_enabled(0);
				break;
			case FUNCTIONFS_SETUP:
				handle_setup(ep0, &ev[i].u.setup);
				break;
			default:	/* BIND, SUSPEND, RESUME */
				break;
			}
		}
	}
}
