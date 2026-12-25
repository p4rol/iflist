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
 * model.c: turn raw interface records into table rows and order them.
 *
 * No system calls: everything comes in through struct ifl_raw.
 */
#include <sys/types.h>
#include <sys/socket.h>

#include <arpa/inet.h>
#include <netinet/in.h>

#include <stdlib.h>
#include <string.h>

#include "iflist.h"

/* Fixture word and table label for each kind. */
static const struct {
	const char	*word;
	const char	*label;
} kinds[IFL_KIND_COUNT] = {
	[IFL_KIND_OTHER] =	{ "other",	"Other" },
	[IFL_KIND_ETHER] =	{ "ether",	"Ethernet" },
	[IFL_KIND_WIRELESS] =	{ "wireless",	"Wireless" },
	[IFL_KIND_VLAN] =	{ "vlan",	"VLAN" },
	[IFL_KIND_PPPOE] =	{ "pppoe",	"PPPoE" },
	[IFL_KIND_PPP] =	{ "ppp",	"PPP" },
	[IFL_KIND_LOOP] =	{ "loop",	"Loopback" },
	[IFL_KIND_PFLOG] =	{ "pflog",	"pflog" },
	[IFL_KIND_ENC] =	{ "enc",	"enc" },
	[IFL_KIND_PFSYNC] =	{ "pfsync",	"pfsync" },
	[IFL_KIND_BRIDGE] =	{ "bridge",	"Bridge" },
	[IFL_KIND_CARP] =	{ "carp",	"CARP" },
	[IFL_KIND_TUNNEL] =	{ "tunnel",	"Tunnel" },
	[IFL_KIND_WIREGUARD] =	{ "wireguard",	"WireGuard" },
};

const char *
ifl_kind_word(enum ifl_kind k)
{
	return (unsigned)k < IFL_KIND_COUNT ? kinds[k].word : NULL;
}

const char *
ifl_kind_label(enum ifl_kind k)
{
	return (unsigned)k < IFL_KIND_COUNT ? kinds[k].label : "Other";
}

/*
 * The netmask as a prefix length ("/24"), or in dotted form when its one
 * bits are not contiguous, and the number of addresses it spans: 2 to the
 * number of zero bits.
 */
static void
fill_mask(uint32_t mask_n, struct ifl_iface *f)
{
	uint32_t mask = ntohl(mask_n);
	int bit, lead = 0, zeros = 0;

	for (bit = 31; bit >= 0 && (mask >> bit) & 1; bit--)
		lead++;
	for (bit = 0; bit < 32; bit++)
		if (((mask >> bit) & 1) == 0)
			zeros++;
	if (lead + zeros == 32)
		snprintf(f->netmask, sizeof(f->netmask), "/%d", lead);
	else {
		struct in_addr a;

		a.s_addr = mask_n;
		inet_ntop(AF_INET, &a, f->netmask, sizeof(f->netmask));
	}
	snprintf(f->netsize_text, sizeof(f->netsize_text), "%llu",
	    (unsigned long long)((uint64_t)1 << zeros));
}

/*
 * Bits per second as "-" (0), "9.6 kbps", "100 Mbps", "1 Gbps",
 * "2.5 Gbps": the largest unit not above the value, one decimal when it
 * is not a whole number.
 */
static void
format_speed(uint64_t bps, char *buf, size_t size)
{
	static const struct {
		uint64_t	 unit;
		const char	*name;
	} u[] = {
		{ 1000000000ULL, "Gbps" },
		{ 1000000ULL, "Mbps" },
		{ 1000ULL, "kbps" },
		{ 1ULL, "bps" },
	};
	uint64_t whole, tenth;
	size_t i;

	if (bps == 0) {
		snprintf(buf, size, "-");
		return;
	}
	for (i = 0; bps < u[i].unit; i++)
		;
	whole = bps / u[i].unit;
	tenth = ((bps % u[i].unit) * 10 + u[i].unit / 2) / u[i].unit;
	if (tenth == 10) {
		whole++;
		tenth = 0;
	}
	if (whole == 1000 && i > 0) {
		whole = 1;
		i--;
	}
	if (tenth == 0)
		snprintf(buf, size, "%llu %s", (unsigned long long)whole,
		    u[i].name);
	else
		snprintf(buf, size, "%llu.%llu %s", (unsigned long long)whole,
		    (unsigned long long)tenth, u[i].name);
}

