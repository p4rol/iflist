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
 * collect.c: read interface data from the kernel (OpenBSD).
 *
 * Everything here is a system call and a copy into struct ifl_raw.
 * What the data means is worked out in model.c.
 */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/socket.h>

#include <net/if.h>
#include <net/if_dl.h>
#include <net/if_media.h>
#include <net/if_pppoe.h>
#include <net/if_types.h>
#include <net/if_vlan_var.h>
#include <netinet/in.h>

#include <ifaddrs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "iflist.h"

static const struct ifmedia_baudrate media_rates[] =
    IFM_BAUDRATE_DESCRIPTIONS;

/*
 * The first link-level record with this name, anywhere in the list: its
 * address, and from the interface's if_data its speed, link state and
 * packet and byte counters.
 * Returns the interface type, or -1 when there is no such record.
 */
static int
collect_link(struct ifaddrs *all, const char *name, struct ifl_raw *r)
{
	struct ifaddrs *ifa;

	for (ifa = all; ifa != NULL; ifa = ifa->ifa_next) {
		struct sockaddr_dl *sdl;
		struct if_data *ifd;
		size_t len;

		if (ifa->ifa_addr == NULL ||
		    ifa->ifa_addr->sa_family != AF_LINK ||
		    strcmp(ifa->ifa_name, name) != 0)
			continue;
		sdl = (struct sockaddr_dl *)ifa->ifa_addr;
		if ((len = sdl->sdl_alen) > IFL_LLADDR_MAX)
			len = IFL_LLADDR_MAX;
		memcpy(r->lladdr, LLADDR(sdl), len);
		r->lladdr_len = len;
		if ((ifd = ifa->ifa_data) == NULL)
			return -1;
		r->baudrate = ifd->ifi_baudrate;
		r->has_counters = 1;
		r->ipackets = ifd->ifi_ipackets;
		r->opackets = ifd->ifi_opackets;
		r->ibytes = ifd->ifi_ibytes;
		r->obytes = ifd->ifi_obytes;
		if (ifd->ifi_link_state == LINK_STATE_DOWN ||
		    ifd->ifi_link_state == LINK_STATE_KALIVE_DOWN)
			r->link = IFL_LINK_DOWN;
		else if (LINK_STATE_IS_UP(ifd->ifi_link_state) &&
		    ifd->ifi_link_state != LINK_STATE_UNKNOWN)
			r->link = IFL_LINK_UP;
		return ifd->ifi_type;
	}
	return -1;
}

/*
 * The first IPv4 address of the interface whose first record is ifa,
 * looking only at the records that follow it with the same name.
 */
static void
collect_inet(struct ifaddrs *ifa, struct ifl_raw *r)
{
	struct ifaddrs *cur;

	for (cur = ifa; cur != NULL && cur->ifa_name != NULL &&
	    strcmp(cur->ifa_name, ifa->ifa_name) == 0; cur = cur->ifa_next) {
		if (cur->ifa_addr != NULL &&
		    cur->ifa_addr->sa_family == AF_INET) {
			struct sockaddr_in *addr =
			    (struct sockaddr_in *)cur->ifa_addr;
			struct sockaddr_in *mask =
			    (struct sockaddr_in *)cur->ifa_netmask;

			r->has_inet = 1;
			r->inet_addr = addr->sin_addr.s_addr;
			if (mask != NULL) {
				r->has_mask = 1;
				r->inet_mask = mask->sin_addr.s_addr;
			}
			return;
		}
	}
}

/*
 * The interface's media from SIOCGIFMEDIA. When the interface has media,
 * its speed is the rate of the active media (0 when none, as with no
 * link); otherwise the if_data speed already in r stands. Returns the
 * current media word, or 0 when there is none.
 */
static uint64_t
collect_media(int fd, struct ifl_raw *r)
{
	struct ifmediareq ifmr;
	uint64_t word;
	size_t i;

	memset(&ifmr, 0, sizeof(ifmr));
	strlcpy(ifmr.ifm_name, r->name, sizeof(ifmr.ifm_name));
	if (ioctl(fd, SIOCGIFMEDIA, &ifmr) == -1)
		return 0;
	word = ifmr.ifm_active & (IFM_NMASK | IFM_TMASK);
	r->baudrate = 0;
	for (i = 0; media_rates[i].ifmb_word != 0; i++) {
		if (media_rates[i].ifmb_word == word) {
			r->baudrate = media_rates[i].ifmb_baudrate;
			break;
		}
	}
	return ifmr.ifm_current;
}

/* SIOCGETVLAN: 0 and the parent ("" when unset) if name is a VLAN. */
static int
collect_vlan_parent(int fd, const char *name, char *parent, size_t size)
{
	struct vlanreq vreq;
	struct ifreq ifr;

	memset(&vreq, 0, sizeof(vreq));
	memset(&ifr, 0, sizeof(ifr));
	strlcpy(ifr.ifr_name, name, sizeof(ifr.ifr_name));
	ifr.ifr_data = (caddr_t)&vreq;
	if (ioctl(fd, SIOCGETVLAN, &ifr) == -1)
		return -1;
	snprintf(parent, size, "%s", vreq.vlr_parent);
	return 0;
}

/* PPPOEGETPARMS: 0 and the parent ("" when unset) if name is PPPoE. */
static int
collect_pppoe_parent(int fd, const char *name, char *parent, size_t size)
{
	struct pppoediscparms pp;

	memset(&pp, 0, sizeof(pp));
	strlcpy(pp.ifname, name, sizeof(pp.ifname));
	if (ioctl(fd, PPPOEGETPARMS, &pp) == -1)
		return -1;
	snprintf(parent, size, "%s", pp.eth_ifname);
	return 0;
}

