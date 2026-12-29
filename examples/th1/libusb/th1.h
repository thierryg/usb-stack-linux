/* SPDX-License-Identifier: MIT */
/*
 * libth1 - user-space driver for the TH-1 thermo-hygrometer.
 *
 * Functions return 0 or a negative LIBUSB_ERROR_* code.  A handle must be used
 * by one thread at a time.
 */
#ifndef TH1_H
#define TH1_H

#include <libusb.h>
#include <stddef.h>

struct th1;

struct th1_status {
	unsigned int fw_major, fw_minor, period_ms;
	int led;
};

struct th1_sample {
	unsigned int seq;
	double temp_c, hum_pct;
	int led;
};

typedef void (*th1_cb)(const struct th1_sample *s, void *user);

/* serial == NULL opens the first TH-1 found */
int  th1_open(libusb_context *ctx, const char *serial, struct th1 **out);
void th1_close(struct th1 *t);
int  th1_get_status(struct th1 *t, struct th1_status *st);
/* LIBUSB_ERROR_PIPE: the device refused the value */
int  th1_set_period(struct th1 *t, unsigned int ms);
int  th1_set_led(struct th1 *t, int on);
/* LIBUSB_ERROR_IO: malformed report; LIBUSB_ERROR_TIMEOUT: none received */
int  th1_read(struct th1 *t, struct th1_sample *s, unsigned int timeout_ms);
/* Runs until *stop is set (0) or the device fails (error). */
int  th1_stream(struct th1 *t, th1_cb cb, void *user, volatile int *stop);
/* Malformed reports dropped by th1_stream() since th1_open() */
unsigned long th1_bad_reports(const struct th1 *t);

/* Exposed for the unit tests on recorded reports */
int  th1_decode(const unsigned char *b, int len, struct th1_sample *s);

#endif /* TH1_H */
