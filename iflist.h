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
 * VLAN or PPPoE parents.
 *
 * The program has three parts:
 *   collect.c  reads the kernel (OpenBSD only) and fills struct ifl_raw;
 *   model.c    turns raw records into display rows and orders them;
 *   render.c   prints the rows as a table.
 * model.c and render.c do no system calls, so tests and fuzzers can feed
 * them records from fixture.c instead of from the kernel.
 */
#ifndef IFLIST_H
#define IFLIST_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define IFLIST_VERSION	"0.10.1"

#define IFL_NAMESIZ	16	/* IFNAMSIZ on OpenBSD and Linux */
#define IFL_SPEEDSIZ	32
#define IFL_RATESIZ	32	/* "18446744073709551616 Gbps" fits */
#define IFL_LLADDR_MAX	16	/* longest link-level address kept */
#define IFL_ETHER_LEN	6

/* What sort of interface it is; the collector decides from the kernel. */
enum ifl_kind {
	IFL_KIND_OTHER = 0,
	IFL_KIND_ETHER,
	IFL_KIND_WIRELESS,
	IFL_KIND_VLAN,		/* answers SIOCGETVLAN: vlan, svlan */
	IFL_KIND_PPPOE,		/* answers PPPOEGETPARMS */
	IFL_KIND_PPP,
	IFL_KIND_LOOP,
	IFL_KIND_PFLOG,
	IFL_KIND_ENC,
	IFL_KIND_PFSYNC,
	IFL_KIND_BRIDGE,
	IFL_KIND_CARP,
	IFL_KIND_TUNNEL,
	IFL_KIND_WIREGUARD,
	IFL_KIND_COUNT
};

/* Link state from if_data; unknown for interfaces that do not say. */
enum ifl_link {
	IFL_LINK_UNKNOWN = 0,
	IFL_LINK_DOWN,
	IFL_LINK_UP
};

/* What the collector read about one interface, before any interpretation. */
struct ifl_raw {
	char		 name[IFL_NAMESIZ];
	enum ifl_kind	 kind;
	size_t		 lladdr_len;	/* 0: no link-level address */
	unsigned char	 lladdr[IFL_LLADDR_MAX];
	int		 has_inet;	/* first IPv4 address found */
	uint32_t	 inet_addr;	/* network byte order */
	int		 has_mask;
	uint32_t	 inet_mask;	/* network byte order */
	int		 up;		/* IFF_UP */
	enum ifl_link	 link;
	uint64_t	 baudrate;	/* bits per second; 0 unknown */
	int		 has_counters;	/* the four counters below are set */
	uint64_t	 ipackets;	/* packets in, since boot or creation */
	uint64_t	 opackets;	/* packets out */
	uint64_t	 ibytes;	/* bytes in */
	uint64_t	 obytes;	/* bytes out */
	char		 vlan_parent[IFL_NAMESIZ];	/* "" when none */
	char		 pppoe_parent[IFL_NAMESIZ];	/* "" when none */
};

/* One row of the table. */
struct ifl_iface {
	char		 name[IFL_NAMESIZ];
	char		 mac[32];	/* "N/A", "-" or xx:xx:xx:xx:xx:xx */
	char		 ip[32];
	char		 netmask[16];	/* "/24" or 255.0.255.0 */
	char		 netsize_text[24];
	char		 speed[IFL_SPEEDSIZ];
	char		 admin[8];	/* "up" or "down": IFF_UP */
	char		 link[8];	/* "up", "down" or "N/A": link state */
	char		 type[16];
	/* Traffic over the interval: "N/A" until ifl_rates sets them. */
	char		 in_pps[IFL_RATESIZ];	/* packets per second */
	char		 out_pps[IFL_RATESIZ];
	char		 in_rate[IFL_RATESIZ];	/* bits per second */
	char		 out_rate[IFL_RATESIZ];
	struct ifl_iface *parent;	/* VLAN or PPPoE parent */
	int		 has_raw;	/* 0: a parent added for a child */
	size_t		 raw;		/* index of its ifl_raw record */
};

struct ifl_list {
	struct ifl_iface **v;
	size_t		  n;
	size_t		  cap;
};

/*
 * One reading of the interfaces, or two with the time between them: the
 * last reading is the table's, and traffic rates compare it with the one
 * before it.
 */