/* The kind of an interface that is neither a VLAN nor PPPoE. */
static enum ifl_kind
kind_of(int ift, uint64_t media)
{
	switch (ift) {
	case IFT_ETHER:
		if (IFM_TYPE(media) == IFM_IEEE80211)
			return IFL_KIND_WIRELESS;
		return IFL_KIND_ETHER;
	case IFT_IEEE80211:
		return IFL_KIND_WIRELESS;
	case IFT_L2VLAN:
		return IFL_KIND_VLAN;
	case IFT_PPP:
		return IFL_KIND_PPP;
	case IFT_LOOP:
		return IFL_KIND_LOOP;
	case IFT_PFLOG:
		return IFL_KIND_PFLOG;
	case IFT_ENC:
		return IFL_KIND_ENC;
	case IFT_PFSYNC:
		return IFL_KIND_PFSYNC;
	case IFT_BRIDGE:
		return IFL_KIND_BRIDGE;
	case IFT_CARP:
		return IFL_KIND_CARP;
	case IFT_TUNNEL:
	case IFT_GIF:
		return IFL_KIND_TUNNEL;
	case IFT_WIREGUARD:
		return IFL_KIND_WIREGUARD;
	default:
		return IFL_KIND_OTHER;
	}
}

int
ifl_collect(struct ifl_raw **out, size_t *nout)
{
	struct ifaddrs *all, *ifa;
	struct ifl_raw *raw = NULL, *nraw, *r;
	size_t n = 0, cap = 0, i;
	uint64_t media;
	int dup, fd, ift;

	*out = NULL;
	*nout = 0;
	if (getifaddrs(&all) == -1)
		return IFL_COLLECT_SYS;
	if ((fd = socket(AF_INET, SOCK_DGRAM, 0)) == -1) {
		freeifaddrs(all);
		return IFL_COLLECT_SYS;
	}

	for (ifa = all; ifa != NULL; ifa = ifa->ifa_next) {
		if (ifa->ifa_name == NULL)
			continue;
		/* getifaddrs gives one record per address; keep the first. */
		for (dup = 0, i = 0; i < n; i++)
			if (strcmp(raw[i].name, ifa->ifa_name) == 0)
				dup = 1;
		if (dup)
			continue;

		if (n == cap) {
			cap = cap ? cap * 2 : 16;
			if ((nraw = reallocarray(raw, cap, sizeof(*raw))) ==
			    NULL)
				goto nomem;
			raw = nraw;
		}
		r = &raw[n++];
		memset(r, 0, sizeof(*r));
		snprintf(r->name, sizeof(r->name), "%s", ifa->ifa_name);
		r->up = (ifa->ifa_flags & IFF_UP) != 0;
		collect_inet(ifa, r);
		ift = collect_link(all, r->name, r);
		media = collect_media(fd, r);
		if (collect_vlan_parent(fd, r->name, r->vlan_parent,
		    sizeof(r->vlan_parent)) == 0)
			r->kind = IFL_KIND_VLAN;
		else if (collect_pppoe_parent(fd, r->name, r->pppoe_parent,
		    sizeof(r->pppoe_parent)) == 0)
			r->kind = IFL_KIND_PPPOE;
		else
			r->kind = kind_of(ift, media);
	}
	close(fd);
	freeifaddrs(all);
	*out = raw;
	*nout = n;
	return 0;

nomem:
	close(fd);
	freeifaddrs(all);
	ifl_raw_free(raw, n);
	return IFL_COLLECT_NOMEM;
}

/*
 * A reading for -w after the first: getifaddrs only, which works under
 * pledge("stdio route"), and no ioctl. Each interface's link-level record
 * gives its name, IFF_UP, link state, counters, the speed it reports and
 * its interface type, for the kind. Without the ioctls there are no
 * parents and no media: a VLAN is a VLAN without its parent, PPPoE is
 * PPP, and a wireless card that the kernel types as Ethernet is
 * Ethernet. ifl_refresh keeps the first reading's facts for the
 * interfaces that were in it.
 */
int
ifl_collect_counters(struct ifl_raw **out, size_t *nout)
{
	struct ifaddrs *all, *ifa;
	struct ifl_raw *raw = NULL, *nraw, *r;
	size_t n = 0, cap = 0;

	*out = NULL;
	*nout = 0;
	if (getifaddrs(&all) == -1)
		return IFL_COLLECT_SYS;
	for (ifa = all; ifa != NULL; ifa = ifa->ifa_next) {
		if (ifa->ifa_name == NULL || ifa->ifa_addr == NULL ||
		    ifa->ifa_addr->sa_family != AF_LINK)
			continue;
		if (n == cap) {
			cap = cap ? cap * 2 : 16;
			if ((nraw = reallocarray(raw, cap, sizeof(*raw))) ==
			    NULL) {
				freeifaddrs(all);
				ifl_raw_free(raw, n);
				return IFL_COLLECT_NOMEM;
			}
			raw = nraw;
		}
		r = &raw[n++];
		memset(r, 0, sizeof(*r));
		snprintf(r->name, sizeof(r->name), "%s", ifa->ifa_name);
		r->up = (ifa->ifa_flags & IFF_UP) != 0;
		r->kind = kind_of(collect_link(ifa, r->name, r), 0);
	}
	freeifaddrs(all);
	*out = raw;
	*nout = n;
	return 0;
}
