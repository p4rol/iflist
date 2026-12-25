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
 * failalloc.c: counting allocator for the allocation-failure test build.
 *
 *	IFL_FAIL_AT=N		the Nth malloc, calloc or realloc returns NULL
 *	IFL_FAIL_COUNT=1	print "allocations: K" on standard error at exit
 *
 * Only calls from iflist's own code are counted; getline() and stdio
 * allocate inside libc, which this does not reach.
 */
#include <stdio.h>
#include <stdlib.h>

#include "failalloc.h"

#undef malloc
#undef calloc
#undef realloc

static long	count;
static long	fail_at = -1;

static void
report(void)
{
	fprintf(stderr, "allocations: %ld\n", count);
}

static int
fail_now(void)
{
	if (fail_at < 0) {
		const char *s = getenv("IFL_FAIL_AT");

		fail_at = s != NULL ? atol(s) : 0;
		if (getenv("IFL_FAIL_COUNT") != NULL)
			atexit(report);
	}
	return ++count == fail_at;
}

void *
ifl_fa_malloc(size_t n)
{
	return fail_now() ? NULL : malloc(n);
}

void *
ifl_fa_calloc(size_t n, size_t m)
{
	return fail_now() ? NULL : calloc(n, m);
}

void *
ifl_fa_realloc(void *p, size_t n)
{
	return fail_now() ? NULL : realloc(p, n);
}
