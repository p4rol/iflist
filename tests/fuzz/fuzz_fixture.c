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
 * fuzz_fixture.c: fixture text through parse, build, order and render,
 * with checks on the result. Built as a libFuzzer target (make fuzz) and,
 * with replay_main.c, as a program that runs the same checks on files
 * (make test runs it on every fixture case).
 *
 * Checks, for input the fixture reader accepts:
 *   - the table has a header, an underline and one line per row, and
 *     every line has the same length;
 *   - every interface in the input has exactly one row;
 *   - a row with a parent comes before the parent, and every row between
 *     them descends from that parent (a group is contiguous);
 *   - reversing the order of the input records gives the same table;
 *   - traffic rates are "N/A" or well formed, all four or none in a row,
 *     the same with the first reading reversed, and 0 for a reading
 *     compared with itself;
 *   - the traffic view has a header, an underline and one line per row,
 *     all of the same length;
 *   - selecting the first interface keeps exactly its group;
 *   - -w: each later reading refreshed into the first keeps exactly the
 *     first reading's interfaces it still has, in their order, with the
 *     later reading's counters, then adds the later reading's new ones as
 *     it has them, in its order; the rates since the reading before are
 *     "N/A" or well formed, and each row's are those the interface has in
 *     a table of the later reading itself; the steady traffic view has
 *     lines of one length.
 * A failed check prints why and aborts, which libFuzzer reports as a crash.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "iflist.h"

#define MAX_RECORDS	300	/* ordering is quadratic; keep runs fast */
#define MAX_READINGS	50

int	LLVMFuzzerTestOneInput(const uint8_t *, size_t);

static void
check(int ok, const char *what)
{
	if (!ok) {
		fprintf(stderr, "fuzz_fixture: check failed: %s\n", what);
		abort();
	}
}

/* Build, order and render raw; returns the table text (malloc'd). */
static char *
table(const struct ifl_raw *raw, size_t n, struct ifl_list *l)
{
	char *buf = NULL;
	size_t len = 0;
	FILE *fp;

	if (ifl_build(raw, n, l) == -1)
		return NULL;
	if (ifl_sort(l) == -1) {
		ifl_list_free(l);
		return NULL;
	}
	if ((fp = open_memstream(&buf, &len)) == NULL) {
		ifl_list_free(l);
		return NULL;
	}
	ifl_render_table(fp, l, 1);
	fclose(fp);
	return buf;
}

static int
descends(const struct ifl_iface *f, const struct ifl_iface *p)
{
	for (f = f->parent; f != NULL; f = f->parent)
		if (f == p)
			return 1;
	return 0;
}

static void
check_table(const char *text, const struct ifl_raw *raw, size_t nraw,
    const struct ifl_list *l)
{
	const char *p, *nl;
	size_t lines = 0, width = 0, i, j, k, found;

	for (p = text; *p != '\0'; p = nl + 1) {
		nl = strchr(p, '\n');
		check(nl != NULL, "table ends with a newline");
		if (lines == 0)
			width = (size_t)(nl - p);
		check((size_t)(nl - p) == width, "all lines the same length");
		lines++;
	}
	check(lines == l->n + 2, "header, underline and one line per row");

	for (i = 0; i < nraw; i++) {
		for (found = 0, j = 0; j < l->n; j++)
			if (strcmp(l->v[j]->name, raw[i].name) == 0)
				found++;
		check(found == 1, "each input interface has one row");
	}

	for (i = 0; i < l->n; i++) {
		const struct ifl_iface *f = l->v[i];

		if (f->parent == NULL)
			continue;
		for (j = i + 1; j < l->n && l->v[j] != f->parent; j++)
			;
		check(j < l->n, "child before its parent");
		for (k = i + 1; k < j; k++)
			check(descends(l->v[k], f->parent),
			    "rows between child and parent are in its group");
	}
}

/*
 * Selecting one interface keeps it, and keeps exactly its group: every
 * kept row has the same top parent, and every kept row's parent is kept.
 */