/*
 * Traffic rates are doubles: a counter difference can be close to 2^64,
 * and times 8 (bits) or times 10^9 / ns (per second) it no longer fits
 * 64 bits. The table shows three figures, well within a double.
 */
struct rate_unit {
	double		 size;
	const char	*name;
};

/* x >= 0 to the nearest whole number, halves up. */
static double
round_half_up(double x)
{
	/* From 2^53 up, every double is a whole number already. */
	if (x >= 9007199254740992.0)
		return x;
	return (double)(uint64_t)(x + 0.5);
}

/*
 * v in the first unit from u[from] in which it rounds to less than 1000:
 * one decimal below 100, a trailing ".0" left out ("9.8", "11"), whole
 * numbers from 100 ("100", "999"). The last unit takes any value. v * 10
 * is divided once, so that a half such as 99.95 rounds up as written.
 */
static void
format_scaled(double v, const struct rate_unit *u, size_t nu, size_t from,
    char *buf, size_t size)
{
	double tenths, whole;
	size_t i;
	int t;

	for (i = from; i < nu; i++) {
		tenths = round_half_up(v * 10 / u[i].size);
		if (tenths < 1000) {
			t = (int)tenths;
			if (t % 10 == 0)
				snprintf(buf, size, "%d%s", t / 10, u[i].name);
			else
				snprintf(buf, size, "%d.%d%s", t / 10, t % 10,
				    u[i].name);
			return;
		}
		whole = round_half_up(v / u[i].size);
		if (whole < 1000 || i == nu - 1) {
			snprintf(buf, size, "%.0f%s", whole, u[i].name);
			return;
		}
	}
}

/* Packets per second: "0" to "9999", then "10k", "12.3k", "1.2M", "3G". */
void
ifl_format_pps(double v, char *buf, size_t size)
{
	static const struct rate_unit u[] = {
		{ 1, "" }, { 1e3, "k" }, { 1e6, "M" }, { 1e9, "G" },
	};
	double whole = round_half_up(v);

	if (whole <= 9999)
		snprintf(buf, size, "%.0f", whole);
	else
		format_scaled(v, u, sizeof(u) / sizeof(u[0]), 1, buf, size);
}

/* Bits per second: "0 bps", "11 kbps", "9.8 Mbps", "1 Gbps". */
void
ifl_format_bps(double v, char *buf, size_t size)
{
	static const struct rate_unit u[] = {
		{ 1, " bps" }, { 1e3, " kbps" }, { 1e6, " Mbps" },
		{ 1e9, " Gbps" },
	};

	format_scaled(v, u, sizeof(u) / sizeof(u[0]), 0, buf, size);
}

/* delta counted over ns nanoseconds, per second, times scale. */
static double
per_second(uint64_t delta, uint64_t ns, double scale)
{
	return (double)delta * scale * 1e9 / (double)ns;
}

static void
rates_unknown(struct ifl_iface *f)
{
	snprintf(f->in_pps, sizeof(f->in_pps), "N/A");
	snprintf(f->out_pps, sizeof(f->out_pps), "N/A");
	snprintf(f->in_rate, sizeof(f->in_rate), "N/A");
	snprintf(f->out_rate, sizeof(f->out_rate), "N/A");
}

/*
 * The traffic of each row between two readings ns nanoseconds apart. The
 * rows were built from now; before is matched by name. A row keeps "N/A"
 * (shown as "-") when its interface is not in before, when either reading
 * has no counters, when any counter went down (the interface was
 * destroyed and made again), when ns is 0, and for a parent added for a
 * child.
 */
void
ifl_rates(struct ifl_list *l, const struct ifl_raw *now, size_t nnow,
    const struct ifl_raw *before, size_t nbefore, uint64_t ns)
{
	const struct ifl_raw *a, *b;
	struct ifl_iface *f;
	size_t i, j;

	for (i = 0; i < l->n; i++) {
		f = l->v[i];
		rates_unknown(f);
		if (ns == 0 || !f->has_raw || f->raw >= nnow)
			continue;
		b = &now[f->raw];
		for (a = NULL, j = 0; j < nbefore && a == NULL; j++)
			if (strcmp(before[j].name, b->name) == 0)
				a = &before[j];
		if (a == NULL || !a->has_counters || !b->has_counters ||
		    b->ipackets < a->ipackets || b->opackets < a->opackets ||
		    b->ibytes < a->ibytes || b->obytes < a->obytes)
			continue;
		ifl_format_pps(per_second(b->ipackets - a->ipackets, ns, 1),
		    f->in_pps, sizeof(f->in_pps));
		ifl_format_pps(per_second(b->opackets - a->opackets, ns, 1),
		    f->out_pps, sizeof(f->out_pps));
		ifl_format_bps(per_second(b->ibytes - a->ibytes, ns, 8),
		    f->in_rate, sizeof(f->in_rate));
		ifl_format_bps(per_second(b->obytes - a->obytes, ns, 8),
		    f->out_rate, sizeof(f->out_rate));
	}
}

