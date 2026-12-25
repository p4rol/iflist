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
 * rates-test: the traffic rates of model.c, worked out and formatted.
 *
 *	rates-test
 *
 * Checks ifl_format_pps and ifl_format_bps at their unit boundaries, and
 * ifl_rates on readings made here: normal traffic, each reason for "-",
 * counters near 2^64, and readings in different orders; and ifl_refresh,
 * with a run of -w readings whose intervals join up. Prints one line
 * per failure and a count; exits 1 when any check fails. Run by
 * "make test".
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "iflist.h"

static int checks, failed;

static void
expect(const char *what, const char *got, const char *want)
{
	checks++;
	if (strcmp(got, want) != 0) {
		printf("FAIL %s: \"%s\", want \"%s\"\n", what, got, want);
		failed++;
	}
}

static void
pps(double v, const char *want)
{
	char buf[IFL_RATESIZ], what[64];

	ifl_format_pps(v, buf, sizeof(buf));
	snprintf(what, sizeof(what), "pps %.4f", v);
	expect(what, buf, want);
}

static void
bps(double v, const char *want)
{
	char buf[IFL_RATESIZ], what[64];

	ifl_format_bps(v, buf, sizeof(buf));
	snprintf(what, sizeof(what), "bps %.4f", v);
	expect(what, buf, want);
}

/* A reading of one interface. */
static struct ifl_raw
rec(const char *name, int has, uint64_t ipk, uint64_t opk, uint64_t ib,
    uint64_t ob)
{
	struct ifl_raw r;

	memset(&r, 0, sizeof(r));
	snprintf(r.name, sizeof(r.name), "%s", name);
	r.kind = IFL_KIND_ETHER;
	r.has_counters = has;
	r.ipackets = ipk;
	r.opackets = opk;
	r.ibytes = ib;
	r.obytes = ob;
	return r;
}

/*
 * The rates of interface name, between before and now, ns apart, as
 * "in_pps out_pps in_rate out_rate".
 */
static void
rates(const char *what, const struct ifl_raw *now, size_t nnow,
    const struct ifl_raw *before, size_t nbefore, uint64_t ns,
    const char *name, const char *want)
{
	struct ifl_list l;
	struct ifl_iface *f;
	char got[4 * IFL_RATESIZ + 4];

	if (ifl_build(now, nnow, &l) == -1) {
		printf("FAIL %s: out of memory\n", what);
		checks++;
		failed++;
		return;
	}
	ifl_rates(&l, now, nnow, before, nbefore, ns);
	if ((f = ifl_find(&l, name)) == NULL)
		snprintf(got, sizeof(got), "no row %s", name);
	else
		snprintf(got, sizeof(got), "%s %s %s %s", f->in_pps,
		    f->out_pps, f->in_rate, f->out_rate);
	expect(what, got, want);
	ifl_list_free(&l);
}

/* text has the digits of a whole number, then unit, and is not cut. */
static int
whole_in(const char *text, const char *unit)
{
	size_t d = strspn(text, "0123456789");

	return d >= 19 && strcmp(text + d, unit) == 0 &&
	    strlen(text) < IFL_RATESIZ - 1;
}

/* ix0 from before (a) to now (b) in 1 ns: huge rates, in the top unit. */
static void
fits(const char *what, const struct ifl_raw *b, const struct ifl_raw *a)
{
	struct ifl_list l;
	struct ifl_iface *f;

	checks++;
	if (ifl_build(b, 1, &l) == -1) {
		printf("FAIL %s: out of memory\n", what);
		failed++;
		return;
	}
	if ((f = ifl_find(&l, "ix0")) == NULL) {
		printf("FAIL %s: no row\n", what);
		failed++;
		ifl_list_free(&l);
		return;
	}
	ifl_rates(&l, b, 1, a, 1, 1);
	if (!whole_in(f->in_pps, "G") || !whole_in(f->out_pps, "G") ||
	    !whole_in(f->in_rate, " Gbps") || !whole_in(f->out_rate, " Gbps")) {
		printf("FAIL %s: \"%s\" \"%s\" \"%s\" \"%s\"\n", what,
		    f->in_pps, f->out_pps, f->in_rate, f->out_rate);
		failed++;
	}
	ifl_list_free(&l);
}