static void
check_select(struct ifl_list *l, char *name)
{
	const struct ifl_iface *top, *t;
	size_t i, before = l->n;

	if (ifl_select(l, &name, 1) == -1)
		return;
	check(ifl_find(l, name) != NULL, "the selected interface is kept");
	check(l->n <= before, "selecting does not add rows");
	for (top = ifl_find(l, name); top->parent != NULL; top = top->parent)
		;
	for (i = 0; i < l->n; i++) {
		for (t = l->v[i]; t->parent != NULL; t = t->parent)
			;
		check(t == top, "every kept row is in the selected group");
		check(l->v[i]->parent == NULL ||
		    ifl_find(l, l->v[i]->parent->name) == l->v[i]->parent,
		    "a kept row's parent is kept");
	}
}

/*
 * A rate as ifl_format_pps (bits 0) or ifl_format_bps (bits 1) writes
 * it: digits, a decimal only below 100 and never ".0", then a unit; not
 * cut short by its buffer.
 */
static int
rate_ok(const char *s, int bits)
{
	static const char *pps[] = { "", "k", "M", "G", NULL };
	static const char *bps[] = { " bps", " kbps", " Mbps", " Gbps", NULL };
	const char **u;
	const char *p = s;
	size_t digits = 0;

	if (strlen(s) >= IFL_RATESIZ - 1)
		return 0;
	while (*p >= '0' && *p <= '9') {
		p++;
		digits++;
	}
	if (digits == 0 || (digits > 1 && s[0] == '0'))
		return 0;
	if (*p == '.') {
		if (digits > 2 || p[1] < '1' || p[1] > '9')
			return 0;
		p += 2;
	}
	for (u = bits ? bps : pps; *u != NULL; u++)
		if (strcmp(p, *u) == 0)
			return 1;
	return 0;
}

/*
 * The four rate texts of every row, one after the other, each padded
 * with NULs (malloc'd), so that two lists compare with memcmp.
 */
static char *
rate_texts(const struct ifl_list *l)
{
	char *buf;
	size_t i;

	if ((buf = calloc(l->n ? l->n : 1, 4 * IFL_RATESIZ)) == NULL)
		return NULL;
	for (i = 0; i < l->n; i++) {
		const struct ifl_iface *f = l->v[i];

		snprintf(buf + (4 * i + 0) * IFL_RATESIZ, IFL_RATESIZ, "%s",
		    f->in_pps);
		snprintf(buf + (4 * i + 1) * IFL_RATESIZ, IFL_RATESIZ, "%s",
		    f->out_pps);
		snprintf(buf + (4 * i + 2) * IFL_RATESIZ, IFL_RATESIZ, "%s",
		    f->in_rate);
		snprintf(buf + (4 * i + 3) * IFL_RATESIZ, IFL_RATESIZ, "%s",
		    f->out_rate);
	}
	return buf;
}

/*
 * Rates between the two readings: each is "N/A" or a well-formed rate;
 * reversing the first reading changes none (it is matched by name); and
 * a reading compared with itself gives 0 for every row with counters.
 */
static void
check_rates(struct ifl_list *l, const struct ifl_readings *fx)
{
	const struct ifl_raw *before = fx->before ? fx->before : fx->raw;
	size_t nbefore = fx->before ? fx->nbefore : fx->n, i;
	struct ifl_raw *rev;
	char *t1, *t2;

	ifl_rates(l, fx->raw, fx->n, before, nbefore, fx->elapsed_ns);
	for (i = 0; i < l->n; i++) {
		const struct ifl_iface *f = l->v[i];

		check(strcmp(f->in_pps, "N/A") == 0 ||
		    (rate_ok(f->in_pps, 0) && rate_ok(f->out_pps, 0) &&
		    rate_ok(f->in_rate, 1) && rate_ok(f->out_rate, 1)),
		    "rates are N/A or well formed");
		check((strcmp(f->in_pps, "N/A") == 0) ==
		    (strcmp(f->out_rate, "N/A") == 0),
		    "a row has all four rates or none");
	}

	if ((t1 = rate_texts(l)) != NULL &&
	    (rev = calloc(nbefore ? nbefore : 1, sizeof(*rev))) != NULL) {
		for (i = 0; i < nbefore; i++)
			rev[i] = before[nbefore - 1 - i];
		ifl_rates(l, fx->raw, fx->n, rev, nbefore, fx->elapsed_ns);
		if ((t2 = rate_texts(l)) != NULL) {
			check(memcmp(t1, t2, (l->n ? l->n : 1) * 4 *
			    IFL_RATESIZ) == 0,
			    "same rates for the first reading reversed");
			free(t2);
		}
		free(rev);
	}
	free(t1);

	ifl_rates(l, fx->raw, fx->n, fx->raw, fx->n, fx->elapsed_ns);
	for (i = 0; i < l->n; i++) {
		const struct ifl_iface *f = l->v[i];

		if (!f->has_raw || !fx->raw[f->raw].has_counters)
			continue;
		check(strcmp(f->in_pps, "0") == 0 &&
		    strcmp(f->out_pps, "0") == 0 &&
		    strcmp(f->in_rate, "0 bps") == 0 &&
		    strcmp(f->out_rate, "0 bps") == 0,
		    "a reading compared with itself gives 0");
	}
}