/*
 * For -w: the interfaces of the first, full reading (base) that are still
 * in a later reading (now), in base's order, with IFF_UP, link state and
 * counters from now and everything else (kind, parents, address, speed)
 * from base; then the interfaces only in now, as now has them (what
 * getifaddrs gives, without the parents and media that need the first
 * reading's ioctls). Returns 0, or -1 when memory runs out.
 */
int
ifl_refresh(const struct ifl_raw *base, size_t nbase,
    const struct ifl_raw *now, size_t nnow, struct ifl_raw **out,
    size_t *nout)
{
	struct ifl_raw *v;
	size_t i, j, n = 0;

	*out = NULL;
	*nout = 0;
	if ((v = calloc(nbase + nnow ? nbase + nnow : 1, sizeof(*v))) == NULL)
		return -1;
	for (i = 0; i < nbase; i++) {
		for (j = 0; j < nnow; j++)
			if (strcmp(base[i].name, now[j].name) == 0)
				break;
		if (j == nnow)
			continue;
		v[n] = base[i];
		v[n].up = now[j].up;
		v[n].link = now[j].link;
		v[n].has_counters = now[j].has_counters;
		v[n].ipackets = now[j].ipackets;
		v[n].opackets = now[j].opackets;
		v[n].ibytes = now[j].ibytes;
		v[n].obytes = now[j].obytes;
		n++;
	}
	for (j = 0; j < nnow; j++) {
		for (i = 0; i < nbase; i++)
			if (strcmp(base[i].name, now[j].name) == 0)
				break;
		if (i == nbase)
			v[n++] = now[j];
	}
	*out = v;
	*nout = n;
	return 0;
}

static void
fill_row(const struct ifl_raw *r, struct ifl_iface *f)
{
	const unsigned char *m = r->lladdr;

	snprintf(f->name, sizeof(f->name), "%s", r->name);

	snprintf(f->ip, sizeof(f->ip), "N/A");
	snprintf(f->netmask, sizeof(f->netmask), "N/A");
	snprintf(f->netsize_text, sizeof(f->netsize_text), "N/A");
	if (r->has_inet) {
		struct in_addr a;

		a.s_addr = r->inet_addr;
		inet_ntop(AF_INET, &a, f->ip, sizeof(f->ip));
		if (r->has_mask)
			fill_mask(r->inet_mask, f);
	}

	/* Only a 6-byte address is shown; any other length prints "-". */
	if (r->lladdr_len == IFL_ETHER_LEN)
		snprintf(f->mac, sizeof(f->mac),
		    "%02x:%02x:%02x:%02x:%02x:%02x",
		    m[0], m[1], m[2], m[3], m[4], m[5]);
	else
		snprintf(f->mac, sizeof(f->mac), "N/A");
	if (strcmp(f->mac, "00:00:00:00:00:00") == 0)
		snprintf(f->mac, sizeof(f->mac), "-");

	/* A VLAN shows no speed of its own, as in v0.0.0. */
	format_speed(r->kind == IFL_KIND_VLAN ? 0 : r->baudrate, f->speed,
	    sizeof(f->speed));
	/* What the administrator set (IFF_UP), whatever the link does. */
	snprintf(f->admin, sizeof(f->admin), "%s", r->up ? "up" : "down");
	/* What the kernel says of the link: cable, carrier, PPPoE session. */
	switch (r->link) {
	case IFL_LINK_UP:
		snprintf(f->link, sizeof(f->link), "up");
		break;
	case IFL_LINK_DOWN:
		snprintf(f->link, sizeof(f->link), "down");
		break;
	default:
		snprintf(f->link, sizeof(f->link), "N/A");
		break;
	}
	snprintf(f->type, sizeof(f->type), "%s", ifl_kind_label(r->kind));
	rates_unknown(f);
}