#define SEC	1000000000ULL
#define MAX64	18446744073709551615ULL
#define NA	"N/A N/A N/A N/A"
#define ZERO	"0 0 0 bps 0 bps"

static void
yes(const char *what, int ok)
{
	checks++;
	if (!ok) {
		printf("FAIL %s\n", what);
		failed++;
	}
}

/*
 * ifl_refresh: the first reading's interfaces that the later one still
 * has, in the first one's order, with IFF_UP, link state and counters
 * from the later one and everything else from the first; then the
 * interfaces only in the later one, as it has them.
 */
static void
refresh(void)
{
	struct ifl_raw base[3], now[3], *m;
	size_t n;

	base[0] = rec("ix0", 1, 1, 1, 1, 1);
	base[0].baudrate = 1000000000ULL;
	base[0].up = 1;
	base[0].link = IFL_LINK_UP;
	base[0].has_inet = 1;
	base[1] = rec("lo0", 1, 2, 2, 2, 2);
	base[2] = rec("vlan5", 1, 3, 3, 3, 3);
	base[2].kind = IFL_KIND_VLAN;
	snprintf(base[2].vlan_parent, sizeof(base[2].vlan_parent), "ix0");
	/* lo0 is gone, new0 is new, and the order differs. */
	now[0] = rec("vlan5", 0, 0, 0, 0, 0);
	now[0].up = 1;
	now[1] = rec("new0", 1, 9, 9, 9, 9);
	now[1].kind = IFL_KIND_WIREGUARD;
	now[1].up = 1;
	now[2] = rec("ix0", 1, 4, 5, 6, 7);
	now[2].kind = IFL_KIND_OTHER;
	now[2].link = IFL_LINK_DOWN;
	if (ifl_refresh(base, 3, now, 3, &m, &n) == -1) {
		yes("refresh: out of memory", 0);
		return;
	}
	yes("refresh keeps ix0 and vlan5, then adds new0", n == 3 &&
	    strcmp(m[0].name, "ix0") == 0 && strcmp(m[1].name, "vlan5") == 0 &&
	    strcmp(m[2].name, "new0") == 0);
	if (n == 3) {
		yes("refresh: new0 as the later reading has it",
		    m[2].kind == IFL_KIND_WIREGUARD && m[2].up == 1 &&
		    m[2].has_counters && m[2].ipackets == 9 &&
		    m[2].obytes == 9);
		yes("refresh: ix0 state from the later reading",
		    m[0].up == 0 && m[0].link == IFL_LINK_DOWN);
		yes("refresh: ix0 counters from the later reading",
		    m[0].has_counters && m[0].ipackets == 4 &&
		    m[0].opackets == 5 && m[0].ibytes == 6 && m[0].obytes == 7);
		yes("refresh: ix0 kind, speed, address from the first",
		    m[0].kind == IFL_KIND_ETHER &&
		    m[0].baudrate == 1000000000ULL && m[0].has_inet);
		yes("refresh: vlan5 parent from the first, no counters now",
		    m[1].kind == IFL_KIND_VLAN &&
		    strcmp(m[1].vlan_parent, "ix0") == 0 &&
		    m[1].up == 1 && !m[1].has_counters);
	}
	free(m);

	if (ifl_refresh(base, 3, now, 0, &m, &n) == -1) {
		yes("refresh: out of memory", 0);
		return;
	}
	yes("refresh with nothing left", n == 0);
	free(m);

	if (ifl_refresh(base, 0, now, 3, &m, &n) == -1) {
		yes("refresh: out of memory", 0);
		return;
	}
	yes("refresh from nothing: all new, in the later reading's order",
	    n == 3 && strcmp(m[0].name, "vlan5") == 0 &&
	    strcmp(m[1].name, "new0") == 0 && strcmp(m[2].name, "ix0") == 0 &&
	    m[2].kind == IFL_KIND_OTHER);
	free(m);
}

/*
 * -w as cli.c runs it: each reading refreshed into the first and compared
 * with the reading before it, not with the first, so the intervals join
 * up. The bytes in of ix0 over 1, 2 and 0.5 seconds: 1000, then 500, then
 * 2500; the rates times the intervals add up to the 4000 bytes between
 * the first and last readings.
 */