/* The traffic view: header, underline, one line per row, all as long. */
static void
check_traffic(const struct ifl_list *l, int minrate)
{
	char *buf = NULL;
	const char *p, *nl;
	size_t len = 0, lines = 0, width = 0, rendered;
	FILE *fp;

	if ((fp = open_memstream(&buf, &len)) == NULL)
		return;
	rendered = ifl_render_traffic(fp, l, 1, minrate, "\n");
	fclose(fp);
	for (p = buf; *p != '\0'; p = nl + 1) {
		nl = strchr(p, '\n');
		check(nl != NULL, "traffic view ends with a newline");
		if (lines == 0)
			width = (size_t)(nl - p);
		check((size_t)(nl - p) == width,
		    "traffic view lines the same length");
		lines++;
	}
	check(lines == l->n + 2, "traffic view: header, underline, rows");
	check(rendered == lines, "traffic view: the lines it says it wrote");
	free(buf);
}

static const struct ifl_raw *
raw_named(const struct ifl_raw *raw, size_t n, const char *name)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (strcmp(raw[i].name, name) == 0)
			return &raw[i];
	return NULL;
}

/* Every field equal (not memcmp: a struct copy need not keep padding). */
static int
same_raw(const struct ifl_raw *a, const struct ifl_raw *b)
{
	return strcmp(a->name, b->name) == 0 && a->kind == b->kind &&
	    a->lladdr_len == b->lladdr_len &&
	    memcmp(a->lladdr, b->lladdr, sizeof(a->lladdr)) == 0 &&
	    a->has_inet == b->has_inet && a->inet_addr == b->inet_addr &&
	    a->has_mask == b->has_mask && a->inet_mask == b->inet_mask &&
	    a->up == b->up && a->link == b->link &&
	    a->baudrate == b->baudrate &&
	    a->has_counters == b->has_counters &&
	    a->ipackets == b->ipackets && a->opackets == b->opackets &&
	    a->ibytes == b->ibytes && a->obytes == b->obytes &&
	    strcmp(a->vlan_parent, b->vlan_parent) == 0 &&
	    strcmp(a->pppoe_parent, b->pppoe_parent) == 0;
}

