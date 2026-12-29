// SPDX-License-Identifier: MIT
/* libth1 - user-space driver for the TH-1 thermo-hygrometer (libusb). */
#include "th1.h"

#include <endian.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "th1_proto.h"

#define CTRL_TIMEOUT	1000
#define NXFER		4	/* transfers in flight while streaming */
#define REQ_OUT (LIBUSB_ENDPOINT_OUT | LIBUSB_REQUEST_TYPE_VENDOR | LIBUSB_RECIPIENT_INTERFACE)
#define REQ_IN  (LIBUSB_ENDPOINT_IN  | LIBUSB_REQUEST_TYPE_VENDOR | LIBUSB_RECIPIENT_INTERFACE)

struct th1 {
	libusb_context *ctx;
	libusb_device_handle *h;
	uint8_t itf, ep;

	/* streaming state */
	th1_cb cb;
	void *user;
	volatile int *stop;
	int inflight, error;
	unsigned long bad;
};

/* ---------- opening --------------------------------------------------- */

/* The endpoint address depends on the device controller: look it up. */
static int find_endpoint(libusb_device *dev, uint8_t *itf, uint8_t *ep)
{
	struct libusb_config_descriptor *cfg;
	int i, e, r = libusb_get_active_config_descriptor(dev, &cfg);

	if (r)
		return r;
	r = LIBUSB_ERROR_NOT_FOUND;
	for (i = 0; r && i < cfg->bNumInterfaces; i++) {
		const struct libusb_interface_descriptor *d;

		if (!cfg->interface[i].num_altsetting)
			continue;
		d = &cfg->interface[i].altsetting[0];
		if (d->bInterfaceClass != LIBUSB_CLASS_VENDOR_SPEC)
			continue;
		for (e = 0; e < d->bNumEndpoints; e++) {
			const struct libusb_endpoint_descriptor *ed = &d->endpoint[e];

			if ((ed->bmAttributes & 3) == LIBUSB_ENDPOINT_TRANSFER_TYPE_INTERRUPT &&
			    (ed->bEndpointAddress & LIBUSB_ENDPOINT_IN) &&
			    (ed->wMaxPacketSize & 0x7ff) >= sizeof(struct th1_report)) {
				*itf = d->bInterfaceNumber;
				*ep = ed->bEndpointAddress;
				r = 0;
				break;
			}
		}
	}
	libusb_free_config_descriptor(cfg);
	return r;
}

/* Returns 1 on a match, 0 on another device, or a libusb error. */
static int try_open(libusb_device *dev, const char *serial, libusb_device_handle **h)
{
	struct libusb_device_descriptor d;
	unsigned char s[128];
	int r = libusb_get_device_descriptor(dev, &d);

	if (r)
		return r;
	if (d.idVendor != TH1_VID || d.idProduct != TH1_PID)
		return 0;
	r = libusb_open(dev, h);
	if (r)
		return r;
	if (!serial)
		return 1;
	r = d.iSerialNumber ? libusb_get_string_descriptor_ascii(*h, d.iSerialNumber,
								 s, sizeof(s)) : 0;
	if (r > 0 && !strcmp((char *)s, serial))
		return 1;
	libusb_close(*h);
	return r < 0 ? r : 0;
}

int th1_open(libusb_context *ctx, const char *serial, struct th1 **out)
{
	struct th1 *t = calloc(1, sizeof(*t));
	libusb_device **list;
	ssize_t i, n;
	int r = 0, err = LIBUSB_ERROR_NO_DEVICE;

	if (!t)
		return LIBUSB_ERROR_NO_MEM;
	n = libusb_get_device_list(ctx, &list);
	if (n < 0) {
		free(t);
		return n;
	}
	for (i = 0; i < n; i++) {
		r = try_open(list[i], serial, &t->h);
		if (r > 0)
			break;
		if (r < 0)
			err = r;	/* e.g. ACCESS: more useful than NO_DEVICE */
	}
	r = r > 0 ? 0 : err;
	if (!r) {
		t->ctx = ctx;
		r = find_endpoint(list[i], &t->itf, &t->ep);
		if (!r) {
			/* gives the interface back to th1.ko on release */
			libusb_set_auto_detach_kernel_driver(t->h, 1);
			r = libusb_claim_interface(t->h, t->itf);
		}
		if (r)
			libusb_close(t->h);
	}
	libusb_free_device_list(list, 1);
	if (r) {
		free(t);
		return r;
	}
	*out = t;
	return 0;
}

void th1_close(struct th1 *t)
{
	if (!t)
		return;
	libusb_release_interface(t->h, t->itf);
	libusb_close(t->h);
	free(t);
}

/* ---------- commands --------------------------------------------------- */

static int ctrl_out(struct th1 *t, uint8_t req, uint16_t val)
{
	int r = libusb_control_transfer(t->h, REQ_OUT, req, val, t->itf,
					NULL, 0, CTRL_TIMEOUT);

	return r < 0 ? r : 0;
}

