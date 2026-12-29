// SPDX-License-Identifier: MIT
/*
 * 01-enum - list every USB device with its interfaces, endpoints and driver
 * ownership.  Everything printed comes from cached descriptors, except the
 * strings, which need the device to be opened and a control transfer.
 */
#include <libusb.h>
#include <stdio.h>

static const char *speed_name(int s)
{
	switch (s) {
	case LIBUSB_SPEED_LOW:		return "1.5M";
	case LIBUSB_SPEED_FULL:		return "12M";
	case LIBUSB_SPEED_HIGH:		return "480M";
	case LIBUSB_SPEED_SUPER:	return "5G";
	case LIBUSB_SPEED_SUPER_PLUS:	return "10G";
	default:			return "?";
	}
}

/* Polling period in microseconds of an interrupt endpoint. */
static unsigned int interval_us(int speed, unsigned int b)
{
	if (speed == LIBUSB_SPEED_LOW || speed == LIBUSB_SPEED_FULL)
		return b * 1000;
	return b >= 1 && b <= 16 ? 125u << (b - 1) : 0;
}

static void print_port_path(libusb_device *dev)
{
	uint8_t p[7];
	int i, n = libusb_get_port_numbers(dev, p, sizeof(p));

	printf("%u", libusb_get_bus_number(dev));
	for (i = 0; i < n; i++)
		printf("%c%u", i ? '.' : '-', p[i]);
}

static void print_config(libusb_device *dev, libusb_device_handle *h, int speed)
{
	static const char * const type[] = { "control", "isoc", "bulk", "interrupt" };
	struct libusb_config_descriptor *cfg;
	int i, a, e;

	if (libusb_get_active_config_descriptor(dev, &cfg))
		return;			/* unconfigured device */
	for (i = 0; i < cfg->bNumInterfaces; i++) {
		for (a = 0; a < cfg->interface[i].num_altsetting; a++) {
			const struct libusb_interface_descriptor *d =
				&cfg->interface[i].altsetting[a];

			printf("    if %u alt %u class %02x/%02x/%02x%s\n",
			       d->bInterfaceNumber, d->bAlternateSetting,
			       d->bInterfaceClass, d->bInterfaceSubClass,
			       d->bInterfaceProtocol,
			       h && libusb_kernel_driver_active(h, d->bInterfaceNumber) == 1 ?
			       "  [kernel driver bound]" : "");
			for (e = 0; e < d->bNumEndpoints; e++) {
				const struct libusb_endpoint_descriptor *ep = &d->endpoint[e];
				int t = ep->bmAttributes & 3;

				printf("      ep %02x %-9s max %4u", ep->bEndpointAddress,
				       type[t], ep->wMaxPacketSize & 0x7ff);
				if (t == LIBUSB_ENDPOINT_TRANSFER_TYPE_INTERRUPT)
					printf("  every %u us", interval_us(speed, ep->bInterval));
				putchar('\n');
			}
		}
	}
	libusb_free_config_descriptor(cfg);
}

int main(void)
{
	libusb_context *ctx;
	libusb_device **list;
	ssize_t i, n;
	int r = libusb_init_context(&ctx, NULL, 0);

	if (r) {
		fprintf(stderr, "init: %s\n", libusb_error_name(r));
		return 1;
	}
	n = libusb_get_device_list(ctx, &list);
	for (i = 0; i < n; i++) {
		struct libusb_device_descriptor d;
		libusb_device_handle *h = NULL;
		unsigned char s[128];
		int speed = libusb_get_device_speed(list[i]);

		libusb_get_device_descriptor(list[i], &d);
		print_port_path(list[i]);
		printf("  %04x:%04x  %s", d.idVendor, d.idProduct, speed_name(speed));
		r = libusb_open(list[i], &h);
		if (r)
			printf("  (%s)", libusb_error_name(r));	/* usually ACCESS */
		else if (d.iProduct &&
			 libusb_get_string_descriptor_ascii(h, d.iProduct, s, sizeof(s)) > 0)
			printf("  \"%s\"", s);
		putchar('\n');
		print_config(list[i], h, speed);
		if (h)
			libusb_close(h);
	}
	if (n >= 0)
		libusb_free_device_list(list, 1);
	libusb_exit(ctx);
	return n < 0;
}