static void
joined(void)
{
	static const uint64_t ibytes[4] = { 100, 1100, 1600, 4100 };
	static const uint64_t ns[4] = { 0, SEC, 2 * SEC, SEC / 2 };
	static const char *want[4] = { NULL, "8 kbps", "2 kbps", "40 kbps" };
	struct ifl_raw r[4], base, *m;
	struct ifl_list l;
	struct ifl_iface *f;
	char what[64];
	size_t n;
	double bits = 0;
	int i;

	base = rec("ix0", 1, 0, 0, ibytes[0], 0);
	r[0] = base;
	for (i = 1; i < 4; i++) {
		r[i] = rec("ix0", 1, 0, 0, ibytes[i], 0);
		if (ifl_refresh(&base, 1, &r[i], 1, &m, &n) == -1)
			return;
		if (ifl_build(m, n, &l) == -1) {
			free(m);
			return;
		}
		free(m);
		ifl_rates(&l, &r[i], 1, &r[i - 1], 1, ns[i]);
		snprintf(what, sizeof(what), "joined interval %d", i);
		if ((f = ifl_find(&l, "ix0")) != NULL) {
			expect(what, f->in_rate, want[i]);
			bits += (double)(r[i].ibytes - r[i - 1].ibytes) * 8;
		}
		ifl_list_free(&l);
	}
	/* 8 kbps * 1 s + 2 kbps * 2 s + 40 kbps * 0.5 s = 32000 bits. */
	yes("joined intervals add up to the first and last readings",
	    bits == (double)(ibytes[3] - ibytes[0]) * 8 && bits == 32000);
}