int th1_get_status(struct th1 *t, struct th1_status *st)
{
	struct th1_info info;
	int r = libusb_control_transfer(t->h, REQ_IN, TH1_REQ_GET_INFO, 0, t->itf,
					(unsigned char *)&info, sizeof(info),
					CTRL_TIMEOUT);

	if (r < 0)
		return r;
	if (r != sizeof(info) || info.proto != TH1_PROTO_VERSION)
		return LIBUSB_ERROR_IO;
	st->fw_major = info.fw_major;
	st->fw_minor = info.fw_minor;
	st->led = info.led;
	st->period_ms = le16toh(info.period_ms);
	return 0;
}

int th1_set_period(struct th1 *t, unsigned int ms)
{
	if (ms > UINT16_MAX)		/* would be truncated in wValue */
		return LIBUSB_ERROR_INVALID_PARAM;
	return ctrl_out(t, TH1_REQ_SET_PERIOD, ms);
}

int th1_set_led(struct th1 *t, int on)
{
	return ctrl_out(t, TH1_REQ_SET_LED, !!on);
}

/* ---------- measurements ----------------------------------------------- */

int th1_decode(const unsigned char *b, int len, struct th1_sample *s)
{
	struct th1_report r;

	if (len != sizeof(r))
		return LIBUSB_ERROR_IO;
	memcpy(&r, b, sizeof(r));
	if (r.sync != TH1_SYNC || r.csum != th1_csum(&r))
		return LIBUSB_ERROR_IO;
	s->seq = r.seq;
	s->temp_c = (int16_t)le16toh(r.temp) / 100.0;
	s->hum_pct = le16toh(r.hum) / 100.0;
	s->led = !!(r.flags & TH1_FLAG_LED);
	return 0;
}

int th1_read(struct th1 *t, struct th1_sample *s, unsigned int timeout_ms)
{
	unsigned char b[sizeof(struct th1_report)];
	int n = 0;
	int r = libusb_interrupt_transfer(t->h, t->ep, b, sizeof(b), &n, timeout_ms);

	if (r == LIBUSB_ERROR_PIPE)
		libusb_clear_halt(t->h, t->ep);	/* the next call can work */
	return r ? r : th1_decode(b, n, s);
}

static void LIBUSB_CALL report_done(struct libusb_transfer *x)
{
	struct th1 *t = x->user_data;
	struct th1_sample s;
	int r;

	switch (x->status) {
	case LIBUSB_TRANSFER_COMPLETED:
		if (*t->stop || t->error)
			break;
		if (th1_decode(x->buffer, x->actual_length, &s))
			t->bad++;
		else
			t->cb(&s, t->user);
		r = libusb_submit_transfer(x);
		if (!r)
			return;			/* still in flight */
		t->error = r;
		break;
	case LIBUSB_TRANSFER_CANCELLED:
		break;
	case LIBUSB_TRANSFER_STALL:
		t->error = LIBUSB_ERROR_PIPE;
		break;
	case LIBUSB_TRANSFER_NO_DEVICE:
		t->error = LIBUSB_ERROR_NO_DEVICE;
		break;
	default:
		t->error = LIBUSB_ERROR_IO;
		break;
	}
	t->inflight--;
}

int th1_stream(struct th1 *t, th1_cb cb, void *user, volatile int *stop)
{
	struct libusb_transfer *x[NXFER] = { 0 };
	unsigned char buf[NXFER][sizeof(struct th1_report)];
	int cancelled, recovered = 0;

	t->cb = cb;
	t->user = user;
	t->stop = stop;
restart:
	t->error = 0;
	cancelled = 0;
	for (int i = 0; i < NXFER && !t->error; i++) {
		if (!x[i])
			x[i] = libusb_alloc_transfer(0);
		if (!x[i]) {
			t->error = LIBUSB_ERROR_NO_MEM;
			break;
		}
		libusb_fill_interrupt_transfer(x[i], t->h, t->ep, buf[i],
					       sizeof(buf[i]), report_done, t, 0);
		t->error = libusb_submit_transfer(x[i]);
		if (!t->error)
			t->inflight++;
	}
	while (t->inflight) {
		struct timeval tv = { .tv_usec = 100000 };

		if ((*stop || t->error) && !cancelled) {
			for (int i = 0; i < NXFER; i++)
				if (x[i])
					libusb_cancel_transfer(x[i]);
			cancelled = 1;	/* freed only after the callbacks */
		}
		libusb_handle_events_timeout_completed(t->ctx, &tv, NULL);
	}
	/* a halted endpoint is recoverable: clear it, but do not loop for ever */
	if (t->error == LIBUSB_ERROR_PIPE && !*stop && recovered++ < 3 &&
	    !libusb_clear_halt(t->h, t->ep))
		goto restart;
	for (int i = 0; i < NXFER; i++)
		libusb_free_transfer(x[i]);
	return t->error;
}

unsigned long th1_bad_reports(const struct th1 *t)
{
	return t->bad;
}
