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
 * fixture.c: read interface records from text, for tests and fuzzing.
 *
 * One keyword per line; "#" starts a comment line. Leading blanks are
 * ignored. "iface" starts a record and the other keywords describe it:
 *
 *	iface NAME
 *	kind WORD			other (default), ether, wireless,
 *					vlan, pppoe, ppp, loop, pflog, enc,
 *					pfsync, bridge, carp, tunnel,
 *					wireguard
 *	up | down			default: down
 *	link up | down | unknown	default: unknown
 *	lladdr xx:xx:... | none		1 to 16 octets; default: none
 *	inet ADDRESS [NETMASK]		dotted quads; default: no address
 *	baudrate N			bits per second; default: 0, unknown
 *	counters IPKTS OPKTS IBYTES OBYTES
 *					packets and bytes in and out, as
 *					if_data counts them; default: none
 *	vlan-parent NAME		what SIOCGETVLAN would return; used
 *					for kind vlan only
 *	pppoe-parent NAME		what PPPOEGETPARMS would return; used
 *					for kind pppoe only
 *
 * Each keyword may appear once per record, and each interface name once
 * per reading, as the kernel lists them.
 *
 * Two more keywords stand on their own, outside any record:
 *
 *	reading [SECONDS]		ends a reading; the records after
 *					it are the next one, read SECONDS
 *					later (above 0, with up to 9
 *					decimals); default: the time that
 *					"elapsed" gives
 *	elapsed SECONDS			the time between two readings when
 *					their "reading" line gives none,
 *					above 0, with up to 9 decimals;
 *					default 1 (once per file)
 *	terminal			standard output is a terminal, for
 *					-u (once per file)
 *
 * The table shows the last reading, and -r compares it with the one
 * before it. -w shows the first reading's interfaces, then rates for each
 * reading after it, as if each came that much later than the one before.
 */
#include <sys/types.h>
#include <sys/socket.h>

#include <arpa/inet.h>
#include <netinet/in.h>

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "iflist.h"

#define SEEN_UPDOWN	0x01
#define SEEN_LLADDR	0x02
#define SEEN_INET	0x04
#define SEEN_SPEED	0x08
#define SEEN_VLAN	0x10
#define SEEN_PPPOE	0x20
#define SEEN_KIND	0x40
#define SEEN_LINK	0x80
#define SEEN_COUNTERS	0x100

static void	fail(char *, size_t, unsigned long, const char *, ...)
		    __attribute__((__format__(__printf__, 4, 5)));

static void
fail(char *err, size_t errsz, unsigned long lineno, const char *fmt, ...)
{
	char msg[256];
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(msg, sizeof(msg), fmt, ap);
	va_end(ap);
	snprintf(err, errsz, "line %lu: %s", lineno, msg);
}

