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
 * iflist-fixture: iflist reading interface records from a fixture file
 * (see fixture.c) instead of from the kernel.
 *
 *	iflist-fixture [-R] [-k K] [-t seconds] file [-- iflist-argument ...]
 *
 * -k K rotates the records left by K before the model sees them, and -R
 * then reverses them, so tests can check that the output does not depend
 * on the order the kernel lists interfaces in. -t sets an alarm: a run
 * that takes longer is killed by SIGALRM (exit status 142 in sh), so a
 * test runner needs no second process to time it. The arguments after "--"
 * are iflist's own options and interface names; the exit status and
 * messages are iflist's, except that a fixture error exits 2 with an
 * "iflist-fixture:" message.
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "iflist.h"

struct fixture {
	const char	*file;
	size_t		 k;
	int		 reverse;
	struct ifl_fixture readings;	/* -w: those the stepper gives */
	size_t		 next;		/* the next one it gives */
	uint64_t	 clock_ns;	/* -w: since the first reading */
};

static void
usage(void)
{
	fprintf(stderr, "usage: iflist-fixture [-R] [-k K] [-t seconds] file "
	    "[-- iflist-argument ...]\n");
	exit(2);
}

static int
reorder(struct ifl_raw *raw, size_t n, size_t k, int reverse)
{
	struct ifl_raw *tmp;
	size_t i;

	if (n < 2)
		return 0;
	if ((tmp = calloc(n, sizeof(*tmp))) == NULL)
		return -1;
	for (i = 0; i < n; i++)
		tmp[i] = raw[(i + k) % n];
	for (i = 0; i < n; i++)
		raw[i] = reverse ? tmp[n - 1 - i] : tmp[i];
	free(tmp);
	return 0;
}

/* Move reading i of the series into raw and n. */
static void
take(struct ifl_fixture *series, size_t i, struct ifl_raw **raw, size_t *n)
{
	*raw = series->v[i].raw;
	*n = series->v[i].n;
	series->v[i].raw = NULL;
	series->v[i].n = 0;
}

/*
 * The readings of the fixture file. The interval of -i is not waited
 * for: the elapsed time of each reading stands for it, so cases do not
 * sleep. IFL_LOAD_ONE takes the last reading; IFL_LOAD_TWO the last two;
 * IFL_LOAD_WATCH the first, and the stepper gives the rest; so does
 * IFL_LOAD_INPLACE, with standard output a terminal when the file says
 * "terminal".
 */
static int
load_fixture(void *ctx, int mode, unsigned int interval,
    struct ifl_readings *rd)
{
	struct fixture *fx = ctx;
	struct ifl_fixture *series = &fx->readings;
	char err[512];
	size_t i, last;
	FILE *fp;
	int rc;

	(void)interval;
	if ((fp = fopen(fx->file, "r")) == NULL) {
		perror(fx->file);
		return 2;
	}
	rc = ifl_fixture_parse(fp, series, err, sizeof(err));
	fclose(fp);
	if (rc == -1) {
		fprintf(stderr, "iflist-fixture: %s\n", err);
		return 2;
	}
	/* Every reading is reordered: rates match them by name. */
	for (i = 0; i < series->n; i++) {
		if (reorder(series->v[i].raw, series->v[i].n,
		    series->v[i].n ? fx->k % series->v[i].n : 0,
		    fx->reverse) == -1) {
			fputs("iflist: out of memory\n", stderr);
			ifl_fixture_free(series);
			return IFL_EXIT_ERROR;
		}
	}
	last = series->n - 1;
	if (mode == IFL_LOAD_INPLACE)
		rd->tty = series->terminal;
	if (mode == IFL_LOAD_WATCH || mode == IFL_LOAD_INPLACE) {
		take(series, 0, &rd->raw, &rd->n);
		fx->next = 1;
		return IFL_EXIT_OK;
	}
	take(series, last, &rd->raw, &rd->n);
	if (mode == IFL_LOAD_TWO && last > 0) {
		take(series, last - 1, &rd->before, &rd->nbefore);
		rd->elapsed_ns = series->v[last].elapsed_ns;
	} else if (mode == IFL_LOAD_TWO) {
		/* One reading, compared with itself: any time gives 0. */
		rd->elapsed_ns = 1000000000ULL;
	}
	ifl_fixture_free(series);
	return IFL_EXIT_OK;
}

/*
 * -w: the next reading of the file, with its elapsed time, and as the
 * time of day the elapsed times so far after 00:00:00. IFL_STEP_END after
 * the last one.
 */
static int
step_fixture(void *ctx, unsigned int interval, struct ifl_raw **raw,
    size_t *n, uint64_t *ns, char *when, size_t whensz)
{
	struct fixture *fx = ctx;
	struct ifl_fixture *series = &fx->readings;
	uint64_t s;

	(void)interval;
	if (fx->next >= series->n) {
		ifl_fixture_free(series);
		return IFL_STEP_END;
	}
	*ns = series->v[fx->next].elapsed_ns;
	take(series, fx->next++, raw, n);
	fx->clock_ns += *ns;
	s = fx->clock_ns / 1000000000ULL;
	snprintf(when, whensz, "%02u:%02u:%02u",
	    (unsigned int)(s / 3600 % 24), (unsigned int)(s / 60 % 60),
	    (unsigned int)(s % 60));
	return IFL_EXIT_OK;
}

int
main(int argc, char *argv[])
{
	struct fixture fx;
	unsigned long t;
	char *end;
	int i, rc;

	memset(&fx, 0, sizeof(fx));
	for (i = 1; i < argc && argv[i][0] == '-'; i++) {
		if (strcmp(argv[i], "-R") == 0)
			fx.reverse = 1;
		else if (strcmp(argv[i], "-k") == 0 && i + 1 < argc) {
			errno = 0;
			fx.k = strtoul(argv[++i], &end, 10);
			if (argv[i][0] < '0' || argv[i][0] > '9' ||
			    *end != '\0' || errno != 0)
				usage();
		} else if (strcmp(argv[i], "-t") == 0 && i + 1 < argc) {
			errno = 0;
			t = strtoul(argv[++i], &end, 10);
			if (argv[i][0] < '1' || argv[i][0] > '9' ||
			    *end != '\0' || errno != 0 || t > 3600)
				usage();
			alarm((unsigned int)t);
		} else
			usage();
	}
	if (i >= argc)
		usage();
	fx.file = argv[i++];
	if (i < argc) {
		if (strcmp(argv[i], "--") != 0)
			usage();
		/* iflist sees "iflist" and the arguments after "--". */
		argv[i] = "iflist";
		rc = ifl_main(argc - i, argv + i, load_fixture, step_fixture,
		    &fx, stdout, stderr);
	} else {
		argv[0] = "iflist";
		rc = ifl_main(1, argv, load_fixture, step_fixture, &fx, stdout,
		    stderr);
	}
	/* -w can end early (-c, an error): free what it did not take. */
	ifl_fixture_free(&fx.readings);
	return rc;
}
