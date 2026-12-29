// SPDX-License-Identifier: MIT
/*
 * 03-bulk - bulk IN throughput of the SourceSink gadget function.
 *
 * Usage: 03-bulk [-d SECONDS] [-s BLOCK] [-q TRANSFERS]
 *
 *   -q 0   synchronous API, one libusb_bulk_transfer() at a time
 *   -q N   asynchronous API, N transfers in flight
 */
#include <libusb.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define VID 0x1209
#define PID 0x0002		/* test ID given to SourceSink by scripts/gadget.sh */
#define MAX_XFER 256

struct state {
	unsigned long long bytes;
	int inflight, stop, error;
};

static double now(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void LIBUSB_CALL done(struct libusb_transfer *t)
{
	struct state *s = t->user_data;

	if (t->status == LIBUSB_TRANSFER_COMPLETED) {
		s->bytes += t->actual_length;
		if (!s->stop) {
			int r = libusb_submit_transfer(t);

			if (r == 0)
				return;		/* still in flight */
			s->error = 1;
			s->stop = 1;
		}
	} else if (t->status != LIBUSB_TRANSFER_CANCELLED) {
		s->error = 1;
		s->stop = 1;
	}
	s->inflight--;
}

static int find_bulk_in(libusb_device_handle *h)
{
	struct libusb_config_descriptor *cfg;
	const struct libusb_interface_descriptor *d;
	int i, ep = 0;

	if (libusb_get_active_config_descriptor(libusb_get_device(h), &cfg))
		return 0;
	d = &cfg->interface[0].altsetting[0];
	for (i = 0; i < d->bNumEndpoints; i++)
		if ((d->endpoint[i].bmAttributes & 3) == LIBUSB_ENDPOINT_TRANSFER_TYPE_BULK &&
		    (d->endpoint[i].bEndpointAddress & LIBUSB_ENDPOINT_IN))
			ep = d->endpoint[i].bEndpointAddress;
	libusb_free_config_descriptor(cfg);
	return ep;
}

static int run_sync(libusb_device_handle *h, int ep, unsigned char *buf, int size,
		    double end, struct state *s)
{
	while (now() < end) {
		int got = 0;
		int r = libusb_bulk_transfer(h, ep, buf, size, &got, 1000);

		s->bytes += got;	/* valid even after a timeout */
		if (r)
			return r;
	}
	return 0;
}

static int run_async(libusb_context *ctx, libusb_device_handle *h, int ep,
		     unsigned char *buf, int size, int depth, double end,
		     struct state *s)
{
	struct libusb_transfer *x[MAX_XFER] = { 0 };
	int i, r = 0, cancelled = 0;

	for (i = 0; i < depth; i++) {
		x[i] = libusb_alloc_transfer(0);
		if (!x[i]) {
			r = LIBUSB_ERROR_NO_MEM;
			break;
		}
		libusb_fill_bulk_transfer(x[i], h, ep, buf + (size_t)i * size, size,
					  done, s, 0);
		r = libusb_submit_transfer(x[i]);
		if (r)
			break;
		s->inflight++;
	}
	if (r)
		s->stop = 1;
	/* nothing is freed before the last callback has run */
	while (s->inflight) {
		struct timeval tv = { .tv_usec = 100000 };

		if (now() >= end)
			s->stop = 1;
		if (s->stop && !cancelled) {
			for (i = 0; i < depth; i++)
				if (x[i])
					libusb_cancel_transfer(x[i]);
			cancelled = 1;
		}
		libusb_handle_events_timeout_completed(ctx, &tv, NULL);
	}
	for (i = 0; i < depth; i++)
		libusb_free_transfer(x[i]);
	return r ? r : s->error ? LIBUSB_ERROR_IO : 0;
}

int main(int argc, char **argv)
{
	int opt, size = 16384, depth = 0, ep, r;
	double secs = 3, t0;
	struct state s = { 0 };
	libusb_context *ctx;
	libusb_device_handle *h;
	unsigned char *buf;

	while ((opt = getopt(argc, argv, "d:s:q:")) != -1) {
		switch (opt) {
		case 'd': secs = atof(optarg); break;
		case 's': size = atoi(optarg); break;
		case 'q': depth = atoi(optarg); break;
		default: return 2;
		}
	}
	if (size <= 0 || depth < 0 || depth > MAX_XFER || secs <= 0) {
		fprintf(stderr, "invalid argument\n");
		return 2;
	}
	r = libusb_init_context(&ctx, NULL, 0);
	if (r) {
		fprintf(stderr, "init: %s\n", libusb_error_name(r));
		return 1;
	}
	/* shortcut acceptable in a test program only: first match, no reason on failure */
	h = libusb_open_device_with_vid_pid(ctx, VID, PID);
	if (!h) {
		fprintf(stderr, "SourceSink gadget not found or not accessible\n");
		libusb_exit(ctx);
		return 1;
	}
	buf = malloc((size_t)size * (depth ? depth : 1));
	libusb_set_auto_detach_kernel_driver(h, 1);
	r = libusb_claim_interface(h, 0);
	ep = find_bulk_in(h);
	if (!buf || r || !ep) {
		fprintf(stderr, "setup failed: %s\n", libusb_error_name(r));
		r = r ? r : LIBUSB_ERROR_OTHER;
		goto out;
	}
	t0 = now();
	r = depth ? run_async(ctx, h, ep, buf, size, depth, t0 + secs, &s)
		  : run_sync(h, ep, buf, size, t0 + secs, &s);
	secs = now() - t0;
	if (r)
		fprintf(stderr, "transfer: %s\n", libusb_error_name(r));
	printf("%s depth %3d  block %6d  %7.1f MB/s\n", depth ? "async" : "sync ",
	       depth, size, s.bytes / secs / 1e6);
	libusb_release_interface(h, 0);
out:
	free(buf);
	libusb_close(h);
	libusb_exit(ctx);
	return r != 0;
}