static int
hexval(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/* 1 to IFL_LLADDR_MAX octets of two hex digits, separated by colons. */
static int
parse_lladdr(const char *s, unsigned char out[IFL_LLADDR_MAX], size_t *len)
{
	size_t n = 0;
	int hi, lo;

	for (;;) {
		if (n == IFL_LLADDR_MAX ||
		    (hi = hexval(s[0])) == -1 || (lo = hexval(s[1])) == -1)
			return -1;
		out[n++] = (unsigned char)(hi << 4 | lo);
		s += 2;
		if (*s == '\0')
			break;
		if (*s++ != ':')
			return -1;
	}
	*len = n;
	return 0;
}

/*
 * Exactly n whole numbers from 0 to 2^64 - 1, separated by blanks. A sign
 * is refused: strtoull would turn "-1" into 2^64 - 1.
 */
static int
parse_counts(const char *s, uint64_t *v, int n)
{
	char *end;
	int i;

	for (i = 0; i < n; i++) {
		s += strspn(s, " \t");
		if (*s < '0' || *s > '9')
			return -1;
		errno = 0;
		v[i] = strtoull(s, &end, 10);
		if (errno != 0 || (*end != '\0' && *end != ' ' &&
		    *end != '\t'))
			return -1;
		s = end;
	}
	s += strspn(s, " \t");
	return *s == '\0' ? 0 : -1;
}

/*
 * Seconds with up to 9 decimals ("1", "0.25") as nanoseconds, above 0 and
 * up to 2^64 - 1 ns. Done in integers, so that "0.1" is exactly 10^8 ns.
 */
static int
parse_elapsed(const char *s, uint64_t *ns)
{
	uint64_t sec = 0, frac = 0;
	int digits = 0;

	if (*s < '0' || *s > '9')
		return -1;
	for (; *s >= '0' && *s <= '9'; s++) {
		if (sec > (UINT64_MAX - 9) / 10)
			return -1;
		sec = sec * 10 + (uint64_t)(*s - '0');
	}
	if (*s == '.') {
		s++;
		if (*s < '0' || *s > '9')
			return -1;
		for (; *s >= '0' && *s <= '9'; s++) {
			if (++digits > 9)
				return -1;
			frac = frac * 10 + (uint64_t)(*s - '0');
		}
		for (; digits < 9; digits++)
			frac *= 10;
	}
	if (*s != '\0' || sec > (UINT64_MAX - frac) / 1000000000ULL)
		return -1;
	*ns = sec * 1000000000ULL + frac;
	return *ns == 0 ? -1 : 0;
}

void
ifl_fixture_free(struct ifl_fixture *fx)
{
	size_t i;

	/* v is NULL when its first allocation failed (n is 0 then too). */
	for (i = 0; fx->v != NULL && i < fx->n; i++)
		ifl_raw_free(fx->v[i].raw, fx->v[i].n);
	free(fx->v);
	fx->v = NULL;
	fx->n = 0;
}

int
ifl_fixture_parse(FILE *fp, struct ifl_fixture *fx, char *err,
    size_t errsz)
{
	struct ifl_reading *cur, *nv;
	struct ifl_raw *nraw, *r = NULL;
	size_t cap = 0, vcap = 1, linecap = 0, len, i;
	uint64_t elapsed = 1000000000ULL, ns;
	unsigned long lineno = 0;
	char *line = NULL, *kw, *arg, *sp;
	ssize_t got;
	int seen = 0, seen_elapsed = 0;

	memset(fx, 0, sizeof(*fx));
	snprintf(err, errsz, "no error");
	if ((fx->v = calloc(1, sizeof(*fx->v))) == NULL)
		goto nomem;
	fx->n = 1;
	cur = &fx->v[0];

	while ((got = getline(&line, &linecap, fp)) != -1) {
		lineno++;
		len = (size_t)got;
		if (memchr(line, '\0', len) != NULL) {
			fail(err, errsz, lineno, "NUL byte");
			goto bad;
		}
		while (len > 0 && (line[len - 1] == '\n' ||
		    line[len - 1] == '\r'))
			line[--len] = '\0';
		kw = line + strspn(line, " \t");
		if (*kw == '\0' || *kw == '#')
			continue;

		arg = kw + strcspn(kw, " \t");
		if (*arg != '\0') {
			*arg++ = '\0';
			arg += strspn(arg, " \t");
		}

		if (strcmp(kw, "reading") == 0) {
			/* 0 until the end: the time "elapsed" gives. */
			ns = 0;
			if (*arg != '\0' && parse_elapsed(arg, &ns) == -1) {
				fail(err, errsz, lineno,
				    "reading needs seconds above 0, with up to "
				    "9 decimals");
				goto bad;
			}
			if (fx->n == vcap) {
				vcap *= 2;
				if ((nv = realloc(fx->v, vcap * sizeof(*nv))) ==
				    NULL)
					goto nomem;
				fx->v = nv;
			}
			cur = &fx->v[fx->n++];
			memset(cur, 0, sizeof(*cur));
			cur->elapsed_ns = ns;
			r = NULL;
			cap = 0;
			continue;
		}
		if (strcmp(kw, "terminal") == 0) {
			if (*arg != '\0' || fx->terminal) {
				fail(err, errsz, lineno,
				    "terminal is repeated or has extra text");
				goto bad;
			}
			fx->terminal = 1;
			continue;
		}
		if (strcmp(kw, "elapsed") == 0) {
			if (seen_elapsed) {
				fail(err, errsz, lineno, "elapsed is repeated");
				goto bad;
			}
			seen_elapsed = 1;
			if (parse_elapsed(arg, &elapsed) == -1) {
				fail(err, errsz, lineno,
				    "elapsed needs seconds above 0, with up to "
				    "9 decimals");
				goto bad;
			}
			continue;
		}
		if (strcmp(kw, "iface") == 0) {
			if (*arg == '\0' || strlen(arg) >= IFL_NAMESIZ ||
			    strpbrk(arg, " \t") != NULL) {
				fail(err, errsz, lineno,
				    "iface needs a name of 1 to %d characters",
				    IFL_NAMESIZ - 1);
				goto bad;
			}
			for (i = 0; i < cur->n; i++) {
				if (strcmp(cur->raw[i].name, arg) == 0) {
					fail(err, errsz, lineno,
					    "iface %s is repeated", arg);
					goto bad;
				}
			}
			if (cur->n == cap) {
				cap = cap ? cap * 2 : 16;
				if ((nraw = realloc(cur->raw,
				    cap * sizeof(*nraw))) == NULL)
					goto nomem;
				cur->raw = nraw;
			}
			r = &cur->raw[cur->n++];
			memset(r, 0, sizeof(*r));
			snprintf(r->name, sizeof(r->name), "%s", arg);
			seen = 0;
			continue;
		}
		if (r == NULL) {
			fail(err, errsz, lineno, "%s before the first iface", kw);
			goto bad;
		}

		if (strcmp(kw, "up") == 0 || strcmp(kw, "down") == 0) {
			if (*arg != '\0' || (seen & SEEN_UPDOWN))
				goto badkw;
			seen |= SEEN_UPDOWN;
			r->up = kw[0] == 'u';
		} else if (strcmp(kw, "lladdr") == 0) {
			if (seen & SEEN_LLADDR)
				goto badkw;
			seen |= SEEN_LLADDR;
			if (strcmp(arg, "none") == 0)
				continue;
			if (parse_lladdr(arg, r->lladdr, &r->lladdr_len) ==
			    -1) {
				fail(err, errsz, lineno,
				    "lladdr needs 1 to %d octets (xx:xx:...) "
				    "or none", IFL_LLADDR_MAX);
				goto bad;
			}
		} else if (strcmp(kw, "inet") == 0) {
			struct in_addr a, m;

			if (seen & SEEN_INET)
				goto badkw;
			seen |= SEEN_INET;
			if ((sp = strpbrk(arg, " \t")) != NULL) {
				*sp++ = '\0';
				sp += strspn(sp, " \t");
			}
			if (inet_pton(AF_INET, arg, &a) != 1 ||
			    (sp != NULL && inet_pton(AF_INET, sp, &m) != 1)) {
				fail(err, errsz, lineno,
				    "inet needs ADDRESS [NETMASK] as dotted quads");
				goto bad;
			}
			r->has_inet = 1;
			r->inet_addr = a.s_addr;
			if (sp != NULL) {
				r->has_mask = 1;
				r->inet_mask = m.s_addr;
			}
		} else if (strcmp(kw, "baudrate") == 0) {
			char *end;

			if (seen & SEEN_SPEED)
				goto badkw;
			seen |= SEEN_SPEED;
			errno = 0;
			r->baudrate = strtoull(arg, &end, 10);
			if (arg[0] < '0' || arg[0] > '9' || *end != '\0' ||
			    errno != 0) {
				fail(err, errsz, lineno,
				    "baudrate needs a whole number of bits per second");
				goto bad;
			}
		} else if (strcmp(kw, "counters") == 0) {
			uint64_t v[4];

			if (seen & SEEN_COUNTERS)
				goto badkw;
			seen |= SEEN_COUNTERS;
			if (parse_counts(arg, v, 4) == -1) {
				fail(err, errsz, lineno,
				    "counters needs four whole numbers: "
				    "IPKTS OPKTS IBYTES OBYTES");
				goto bad;
			}
			r->has_counters = 1;
			r->ipackets = v[0];
			r->opackets = v[1];
			r->ibytes = v[2];
			r->obytes = v[3];
		} else if (strcmp(kw, "link") == 0) {
			if (seen & SEEN_LINK)
				goto badkw;
			seen |= SEEN_LINK;
			if (strcmp(arg, "up") == 0)
				r->link = IFL_LINK_UP;
			else if (strcmp(arg, "down") == 0)
				r->link = IFL_LINK_DOWN;
			else if (strcmp(arg, "unknown") == 0)
				r->link = IFL_LINK_UNKNOWN;
			else {
				fail(err, errsz, lineno,
				    "link needs up, down or unknown");
				goto bad;
			}
		} else if (strcmp(kw, "kind") == 0) {
			int k;

			if (seen & SEEN_KIND)
				goto badkw;
			seen |= SEEN_KIND;
			for (k = 0; k < IFL_KIND_COUNT; k++)
				if (strcmp(arg, ifl_kind_word(k)) == 0)
					break;
			if (k == IFL_KIND_COUNT) {
				fail(err, errsz, lineno, "unknown kind \"%s\"",
				    arg);
				goto bad;
			}
			r->kind = k;
		} else if (strcmp(kw, "vlan-parent") == 0 ||
		    strcmp(kw, "pppoe-parent") == 0) {
			int bit = kw[0] == 'v' ? SEEN_VLAN : SEEN_PPPOE;
			char *dst = kw[0] == 'v' ? r->vlan_parent :
			    r->pppoe_parent;

			if (seen & bit)
				goto badkw;
			seen |= bit;
			if (*arg == '\0' || strlen(arg) >= IFL_NAMESIZ ||
			    strpbrk(arg, " \t") != NULL) {
				fail(err, errsz, lineno,
				    "%s needs a name of 1 to %d characters", kw,
				    IFL_NAMESIZ - 1);
				goto bad;
			}
			snprintf(dst, IFL_NAMESIZ, "%s", arg);
		} else {
			fail(err, errsz, lineno, "unknown keyword %s", kw);
			goto bad;
		}
		continue;
badkw:
		fail(err, errsz, lineno, "%s is repeated or has extra text",
		    kw);
		goto bad;
	}
	if (ferror(fp)) {
		fail(err, errsz, lineno, "read error");
		goto bad;
	}
	free(line);
	for (i = 1; i < fx->n; i++)
		if (fx->v[i].elapsed_ns == 0)
			fx->v[i].elapsed_ns = elapsed;
	return 0;

nomem:
	fail(err, errsz, lineno, "out of memory");
bad:
	free(line);
	ifl_fixture_free(fx);
	return -1;
}