struct ifl_readings {
	struct ifl_raw	*raw;		/* the last reading */
	size_t		 n;
	struct ifl_raw	*before;	/* the reading before it; NULL: none */
	size_t		 nbefore;
	uint64_t	 elapsed_ns;	/* between the two */
	int		 tty;		/* IFL_LOAD_INPLACE: stdout is a terminal */
};

/* collect.c (OpenBSD) */
#define IFL_COLLECT_SYS		-1	/* getifaddrs failed; errno is set */
#define IFL_COLLECT_NOMEM	-2
int	 ifl_collect(struct ifl_raw **, size_t *);
int	 ifl_collect_counters(struct ifl_raw **, size_t *);

/* model.c */
const char *ifl_kind_word(enum ifl_kind);
const char *ifl_kind_label(enum ifl_kind);
int	 ifl_name_cmp(const char *, const char *);
int	 ifl_build(const struct ifl_raw *, size_t, struct ifl_list *);
int	 ifl_sort(struct ifl_list *);
struct ifl_iface *ifl_find(const struct ifl_list *, const char *);
int	 ifl_select(struct ifl_list *, char *const *, int);
void	 ifl_list_free(struct ifl_list *);
void	 ifl_raw_free(struct ifl_raw *, size_t);
void	 ifl_readings_free(struct ifl_readings *);
void	 ifl_format_pps(double, char *, size_t);
void	 ifl_format_bps(double, char *, size_t);
void	 ifl_rates(struct ifl_list *, const struct ifl_raw *, size_t,
	    const struct ifl_raw *, size_t, uint64_t);
int	 ifl_refresh(const struct ifl_raw *, size_t, const struct ifl_raw *,
	    size_t, struct ifl_raw **, size_t *);

/* render.c */
void	 ifl_render_table(FILE *, const struct ifl_list *, int);
size_t	 ifl_render_traffic(FILE *, const struct ifl_list *, int, int,
	    const char *);
/*
 * -w: the rate columns are at least this wide ("99.9 Mbps"), so that each
 * table lines up with the one before.
 */
#define IFL_RATE_STEADY		9

/*
 * cli.c: options, selection, output and exit status, shared by iflist and
 * iflist-fixture. Both return 0, or the exit status after printing their
 * own message.
 *
 * The loader fills the readings. IFL_LOAD_ONE: one full reading.
 * IFL_LOAD_TWO: two full readings, interval seconds apart. IFL_LOAD_WATCH
 * (-w): one full reading; the stepper then gives the next readings, each
 * interval seconds after the one before and with only what getifaddrs
 * has (name, IFF_UP, link state, counters), the time since the one
 * before in nanoseconds, and the local time of the reading as text. It
 * returns IFL_STEP_END when there are no more (a fixture runs out).
 * IFL_LOAD_INPLACE (-u) is IFL_LOAD_WATCH that also says, in tty,
 * whether standard output is a terminal.
 */
#define IFL_EXIT_OK		0
#define IFL_EXIT_ERROR		1	/* system error, out of memory */
#define IFL_EXIT_USAGE		2
#define IFL_EXIT_NOTFOUND	3	/* a named interface does not exist */
#define IFL_INTERVAL_MAX	60	/* -i: whole seconds from 1 */
#define IFL_COUNT_MAX		1000000000	/* -c: tables, from 1 */
#define IFL_LOAD_ONE		0
#define IFL_LOAD_TWO		1
#define IFL_LOAD_WATCH		2
#define IFL_LOAD_INPLACE	3
#define IFL_STEP_END		-1
#define IFL_WHENSIZ		16	/* "23:59:59" fits */
typedef int	 (*ifl_loader)(void *, int, unsigned int, struct ifl_readings *);
typedef int	 (*ifl_stepper)(void *, unsigned int, struct ifl_raw **, size_t *,
		    uint64_t *, char *, size_t);
int	 ifl_main(int, char *[], ifl_loader, ifl_stepper, void *, FILE *,
	    FILE *);

/*
 * fixture.c: readings from text. Each reading after the first follows a
 * "reading" line and carries the time since the one before.
 */
struct ifl_reading {
	struct ifl_raw	*raw;
	size_t		 n;
	uint64_t	 elapsed_ns;	/* since the reading before; first: 0 */
};
struct ifl_fixture {
	struct ifl_reading *v;
	size_t		 n;		/* 1 or more */
	int		 terminal;	/* "terminal": stdout is one, for -u */
};
int	 ifl_fixture_parse(FILE *, struct ifl_fixture *, char *, size_t);
void	 ifl_fixture_free(struct ifl_fixture *);

#endif /* IFLIST_H */
