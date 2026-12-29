// SPDX-License-Identifier: MIT
/*
 * Stand-in for the vendor's closed-source tool, used in lab 4.  Trainees only
 * receive the stripped executable: read this file after the lab.
 */
#include <libusb.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
	static const struct { const char *name; unsigned char req; unsigned short val; } act[] = {
		{ "light-on", 3, 1 }, { "light-off", 3, 0 },
		{ "fast", 2, 100 }, { "normal", 2, 500 }, { "turbo", 2, 20 },
	};
	libusb_device_handle *h;
	unsigned char b[8];
	int r = -1, n;
	size_t i;

	if (argc != 2 || libusb_init_context(NULL, NULL, 0))
		goto usage;
	h = libusb_open_device_with_vid_pid(NULL, 0x1209, 1);
	if (!h) {
		puts("no device");
		return 1;
	}
	libusb_set_auto_detach_kernel_driver(h, 1);
	libusb_claim_interface(h, 0);
	if (!strcmp(argv[1], "show")) {
		r = libusb_control_transfer(h, 0xc1, 1, 0, 0, b, 8, 1000);
		if (r == 8)
			r = libusb_interrupt_transfer(h, 0x81, b, 8, &n, 11000);
		if (!r)
			printf("%.1f C  %.0f %%\n", (short)(b[2] | b[3] << 8) / 100.0,
			       (b[4] | b[5] << 8) / 100.0);
	} else {
		for (i = 0; i < sizeof(act) / sizeof(act[0]); i++)
			if (!strcmp(argv[1], act[i].name))
				r = libusb_control_transfer(h, 0x41, act[i].req, act[i].val,
							    0, NULL, 0, 1000);
	}
	libusb_release_interface(h, 0);
	libusb_close(h);
	libusb_exit(NULL);
	puts(r < 0 ? "error" : "ok");
	return r < 0;
usage:
	puts("usage: th1-panel show | light-on | light-off | normal | fast | turbo");
	return 2;
}
