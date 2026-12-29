/* SPDX-License-Identifier: MIT */
/* TH-1 protocol: complete this header from your own protocol sheet (lab 4). */
#ifndef TH1_PROTO_H
#define TH1_PROTO_H

#include <linux/types.h>

#define TH1_VID			0x1209
#define TH1_PID			0x0001

#define TH1_REQ_GET_INFO	0x00	/* TODO */
#define TH1_REQ_SET_PERIOD	0x00	/* TODO */
#define TH1_REQ_SET_LED		0x00	/* TODO */

#define TH1_SYNC		0x00	/* TODO */
#define TH1_FLAG_LED		0x00	/* TODO */
#define TH1_PROTO_VERSION	1

struct th1_info {
	__u8	raw[8];			/* TODO: name the fields */
} __attribute__((packed));

struct th1_report {
	__u8	raw[8];			/* TODO: name the fields */
} __attribute__((packed));

static inline __u8 th1_csum(const struct th1_report *r)
{
	(void)r;
	return 0;			/* TODO */
}

#endif /* TH1_PROTO_H */
