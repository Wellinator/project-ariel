// SPDX-License-Identifier: MIT
/* Project Ariel - has this board a network address? Asked by ariel-system-update, to name a failure, and by the
 * launcher (launcher/update_run.h), before its check at start. */
#ifndef ARIEL_NET_ADDRESS_H
#define ARIEL_NET_ADDRESS_H

#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stddef.h>

/* an interface that is up, not the loopback, with an IPv4 address or an IPv6 one past the link */
static inline bool has_address(void)
{
	struct ifaddrs *all, *i;
	bool yes = false;
	if (getifaddrs(&all))
		return true;                    /* not known: the other name is the less wrong one */
	for (i = all; i && !yes; i = i->ifa_next) {
		if (!i->ifa_addr || !(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK))
			continue;
		yes = i->ifa_addr->sa_family == AF_INET ||
		      (i->ifa_addr->sa_family == AF_INET6 &&
		       !IN6_IS_ADDR_LINKLOCAL(&((struct sockaddr_in6 *)(void *)i->ifa_addr)->sin6_addr));
	}
	freeifaddrs(all);
	return yes;
}

#endif
