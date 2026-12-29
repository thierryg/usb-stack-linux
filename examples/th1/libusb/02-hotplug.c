// SPDX-License-Identifier: MIT
/*
 * 02-hotplug - report arrivals and departures of the TH-1.
 *
 * No I/O takes place in the callback: it runs inside the event loop, where a
 * synchronous transfer would re-enter event handling.  It only takes a
 * reference; the main loop opens the device.
 *
 * Usage: 02-hotplug [EVENTS]     exits after EVENTS events (default: never)
 */
#include <libusb.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

#include "th1_proto.h"

static volatile sig_atomic_t stop;
static libusb_device *arrived;
static int events;

static void on_signal(int sig)
{
	(void)sig;
	stop = 1;
}

static int LIBUSB_CALL on_hotplug(libusb_context *ctx, libusb_device *dev,
				  libusb_hotplug_event ev, void *user)
{
	(void)ctx; (void)user;
	if (ev == LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED && !arrived) {
		arrived = libusb_ref_device(dev);	/* opened later, by the loop */
	} else if (ev == LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT) {
		printf("left     address %u\n", libusb_get_device_address(dev));
		events++;
	}
	return 0;		/* 1 would deregister the callback */
}

static void greet(libusb_device *dev)
{
	struct libusb_device_descriptor d;
	libusb_device_handle *h;
	unsigned char serial[64] = "?";
	int r = libusb_open(dev, &h);

	if (r) {
		printf("arrived  address %u, open: %s\n",
		       libusb_get_device_address(dev), libusb_error_name(r));
		return;
	}
	libusb_get_device_descriptor(dev, &d);
	if (d.iSerialNumber)
		libusb_get_string_descriptor_ascii(h, d.iSerialNumber, serial, sizeof(serial));
	printf("arrived  address %u, serial %s\n", libusb_get_device_address(dev), serial);
	libusb_close(h);
}

int main(int argc, char **argv)
{
	int max = argc > 1 ? atoi(argv[1]) : 0;
	libusb_context *ctx;
	int r = libusb_init_context(&ctx, NULL, 0);

	if (r) {
		fprintf(stderr, "init: %s\n", libusb_error_name(r));
		return 1;
	}
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (!libusb_has_capability(LIBUSB_CAP_HAS_HOTPLUG)) {
		fprintf(stderr, "no hotplug support on this platform\n");
		libusb_exit(ctx);
		return 1;
	}
	r = libusb_hotplug_register_callback(ctx,
			LIBUSB_HOTPLUG_EVENT_DEVICE_ARRIVED |
			LIBUSB_HOTPLUG_EVENT_DEVICE_LEFT,
			LIBUSB_HOTPLUG_ENUMERATE,	/* also report devices already there */
			TH1_VID, TH1_PID, LIBUSB_HOTPLUG_MATCH_ANY,
			on_hotplug, NULL, NULL);
	if (r) {
		fprintf(stderr, "hotplug: %s\n", libusb_error_name(r));
		libusb_exit(ctx);
		return 1;
	}
	signal(SIGINT, on_signal);
	signal(SIGTERM, on_signal);

	while (!stop && (!max || events < max)) {
		struct timeval tv = { .tv_usec = 200000 };

		libusb_handle_events_timeout_completed(ctx, &tv, NULL);
		if (arrived) {
			greet(arrived);
			libusb_unref_device(arrived);
			arrived = NULL;
			events++;
		}
	}
	if (arrived)
		libusb_unref_device(arrived);
	libusb_exit(ctx);	/* also deregisters the callback */
	return 0;
}
