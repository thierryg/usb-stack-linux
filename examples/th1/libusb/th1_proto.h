/* SPDX-License-Identifier: GPL-2.0-only OR MIT */
/*
 * TH-1 USB thermo-hygrometer: wire protocol.
 *
 * This header is shared by the emulated device (FunctionFS daemon and kernel
 * gadget function), the libusb driver and the kernel host driver, so that one
 * definition serves every side of the cable.  All fields are little-endian.
 */
#ifndef TH1_PROTO_H
#define TH1_PROTO_H

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <linux/types.h>	/* __u8, __le16: exported to user space too */
#endif

#define TH1_VID			0x1209	/* pid.codes: 1209:0001 is a test ID */
#define TH1_PID			0x0001

/* Vendor requests, recipient: interface */
#define TH1_REQ_GET_INFO	0x01	/* IN,  8 bytes: struct th1_info */
#define TH1_REQ_SET_PERIOD	0x02	/* OUT, wValue = period in ms, no data */
#define TH1_REQ_SET_LED		0x03	/* OUT, wValue = 0 or 1, no data */

#define TH1_PERIOD_MIN		50
#define TH1_PERIOD_MAX		10000
#define TH1_PERIOD_DEFAULT	500

#define TH1_SYNC		0xa5
#define TH1_FLAG_LED		0x01
#define TH1_PROTO_VERSION	1

struct th1_info {
	__u8	proto;		/* TH1_PROTO_VERSION */
	__u8	fw_major;
	__u8	fw_minor;
	__u8	led;
	__le16	period_ms;
	__le16	reserved;
} __attribute__((packed));

/* Interrupt IN report, one per period */
struct th1_report {
	__u8	sync;		/* TH1_SYNC */
	__u8	seq;		/* +1 per report, wraps */
	__le16	temp;		/* signed, 0.01 degree Celsius */
	__le16	hum;		/* unsigned, 0.01 % relative humidity */
	__u8	flags;		/* TH1_FLAG_* */
	__u8	csum;		/* XOR of bytes 0 to 6 */
} __attribute__((packed));

static inline __u8 th1_csum(const struct th1_report *r)
{
	const __u8 *p = (const __u8 *)r;
	__u8 x = 0;
	unsigned int i;

	for (i = 0; i < sizeof(*r) - 1; i++)
		x ^= p[i];
	return x;
}

#endif /* TH1_PROTO_H */
