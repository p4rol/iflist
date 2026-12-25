/*
 * Copyright (c) 2024-2026 p4rol
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/*
 * iflist: list network interfaces with their addresses, link speed and
 * VLAN or PPPoE parents, or their traffic.
 */
#include <err.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "iflist.h"

/* One reading from the kernel; prints why when it fails. */
static int
read_kernel(struct ifl_raw **raw, size_t *n)
{
	int rc;

	if ((rc = ifl_collect(raw, n)) != 0) {
		if (rc == IFL_COLLECT_SYS)
			perror("iflist: reading interfaces");
		else
			fputs("iflist: out of memory\n", stderr);
		return -1;
	}
	return 0;
}

static uint64_t
ns_between(const struct timespec *a, const struct timespec *b)
{
	return (uint64_t)(b->tv_sec - a->tv_sec) * 1000000000ULL +
	    (uint64_t)b->tv_nsec - (uint64_t)a->tv_nsec;
}

/* The time of the last reading, for -w. */
struct kernel {
	struct timespec	 last;
};

static void
sleep_for(unsigned int seconds)
{
	struct timespec left, req;

	req.tv_sec = seconds;
	req.tv_nsec = 0;
	while (nanosleep(&req, &left) == -1) {
		if (errno != EINTR)
			err(IFL_EXIT_ERROR, "nanosleep");
		req = left;
	}
}

static void
now(struct timespec *t)
{
	if (clock_gettime(CLOCK_MONOTONIC, t) == -1)
		err(IFL_EXIT_ERROR, "clock_gettime");
}

/*
 * Read the interfaces from the kernel: once (IFL_LOAD_ONE), twice interval
 * seconds apart (IFL_LOAD_TWO), or once to start -w (IFL_LOAD_WATCH) or -u
 * (IFL_LOAD_INPLACE, which also asks whether standard output is a
 * terminal). Then give up everything else. The time between readings is
 * measured, not assumed: the sleep can run long.
 */
static int
load_kernel(void *ctx, int mode, unsigned int interval,
    struct ifl_readings *rd)
{
	struct kernel *k = ctx;
	struct timespec t0, t1;

	if (mode == IFL_LOAD_TWO) {
		now(&t0);
		if (read_kernel(&rd->before, &rd->nbefore) == -1)
			return IFL_EXIT_ERROR;
		sleep_for(interval);
		now(&t1);
		rd->elapsed_ns = ns_between(&t0, &t1);
	}
	if (mode == IFL_LOAD_INPLACE) {
		rd->tty = isatty(STDOUT_FILENO);
		mode = IFL_LOAD_WATCH;
	}
	if (mode == IFL_LOAD_WATCH)
		now(&k->last);
	if (read_kernel(&rd->raw, &rd->n) == -1) {
		ifl_readings_free(rd);
		return IFL_EXIT_ERROR;
	}
	/*
	 * The kernel has been read. -w goes on reading the counters with
	 * getifaddrs(3), whose sysctl needs "route" ("stdio" alone is
	 * killed); otherwise only stdout is needed.
	 */
	if (pledge(mode == IFL_LOAD_WATCH ? "stdio route" : "stdio",
	    NULL) == -1)
		err(IFL_EXIT_ERROR, "pledge");
	return IFL_EXIT_OK;
}

/*
 * -w: interval seconds after the reading before, the counters, IFF_UP and
 * link state again, with the time since that reading and the local time.
 */
static int
step_kernel(void *ctx, unsigned int interval, struct ifl_raw **raw,
    size_t *n, uint64_t *ns, char *when, size_t whensz)
{
	struct kernel *k = ctx;
	struct timespec t;
	struct tm *tm;
	time_t clock;
	int rc;

	sleep_for(interval);
	now(&t);
	if ((rc = ifl_collect_counters(raw, n)) != 0) {
		if (rc == IFL_COLLECT_SYS)
			perror("iflist: reading interfaces");
		else
			fputs("iflist: out of memory\n", stderr);
		return IFL_EXIT_ERROR;
	}
	*ns = ns_between(&k->last, &t);
	k->last = t;
	clock = time(NULL);
	if ((tm = localtime(&clock)) == NULL ||
	    strftime(when, whensz, "%H:%M:%S", tm) == 0)
		snprintf(when, whensz, "??:??:??");
	return IFL_EXIT_OK;
}

int
main(int argc, char *argv[])
{
	struct kernel k;

	memset(&k, 0, sizeof(k));
	/*
	 * The time zone is read now, while files can still be opened: -w
	 * prints the local time after pledge.
	 */
	tzset();
	/* No file is ever opened after this: unveil nothing. */
	if (unveil(NULL, NULL) == -1)
		err(IFL_EXIT_ERROR, "unveil");
	return ifl_main(argc, argv, load_kernel, step_kernel, &k, stdout,
	    stderr);
}