static struct ifl_iface *
list_add(struct ifl_list *l)
{
	struct ifl_iface **nv, *f;
	size_t ncap;

	if (l->n == l->cap) {
		ncap = l->cap ? l->cap * 2 : 16;
		if ((nv = realloc(l->v, ncap * sizeof(*nv))) == NULL)
			return NULL;
		l->v = nv;
		l->cap = ncap;
	}
	if ((f = calloc(1, sizeof(*f))) == NULL)
		return NULL;
	l->v[l->n++] = f;
	return f;
}

struct ifl_iface *
ifl_find(const struct ifl_list *l, const char *name)
{
	size_t i;

	for (i = 0; i < l->n; i++)
		if (strcmp(l->v[i]->name, name) == 0)
			return l->v[i];
	return NULL;
}

/*
 * Link a child to its parent, adding the parent if it is not listed.
 * A link that would close a cycle is not made.
 */
static int
link_parent(struct ifl_list *l, struct ifl_iface *child, const char *name)
{
	struct ifl_iface *p, *q;

	if ((p = ifl_find(l, name)) != NULL) {
		for (q = p; q != NULL; q = q->parent)
			if (q == child)
				return 0;
	} else {
		/*
		 * v0.0.0 crashed here: the added row had no strings.
		 * Its text fields are now "N/A", which prints as "-".
		 */
		if ((p = list_add(l)) == NULL)
			return -1;
		snprintf(p->name, sizeof(p->name), "%s", name);
		snprintf(p->mac, sizeof(p->mac), "N/A");
		snprintf(p->ip, sizeof(p->ip), "N/A");
		snprintf(p->netmask, sizeof(p->netmask), "N/A");
		snprintf(p->netsize_text, sizeof(p->netsize_text), "N/A");
		snprintf(p->speed, sizeof(p->speed), "N/A");
		snprintf(p->admin, sizeof(p->admin), "N/A");
		snprintf(p->link, sizeof(p->link), "N/A");
		snprintf(p->type, sizeof(p->type), "N/A");
		rates_unknown(p);
	}
	child->parent = p;
	return 0;
}

/* Length of name without its trailing digits (the unit number). */
static size_t
driver_len(const char *name)
{
	size_t n = strlen(name);

	while (n > 0 && name[n - 1] >= '0' && name[n - 1] <= '9')
		n--;
	return n;
}

/*
 * Interface names in driver order, then unit number: em2 before em10.
 * The driver part compares as text, the unit as a number of any length
 * (no unit sorts first), and the whole name settles ties such as em01
 * and em1. This is a total order.
 */
int
ifl_name_cmp(const char *a, const char *b)
{
	size_t da = driver_len(a), db = driver_len(b), na, nb;
	const char *ua = a + da, *ub = b + db;
	int c;

	if ((c = memcmp(a, b, da < db ? da : db)) != 0)
		return c;
	if (da != db)
		return da < db ? -1 : 1;
	while (ua[0] == '0' && ua[1] != '\0')
		ua++;
	while (ub[0] == '0' && ub[1] != '\0')
		ub++;
	na = strlen(ua);
	nb = strlen(ub);
	if (na != nb)
		return na < nb ? -1 : 1;
	if ((c = strcmp(ua, ub)) != 0)
		return c;
	return strcmp(a, b);
}

static int
compare_names(const void *a, const void *b)
{
	const struct ifl_iface *ia = *(const struct ifl_iface *const *)a;
	const struct ifl_iface *ib = *(const struct ifl_iface *const *)b;

	return ifl_name_cmp(ia->name, ib->name);
}

/* The rows in name order, in a new array. */
static struct ifl_iface **
by_name(struct ifl_iface **v, size_t n)
{
	struct ifl_iface **s;

	if ((s = calloc(n ? n : 1, sizeof(*s))) == NULL)
		return NULL;
	if (n > 0)
		memcpy(s, v, n * sizeof(*s));
	if (n > 1)
		qsort(s, n, sizeof(*s), compare_names);
	return s;
}