int
main(void)
{
	struct ifl_raw a[3], b[3];

	/* Packets per second: whole numbers to 9999, then k, M, G. */
	pps(0, "0");
	pps(0.4, "0");
	pps(0.5, "1");
	pps(14, "14");
	pps(1020, "1020");
	pps(9999, "9999");
	pps(9999.4, "9999");
	pps(9999.5, "10k");
	pps(10000, "10k");
	pps(12345, "12.3k");
	pps(99949, "99.9k");
	pps(99950, "100k");
	pps(123456, "123k");
	pps(999499, "999k");
	pps(999500, "1M");
	pps(1250000, "1.3M");
	pps(1.5e9, "1.5G");
	pps(2e12, "2000G");

	/* Bits per second: one decimal below 100. */
	bps(0, "0 bps");
	bps(0.04, "0 bps");
	bps(2.7, "2.7 bps");
	bps(8, "8 bps");
	bps(99.94, "99.9 bps");
	bps(99.95, "100 bps");
	bps(999, "999 bps");
	bps(999.5, "1 kbps");
	bps(1000, "1 kbps");
	bps(11000, "11 kbps");
	bps(99949, "99.9 kbps");
	bps(99950, "100 kbps");
	bps(999960, "1 Mbps");
	bps(1.2e6, "1.2 Mbps");
	bps(9.8e6, "9.8 Mbps");
	bps(10.1e6, "10.1 Mbps");
	bps(999.96e6, "1 Gbps");
	bps(2.5e9, "2.5 Gbps");
	bps(1e12, "1000 Gbps");
	bps(1.5e18, "1500000000 Gbps");

	/* Normal traffic, the WAN of the mock-up. */
	a[0] = rec("ix0", 1, 100, 50, 150000, 60000);
	b[0] = rec("ix0", 1, 1120, 762, 1375000, 210000);
	rates("one second", b, 1, a, 1, SEC, "ix0",
	    "1020 712 9.8 Mbps 1.2 Mbps");

	/* 4 seconds: 49975 bytes is 99950 bits per second, a half. */
	a[0] = rec("ix0", 1, 0, 0, 0, 0);
	b[0] = rec("ix0", 1, 40, 4, 49975, 4000);
	rates("four seconds", b, 1, a, 1, 4 * SEC, "ix0",
	    "10 1 100 kbps 8 kbps");

	/* Half a second doubles the rate. */
	b[0] = rec("ix0", 1, 500, 0, 125, 0);
	rates("half a second", b, 1, a, 1, SEC / 2, "ix0",
	    "1000 0 2 kbps 0 bps");

	/* No traffic is 0, not "-". */
	a[0] = rec("ix0", 1, 7, 7, 700, 700);
	b[0] = rec("ix0", 1, 7, 7, 700, 700);
	rates("quiet", b, 1, a, 1, SEC, "ix0", ZERO);

	/* "-": not in the first reading. */
	a[0] = rec("em1", 1, 0, 0, 0, 0);
	b[0] = rec("ix0", 1, 9, 9, 9, 9);
	rates("new interface", b, 1, a, 1, SEC, "ix0", NA);

	/* "-": no counters in either reading. */
	a[0] = rec("ix0", 0, 0, 0, 0, 0);
	b[0] = rec("ix0", 1, 9, 9, 9, 9);
	rates("no counters before", b, 1, a, 1, SEC, "ix0", NA);
	a[0] = rec("ix0", 1, 0, 0, 0, 0);
	b[0] = rec("ix0", 0, 0, 0, 0, 0);
	rates("no counters now", b, 1, a, 1, SEC, "ix0", NA);

	/* "-": any one counter went down (destroyed and made again). */
	a[0] = rec("ix0", 1, 10, 10, 10, 10);
	b[0] = rec("ix0", 1, 9, 20, 20, 20);
	rates("ipackets down", b, 1, a, 1, SEC, "ix0", NA);
	b[0] = rec("ix0", 1, 20, 9, 20, 20);
	rates("opackets down", b, 1, a, 1, SEC, "ix0", NA);
	b[0] = rec("ix0", 1, 20, 20, 9, 20);
	rates("ibytes down", b, 1, a, 1, SEC, "ix0", NA);
	b[0] = rec("ix0", 1, 20, 20, 20, 9);
	rates("obytes down", b, 1, a, 1, SEC, "ix0", NA);

	/* "-": no time between the readings. */
	a[0] = rec("ix0", 1, 0, 0, 0, 0);
	b[0] = rec("ix0", 1, 9, 9, 9, 9);
	rates("zero time", b, 1, a, 1, 0, "ix0", NA);

	/* Near 2^64: the difference is exact. */
	a[0] = rec("ix0", 1, MAX64 - 1000, MAX64 - 1, MAX64 - 125000,
	    MAX64);
	b[0] = rec("ix0", 1, MAX64 - 1, MAX64, MAX64, MAX64);
	rates("near 2^64", b, 1, a, 1, SEC, "ix0", "999 1 1 Mbps 0 bps");

	/*
	 * The largest difference over 1 ns: about 1.8e19 G and 1.5e20 Gbps,
	 * whole numbers in the top unit, not cut short by the buffer.
	 */
	a[0] = rec("ix0", 1, 0, 0, 0, 0);
	b[0] = rec("ix0", 1, MAX64, MAX64, MAX64, MAX64);
	fits("2^64 in 1 ns", b, a);

	/*
	 * Matched by name, whatever the order of either reading; each
	 * interface starts from different counters, so a wrong match shows.
	 */
	a[0] = rec("lo0", 1, 1, 1, 1, 1);
	a[1] = rec("em0", 1, 2, 2, 2, 2);
	a[2] = rec("ix0", 1, 0, 0, 0, 0);
	b[0] = rec("ix0", 1, 1, 2, 3, 4);
	b[1] = rec("lo0", 1, 5, 6, 7, 8);
	b[2] = rec("em0", 1, 9, 10, 11, 12);
	rates("order ix0", b, 3, a, 3, SEC, "ix0", "1 2 24 bps 32 bps");
	rates("order lo0", b, 3, a, 3, SEC, "lo0", "4 5 48 bps 56 bps");
	rates("order em0", b, 3, a, 3, SEC, "em0", "7 8 72 bps 80 bps");

	/*
	 * "-": a parent added for a VLAN has no reading of its own, even
	 * though its raw index (0) is the VLAN's, which has traffic.
	 */
	b[0] = rec("vlan5", 1, 9, 9, 9, 9);
	b[0].kind = IFL_KIND_VLAN;
	snprintf(b[0].vlan_parent, sizeof(b[0].vlan_parent), "em9");
	a[0] = rec("vlan5", 1, 0, 0, 0, 0);
	a[1] = rec("em9", 1, 0, 0, 0, 0);
	rates("added parent", b, 1, a, 2, SEC, "em9", NA);
	rates("its VLAN", b, 1, a, 2, SEC, "vlan5", "9 9 72 bps 72 bps");

	refresh();
	joined();

	printf("rates: %d checks, %d failed\n", checks, failed);
	return failed ? 1 : 0;
}