/* -w over the series: see the list at the top. */
static void
check_watch(const struct ifl_fixture *fx)
{
	const struct ifl_reading *base = &fx->v[0];
	const struct ifl_raw *c;
	const struct ifl_iface *g;
	struct ifl_raw *merged;
	struct ifl_list l, lc;
	size_t nmerged, i, j, k, want, rows;

	for (i = 1; i < fx->n; i++) {
		const struct ifl_reading *cur = &fx->v[i];

		if (ifl_refresh(base->raw, base->n, cur->raw, cur->n, &merged,
		    &nmerged) == -1)
			return;
		for (j = want = 0; j < base->n; j++)
			if (raw_named(cur->raw, cur->n, base->raw[j].name))
				want++;
		for (j = 0, k = want; j < cur->n; j++) {
			if (raw_named(base->raw, base->n, cur->raw[j].name))
				continue;
			check(k < nmerged && same_raw(&merged[k], &cur->raw[j]),
			    "-w adds each new interface as the reading has it");
			k++;
		}
		check(nmerged == k, "-w keeps the first reading's interfaces "
		    "that the later one has, and adds the new ones");
		for (j = k = 0; j < want; j++) {
			while (k < base->n && strcmp(base->raw[k].name,
			    merged[j].name) != 0)
				k++;
			check(k < base->n, "-w keeps the first reading's order");
			c = raw_named(cur->raw, cur->n, merged[j].name);
			check(c != NULL && merged[j].kind == base->raw[k].kind &&
			    merged[j].baudrate == base->raw[k].baudrate &&
			    merged[j].up == c->up && merged[j].link == c->link &&
			    merged[j].has_counters == c->has_counters &&
			    merged[j].ipackets == c->ipackets &&
			    merged[j].obytes == c->obytes,
			    "-w takes state and counters from the later reading");
			k++;
		}
		if (ifl_build(merged, nmerged, &l) == -1) {
			free(merged);
			return;
		}
		if (ifl_sort(&l) == -1) {
			ifl_list_free(&l);
			free(merged);
			return;
		}
		ifl_rates(&l, merged, nmerged, fx->v[i - 1].raw,
		    fx->v[i - 1].n, cur->elapsed_ns);
		free(merged);
		/* The later reading on its own, as iflist -r would show it. */
		if (ifl_build(cur->raw, cur->n, &lc) == -1) {
			ifl_list_free(&l);
			return;
		}
		ifl_rates(&lc, cur->raw, cur->n, fx->v[i - 1].raw,
		    fx->v[i - 1].n, cur->elapsed_ns);
		for (j = rows = 0; j < l.n; j++) {
			const struct ifl_iface *f = l.v[j];

			check(strcmp(f->in_pps, "N/A") == 0 ||
			    (rate_ok(f->in_pps, 0) && rate_ok(f->out_pps, 0) &&
			    rate_ok(f->in_rate, 1) && rate_ok(f->out_rate, 1)),
			    "-w rates are N/A or well formed");
			if (!f->has_raw)
				continue;
			rows++;
			g = ifl_find(&lc, f->name);
			check(g != NULL && strcmp(f->in_pps, g->in_pps) == 0 &&
			    strcmp(f->out_pps, g->out_pps) == 0 &&
			    strcmp(f->in_rate, g->in_rate) == 0 &&
			    strcmp(f->out_rate, g->out_rate) == 0,
			    "-w rates are the interface's own");
		}
		check(rows == nmerged, "-w: one row per interface");
		check_traffic(&l, IFL_RATE_STEADY);
		ifl_list_free(&lc);
		ifl_list_free(&l);
	}
}

int
LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct ifl_fixture series;
	struct ifl_readings fx;
	struct ifl_raw *raw, *rev;
	struct ifl_list l1, l2;
	char err[256], *t1, *t2;
	size_t n, i;
	FILE *fp;
	int rc;

	if (size == 0 || (fp = fmemopen((void *)(uintptr_t)data, size, "r")) ==
	    NULL)
		return 0;
	rc = ifl_fixture_parse(fp, &series, err, sizeof(err));
	fclose(fp);
	if (rc != 0)
		return 0;
	check(series.n >= 1, "a fixture has a reading");
	for (i = 0; i < series.n; i++) {
		if (series.n > MAX_READINGS || series.v[i].n > MAX_RECORDS) {
			ifl_fixture_free(&series);
			return 0;
		}
		check(i == 0 ? series.v[i].elapsed_ns == 0 :
		    series.v[i].elapsed_ns > 0,
		    "each reading after the first has a time above 0");
	}
	/* As iflist -r sees it: the last reading and the one before. */
	memset(&fx, 0, sizeof(fx));
	fx.raw = series.v[series.n - 1].raw;
	fx.n = series.v[series.n - 1].n;
	if (series.n > 1) {
		fx.before = series.v[series.n - 2].raw;
		fx.nbefore = series.v[series.n - 2].n;
		fx.elapsed_ns = series.v[series.n - 1].elapsed_ns;
	} else
		fx.elapsed_ns = 1000000000ULL;	/* compared with itself */
	raw = fx.raw;
	n = fx.n;
	if ((t1 = table(raw, n, &l1)) == NULL) {
		ifl_fixture_free(&series);
		return 0;
	}
	check_table(t1, raw, n, &l1);
	check_rates(&l1, &fx);
	check_traffic(&l1, 0);

	if ((rev = calloc(n ? n : 1, sizeof(*rev))) != NULL) {
		for (i = 0; i < n; i++)
			rev[i] = raw[n - 1 - i];
		if ((t2 = table(rev, n, &l2)) != NULL) {
			check(strcmp(t1, t2) == 0,
			    "same table for the input reversed");
			free(t2);
			ifl_list_free(&l2);
		}
		free(rev);
	}
	free(t1);
	if (n > 0)
		check_select(&l1, raw[0].name);
	ifl_list_free(&l1);
	check_watch(&series);
	ifl_fixture_free(&series);
	return 0;
}