int
ifl_build(const struct ifl_raw *raw, size_t nraw, struct ifl_list *l)
{
	struct ifl_iface **order = NULL;
	size_t i, j;

	memset(l, 0, sizeof(*l));
	for (i = 0; i < nraw; i++) {
		struct ifl_iface *f;

		if ((f = list_add(l)) == NULL)
			goto nomem;
		fill_row(&raw[i], f);
		f->has_raw = 1;
		f->raw = i;
	}

	/*
	 * Link parents in name order, so that which link of a cycle is
	 * refused does not depend on the order of the input. Rows added
	 * for missing parents come after nraw and have no raw record.
	 */
	if ((order = by_name(l->v, nraw)) == NULL)
		goto nomem;
	for (j = 0; j < nraw; j++) {
		struct ifl_iface *f = order[j];
		const struct ifl_raw *r = &raw[f->raw];

		if (r->kind == IFL_KIND_VLAN) {
			if (r->vlan_parent[0] != '\0' &&
			    link_parent(l, f, r->vlan_parent) == -1)
				goto nomem;
		} else if (r->kind == IFL_KIND_PPPOE) {
			if (r->pppoe_parent[0] != '\0' &&
			    link_parent(l, f, r->pppoe_parent) == -1)
				goto nomem;
		}
	}
	free(order);
	return 0;

nomem:
	free(order);
	ifl_list_free(l);
	return -1;
}

static int
has_children(struct ifl_iface **s, size_t n, const struct ifl_iface *f)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (s[i]->parent == f)
			return 1;
	return 0;
}

/* Append f's children (each after its own children), then f. */
static void
emit_group(struct ifl_iface **s, size_t n, struct ifl_iface *f,
    struct ifl_iface **out, size_t *pos)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (s[i]->parent == f)
			emit_group(s, n, s[i], out, pos);
	out[(*pos)++] = f;
}

/*
 * Groups first: each row with no parent but with children starts one,
 * in name order. Inside a group, children come before their parent, in
 * name order. Then the rows with neither, in name order. Parent links
 * have no cycles (link_parent), so every row is placed once.
 */
int
ifl_sort(struct ifl_list *l)
{
	struct ifl_iface **s, **out;
	size_t i, pos = 0;

	if (l->n < 2)
		return 0;
	if ((s = by_name(l->v, l->n)) == NULL)
		return -1;
	if ((out = calloc(l->n, sizeof(*out))) == NULL) {
		free(s);
		return -1;
	}
	for (i = 0; i < l->n; i++)
		if (s[i]->parent == NULL && has_children(s, l->n, s[i]))
			emit_group(s, l->n, s[i], out, &pos);
	for (i = 0; i < l->n; i++)
		if (s[i]->parent == NULL && !has_children(s, l->n, s[i]))
			out[pos++] = s[i];
	free(s);
	free(l->v);
	l->v = out;
	l->cap = l->n;
	return 0;
}

static const struct ifl_iface *
top_of(const struct ifl_iface *f)
{
	while (f->parent != NULL)
		f = f->parent;
	return f;
}

/*
 * Keep only the groups of the named interfaces: every row whose top
 * parent is the top parent of a named row. Names not in the list select
 * nothing. With no names, keep everything. The order is kept.
 */
int
ifl_select(struct ifl_list *l, char *const *names, int nnames)
{
	const struct ifl_iface **tops;
	char *keep;
	size_t i, k;
	int m;

	if (nnames <= 0 || l->n == 0)
		return 0;
	if ((tops = calloc((size_t)nnames, sizeof(*tops))) == NULL)
		return -1;
	if ((keep = calloc(l->n, 1)) == NULL) {
		free(tops);
		return -1;
	}
	for (m = 0; m < nnames; m++) {
		const struct ifl_iface *g = ifl_find(l, names[m]);

		tops[m] = g != NULL ? top_of(g) : NULL;
	}
	for (i = 0; i < l->n; i++)
		for (m = 0; m < nnames && !keep[i]; m++)
			keep[i] = top_of(l->v[i]) == tops[m];
	for (i = k = 0; i < l->n; i++) {
		if (keep[i])
			l->v[k++] = l->v[i];
		else
			free(l->v[i]);
	}
	l->n = k;
	free(keep);
	free(tops);
	return 0;
}

void
ifl_list_free(struct ifl_list *l)
{
	size_t i;

	for (i = 0; i < l->n; i++)
		free(l->v[i]);
	free(l->v);
	memset(l, 0, sizeof(*l));
}

void
ifl_raw_free(struct ifl_raw *raw, size_t n)
{
	(void)n;
	free(raw);
}

void
ifl_readings_free(struct ifl_readings *rd)
{
	ifl_raw_free(rd->raw, rd->n);
	ifl_raw_free(rd->before, rd->nbefore);
	memset(rd, 0, sizeof(*rd));
}
