// SPDX-License-Identifier: MIT
/*
 * th1ctl - command-line tool for the TH-1, built on libth1.
 *
 *   th1ctl [-s SERIAL] info | read | led on|off | period MS | stream [COUNT]
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "th1.h"

static volatile int stop;

struct counter {
	unsigned long seen, max;
};

static void on_signal(int sig)
{
	(void)sig;
	stop = 1;
}

static void print_sample(const struct th1_sample *s)
{
	printf("seq %3u  %6.2f C  %5.2f %%RH  led %d\n",
	       s->seq, s->temp_c, s->hum_pct, s->led);
}

static void on_sample(const struct th1_sample *s, void *user)
{
	struct counter *c = user;

	if (stop)
		return;
	print_sample(s);
	if (c->max && ++c->seen >= c->max)
		stop = 1;
}

static int usage(void)
{
	fprintf(stderr, "usage: th1ctl [-s SERIAL] info | read | led on|off | "
			"period MS | stream [COUNT]\n");
	return 2;
}

static int run(struct th1 *t, int argc, char **argv)
{
	const char *cmd = argv[0], *arg = argc > 1 ? argv[1] : NULL;

	if (!strcmp(cmd, "info")) {
		struct th1_status st;
		int r = th1_get_status(t, &st);

		if (!r)
			printf("firmware %u.%u  period %u ms  led %d\n",
			       st.fw_major, st.fw_minor, st.period_ms, st.led);
		return r;
	}
	if (!strcmp(cmd, "read")) {
		struct th1_sample s;
		int r = th1_read(t, &s, 11000);

		if (!r)
			print_sample(&s);
		return r;
	}
	if (!strcmp(cmd, "led"))
		return th1_set_led(t, !strcmp(arg, "on"));
	if (!strcmp(cmd, "period"))
		return th1_set_period(t, strtoul(arg, NULL, 0));
	/* stream */
	{
		struct counter c = { .max = arg ? strtoul(arg, NULL, 0) : 0 };
		int r = th1_stream(t, on_sample, &c, &stop);

		if (th1_bad_reports(t))
			fprintf(stderr, "%lu malformed report(s) dropped\n",
				th1_bad_reports(t));
		return r;
	}
}

static int valid(int argc, char **argv)
{
	if (argc < 1)
		return 0;
	if (!strcmp(argv[0], "info") || !strcmp(argv[0], "read"))
		return argc == 1;
	if (!strcmp(argv[0], "led"))
		return argc == 2 && (!strcmp(argv[1], "on") || !strcmp(argv[1], "off"));
	if (!strcmp(argv[0], "period"))
		return argc == 2;
	return !strcmp(argv[0], "stream") && argc <= 2;
}

int main(int argc, char **argv)
{
	const char *serial = NULL;
	struct sigaction sa = { .sa_handler = on_signal };
	libusb_context *ctx;
	struct th1 *t;
	int r, opt;

	while ((opt = getopt(argc, argv, "s:")) != -1) {
		if (opt != 's')
			return usage();
		serial = optarg;
	}
	argc -= optind;
	argv += optind;
	if (!valid(argc, argv))
		return usage();

	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	setvbuf(stdout, NULL, _IOLBF, 0);

	r = libusb_init_context(&ctx, NULL, 0);
	if (r) {
		fprintf(stderr, "libusb: %s\n", libusb_strerror(r));
		return 1;
	}
	r = th1_open(ctx, serial, &t);
	if (r) {
		fprintf(stderr, "open: %s\n", libusb_strerror(r));
	} else {
		r = run(t, argc, argv);
		if (r)
			fprintf(stderr, "%s: %s\n", argv[0], libusb_strerror(r));
		th1_close(t);
	}
	libusb_exit(ctx);
	return r != 0;
}
