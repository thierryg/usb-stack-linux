// SPDX-License-Identifier: MIT
/* Unit tests of th1_decode() on recorded reports: no device needed. */
#include <math.h>
#include <stdio.h>

#include "th1.h"

static const struct {
	const char *name;
	unsigned char b[8];
	int len, ret;
	double temp, hum;
	int led;
} cases[] = {
	{ "nominal",     { 0xa5, 0x00, 0xd5, 0x07, 0x96, 0x11, 0x00, 0xf0 }, 8, 0, 20.05, 45.02, 0 },
	{ "led on",      { 0xa5, 0x02, 0xdf, 0x07, 0x9b, 0x11, 0x01, 0xf4 }, 8, 0, 20.15, 45.07, 1 },
	{ "negative",    { 0xa5, 0x00, 0x2e, 0xfb, 0x94, 0x11, 0x00, 0xf5 }, 8, 0, -12.34, 45.00, 0 },
	{ "bad csum",    { 0xa5, 0x00, 0xd5, 0x07, 0x96, 0x11, 0x00, 0xf1 }, 8, LIBUSB_ERROR_IO, 0, 0, 0 },
	{ "bad sync",    { 0xa4, 0x00, 0xd5, 0x07, 0x96, 0x11, 0x00, 0xf1 }, 8, LIBUSB_ERROR_IO, 0, 0, 0 },
	{ "short",       { 0xa5, 0x00, 0xd5, 0x07, 0x96 }, 5, LIBUSB_ERROR_IO, 0, 0, 0 },
	{ "empty",       { 0 }, 0, LIBUSB_ERROR_IO, 0, 0, 0 },
};

int main(void)
{
	int failed = 0;

	for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
		struct th1_sample s = { 0 };
		int r = th1_decode(cases[i].b, cases[i].len, &s);
		int ok = r == cases[i].ret &&
			 (r || (fabs(s.temp_c - cases[i].temp) < 1e-6 &&
				fabs(s.hum_pct - cases[i].hum) < 1e-6 &&
				s.led == cases[i].led));

		printf("%-9s %s\n", cases[i].name, ok ? "ok" : "FAILED");
		failed += !ok;
	}
	return failed != 0;
}
