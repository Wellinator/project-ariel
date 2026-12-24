// SPDX-License-Identifier: MIT
/*
 * Project Ariel - libSceNet, the PS5's network library (research/libSceNet-spec.md). Functions are
 * added as the title reaches them. The network is real and only PSN is refused (the author's
 * decision, 2026-11-10, docs/DECISIONS.md).
 *
 * A memory pool is a numbered region the library's later calls draw from (AnyPS5 6c1efc7
 * core/libs/prx/libSceNet/Export.cpp:1110-1125, level 3): ids count up from 1 and are not reused,
 * the size is kept. Ariel's network calls take their memory from the host, so the pool is only
 * its number and size.
 */
#define _GNU_SOURCE             /* EAI_NODATA (netdb.h) */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "process.h"

#define NET_ERROR_BASE ((int)0x80410100)   /* AnyPS5 Export.cpp:135: the error is base | errno */
#define NET_EBADF      9                   /* FreeBSD errno, AnyPS5 Export.cpp:106 */
#define NET_EINVAL     22                  /* FreeBSD errno, AnyPS5 Export.cpp:110 */
#define NET_MAX_POOLS  64                  /* live pools at once: Ariel's table, not the console's */
#define NET_POOL_IN_USE 4                  /* a new pool's use on a PS5 (AnyPS5's note, below) */

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_next_pool = 1;                /* AnyPS5 Export.cpp:415; ids count up, not reused */
/* the live pools, each with its id (AnyPS5 keeps them in a map by id); size 0 = a free slot (a
 * pool's size is above 0) */
static struct { int id, size; } g_pool[NET_MAX_POOLS];

/* the slot of live pool id, or -1 (the lock held) */
static int pool_slot(int id)
{
	for (int i = 0; i < NET_MAX_POOLS; i++)
		if (g_pool[i].size && g_pool[i].id == id)
			return i;
	return -1;
}

/* the error answer: the library's errno cell and libkernel's errno set, base | errno returned
 * (AnyPS5 Export.cpp:441-449, both cells written) */
static int net_fail(int err)
{
	ariel_thread()->errno_bsd = err;
	ariel_thread()->errno_net = err;
	return NET_ERROR_BASE | err;
}

/* ---- sockets (sdk/PROPOSAL-net.md 1A) ----
 * A libSceNet socket is the kernel's: libkernel exports __sys_socketex(name, family, type,
 * protocol), sceNetSocket's argument list (AnyPS5 libkernel/include/Api.hpp:618, level 3), so the
 * socket is a descriptor of the title's one table and libkernel's calls work on it, and the other
 * way round (AnyPS5's note docs/dev/debt/libSceNet.md:86, :92). Each call is libkernel's
 * (kernel_socket.c: FreeBSD values translated, the board's network since step 2) with the
 * failure turned into base | errno. */
int ariel_socket(int family, int type, int protocol);
int ariel_connect(int d, const void *addr, uint32_t len);
int64_t ariel_send(int d, const void *buf, size_t n, int flags);
int64_t ariel_recv(int d, void *buf, size_t n, int flags);
int ariel_setsockopt(int d, int level, int name, const void *val, uint32_t len);
int ariel_close(int d);

#define NET_AF_UNIX          1     /* FreeBSD sys/sys/socket.h */
#define NET_AF_INET          2
#define NET_AF_INET6         28
#define NET_SOCK_STREAM      1
#define NET_SOCK_DGRAM       2
#define NET_SOCK_RAW         3
#define NET_EAFNOSUPPORT     47
#define NET_EPROTONOSUPPORT  43

/* libkernel's answer (-1 with errno) as the library's */
static int64_t net_kernel(int64_t r)
{
	if (r >= 0)
		return r;
	return net_fail(ariel_thread()->errno_bsd);
}

/* int *sceNetErrnoLoc(void): this thread's errno cell of the library (AnyPS5 Export.cpp:880) */
int *sceNetErrnoLoc(void)
{
	return &ariel_thread()->errno_net;
}

/* int sceNetSocket(const char *name, int family, int type, int protocol): AF_INET and AF_INET6
 * only (another family EAFNOSUPPORT), a stream, datagram or raw type (another EPROTONOSUPPORT):
 * AnyPS5 Export.cpp:1127-1133. What the console's socketex does with AF_UNIX or the type's
 * CLOEXEC / NONBLOCK bits is not known: they stop the run (a raw socket stops in libkernel's). The
 * name is the console's label for the socket (sceNetGetSockInfo); Ariel only logs it. */
int sceNetSocket(const char *name, int family, int type, int protocol)
{
	ARIEL_CALL("\"%s\", %d, %#x, %d", name ? name : "(null)", family, type, protocol);
	if (family == NET_AF_UNIX)
		ariel_stop("sceNetSocket: an AF_UNIX socket (not seen in a title yet; the console's answer "
			   "is not known)\n");
	if (family != NET_AF_INET && family != NET_AF_INET6)
		return net_fail(NET_EAFNOSUPPORT);
	if (type & ~0xff) {
		char why[160];
		snprintf(why, sizeof why, "sceNetSocket: type %#x with flag bits (not seen in a title yet; the "
			 "console's answer is not known)\n", type);
		ariel_stop(why);
	}
	if (type != NET_SOCK_STREAM && type != NET_SOCK_DGRAM && type != NET_SOCK_RAW)
		return net_fail(NET_EPROTONOSUPPORT);
	int d = (int)net_kernel(ariel_socket(family, type, protocol));
	if (d >= 0)
		printf("[net] socket %d \"%s\": family %d, type %d\n", d, name ? name : "", family, type);
	return d;
}

/* int sceNetSocketClose(int s): a descriptor that is not a socket (or not open) answers EBADF
 * (AnyPS5 Export.cpp:1166-1176: a socket made by socket() is closed too, a file is not) */
int sceNetSocketClose(int s)
{
	ARIEL_CALL("%d", s);
	struct stat st;
	if (s < 0 || fstat(s, &st) || !S_ISSOCK(st.st_mode))
		return net_fail(NET_EBADF);
	return (int)net_kernel(ariel_close(s));
}

/* ---- the connect timeout (SOL_SOCKET 0x1109) ----
 * The library's own option, an int of microseconds: shadPS4's name ORBIS_NET_SO_CONNECTTIMEO
 * (src/core/libraries/net/net_types.h); its behaviour is AnyPS5 2f9ad54's note
 * docs/dev/debt/libSceNet.md:89 (level 4: a PS5 payload process, firmware 13.60): the longest a
 * blocking stream connect may wait, 0 = no limit, a negative value EINVAL. Out of time, connect is
 * EAGAIN (0x80410123) and SO_ERROR stays 0; connecting the same socket again fails immediately,
 * EADDRINUSE (0x80410130). A connect after that is not measured: it stops the run. Per
 * socket, kept by the library (the kernel has no such option); a socket is known by its descriptor
 * and inode, so a reused descriptor starts clean, whichever library closed and made it. */
#define NET_SO_SCE_CONNTIMEO 0x1109
#define NET_EAGAIN           35    /* FreeBSD errno; AnyPS5 Export.cpp:114 */
#define NET_ENOTSOCK         38    /* FreeBSD errno; AnyPS5 Export.cpp:117 */
#define NET_EADDRINUSE       48    /* FreeBSD errno; AnyPS5 Export.cpp:122 */
#define NET_SOCKS            4096  /* Ariel's table, by descriptor */

static struct {
	dev_t dev;
	ino_t ino;
	int us;           /* 0 = no limit */
	int expired;      /* 1 = the last connect ran out of time, 2 = and the next one answered */
} g_conn[NET_SOCKS];

/* the socket's row, or NULL when s is past the table; *err a FreeBSD errno (EBADF, ENOTSOCK) */
static int conn_row(int s, int *err)
{
	struct stat st;
	if (s < 0 || fstat(s, &st)) {
		*err = NET_EBADF;
		return -1;
	}
	if (!S_ISSOCK(st.st_mode)) {
		*err = NET_ENOTSOCK;
		return -1;
	}
	*err = 0;
	if (s >= NET_SOCKS)
		return -1;
	if (g_conn[s].dev != st.st_dev || g_conn[s].ino != st.st_ino) {
		g_conn[s].dev = st.st_dev, g_conn[s].ino = st.st_ino;
		g_conn[s].us = 0, g_conn[s].expired = 0;
	}
	return s;
}

int ariel_connect_within(int d, const void *addr, uint32_t len, int us);

/* int sceNetConnect(int s, const SceNetSockaddr *addr, uint32_t addrlen) */
int sceNetConnect(int s, const void *addr, uint32_t addrlen)
{
	ARIEL_CALL("%d, %p, %u", s, addr, addrlen);
	int err;
	pthread_mutex_lock(&g_lock);
	int row = conn_row(s, &err);
	int us = row >= 0 ? g_conn[row].us : 0, expired = row >= 0 ? g_conn[row].expired : 0;
	if (expired == 1)
		g_conn[row].expired = 2;
	pthread_mutex_unlock(&g_lock);
	if (expired == 1)
		return net_fail(NET_EADDRINUSE);
	if (expired)
		ariel_stop("sceNetConnect: a second connect after one that ran out of its 0x1109 time (the "
			   "console's answer is not measured)\n");
	int r = ariel_connect_within(s, addr, addrlen, us);
	if (r == 1) {
		printf("[net] connect on socket %d: the 0x1109 time (%d us) ran out\n", s, us);
		pthread_mutex_lock(&g_lock);
		if (conn_row(s, &err) == row)
			g_conn[row].expired = 1;
		pthread_mutex_unlock(&g_lock);
		return net_fail(NET_EAGAIN);
	}
	return (int)net_kernel(r);
}

/* int64_t sceNetSend(int s, const void *buf, size_t len, int flags): the flags pass to libkernel's
 * send (firmware 13.42's libSceNet refuses no flag itself, AnyPS5's note :96) */
int64_t sceNetSend(int s, const void *buf, size_t len, int flags)
{
	ARIEL_CALL_HOT("%d, %p, %#zx, %#x", s, buf, len, flags);
	return net_kernel(ariel_send(s, buf, len, flags));
}

/* int64_t sceNetRecv(int s, void *buf, size_t len, int flags) */
int64_t sceNetRecv(int s, void *buf, size_t len, int flags)
{
	ARIEL_CALL_HOT("%d, %p, %#zx, %#x", s, buf, len, flags);
	return net_kernel(ariel_recv(s, buf, len, flags));
}

/* int sceNetSetsockopt(int s, int level, int optname, const void *optval, uint32_t optlen):
 * libkernel's option table (an option no title has shown stops there, naming it), except the
 * library's own three timeouts: 0x1109, the connect timeout, kept by the library (above, at
 * sceNetConnect), and SOL_SOCKET 0x1105 and 0x1106 are the send and receive timeouts
 * (libkernel's SO_SNDTIMEO 0x1005, SO_RCVTIMEO 0x1006) given as an int of microseconds instead of
 * a struct timeval: AnyPS5 Export.cpp:190-191, 604-608 (timeout_option), 1793-1814, its note
 * docs/dev/debt/libSceNet.md:72 and its guest test GuestSceNet.cpp:1070-1085, :1250-1252 (level
 * 3; libkernel's setsockopt takes a 4-byte value for 0x1006 as EINVAL, GuestSceNet.cpp:1244).
 * A null value or one shorter than an int EINVAL, a negative one EINVAL, 0 = no timeout (the
 * same as a zero timeval; AnyPS5 Export.cpp:1794-1795, 1810-1811). */
#define NET_SOL_SOCKET       0xffff
#define NET_SO_SNDTIMEO      0x1005    /* FreeBSD sys/sys/socket.h:147 */
#define NET_SO_RCVTIMEO      0x1006    /* :148 */
#define NET_SO_SCE_SNDTIMEO  0x1105    /* AnyPS5 Export.cpp:190 */
#define NET_SO_SCE_RCVTIMEO  0x1106    /* :191 */

int sceNetSetsockopt(int s, int level, int optname, const void *optval, uint32_t optlen)
{
	ARIEL_CALL("%d, %#x, %#x, %p, %u", s, level, optname, optval, optlen);
	if (level == NET_SOL_SOCKET &&
	    (optname == NET_SO_SCE_SNDTIMEO || optname == NET_SO_SCE_RCVTIMEO)) {
		if (!optval || optlen < sizeof(int))
			return net_fail(NET_EINVAL);
		int us;
		memcpy(&us, optval, sizeof us);
		if (us < 0)
			return net_fail(NET_EINVAL);
		int64_t tv[2] = { us / 1000000, us % 1000000 };   /* FreeBSD's amd64 timeval */
		int kname = optname == NET_SO_SCE_SNDTIMEO ? NET_SO_SNDTIMEO : NET_SO_RCVTIMEO;
		return (int)net_kernel(ariel_setsockopt(s, level, kname, tv, sizeof tv));
	}
	if (level == NET_SOL_SOCKET && optname == NET_SO_SCE_CONNTIMEO) {   /* the connect timeout, above */
		if (!optval || optlen < sizeof(int))
			return net_fail(NET_EINVAL);
		int us, err;
		memcpy(&us, optval, sizeof us);
		if (us < 0)
			return net_fail(NET_EINVAL);
		pthread_mutex_lock(&g_lock);
		int row = conn_row(s, &err);
		if (row >= 0)
			g_conn[row].us = us;
		pthread_mutex_unlock(&g_lock);
		if (err)
			return net_fail(err);
		if (row < 0) {
			char why[160];
			snprintf(why, sizeof why, "sceNetSetsockopt: 0x1109 on descriptor %d, past Ariel's table "
				 "of %d\n", s, NET_SOCKS);
			ariel_stop(why);
		}
		return 0;
	}
	return (int)net_kernel(ariel_setsockopt(s, level, optname, optval, optlen));
}

/* ---- the rest of the socket calls (research/libSceNet-spec/class-b-steps-1-3.md, "Class B, step 1") ----
 * libkernel's call as above (1A), after the checks AnyPS5's libSceNet makes before it where they
 * differ from the kernel's (AnyPS5 5e58891 core/libs/prx/libSceNet/Export.cpp, level 3): a null
 * address or length the library refuses with EINVAL where FreeBSD's kernel answers EFAULT. */
int ariel_bind(int d, const void *addr, uint32_t len);
int ariel_listen(int d, int backlog);
int ariel_accept(int d, void *addr, uint32_t *len);
int ariel_getsockname(int d, void *addr, uint32_t *len);
int ariel_getsockopt(int d, int level, int name, void *val, uint32_t *len);
int64_t ariel_sendto(int d, const void *buf, size_t n, int flags, const void *addr, uint32_t len);
int64_t ariel_recvfrom(int d, void *buf, size_t n, int flags, void *addr, uint32_t *len);

/* int sceNetBind(int s, const SceNetSockaddr *addr, uint32_t addrlen) (AnyPS5 Export.cpp:1343-1365:
 * a bound socket EINVAL, as the kernel's) */
int sceNetBind(int s, const void *addr, uint32_t addrlen)
{
	ARIEL_CALL("%d, %p, %u", s, addr, addrlen);
	return (int)net_kernel(ariel_bind(s, addr, addrlen));
}

/* int sceNetListen(int s, int backlog) (:1367-1396: a datagram socket EOPNOTSUPP, the kernel's) */
int sceNetListen(int s, int backlog)
{
	ARIEL_CALL("%d, %d", s, backlog);
	return (int)net_kernel(ariel_listen(s, backlog));
}

/* int sceNetAccept(int s, SceNetSockaddr *addr, uint32_t *addrlen): an address without a length
 * EINVAL before the wait (:1407) */
int sceNetAccept(int s, void *addr, uint32_t *addrlen)
{
	ARIEL_CALL("%d, %p, %p", s, addr, (void *)addrlen);
	if (addr && !addrlen)
		return net_fail(NET_EINVAL);
	int c = (int)net_kernel(ariel_accept(s, addr, addrlen));
	if (c >= 0)
		printf("[net] socket %d accepted on %d\n", c, s);
	return c;
}

/* int sceNetShutdown(int s, int how): how is checked first, EINVAL outside 0..2 (SHUT_RD, SHUT_WR,
 * SHUT_RDWR); then s, EBADF when it is not an open socket's descriptor (AnyPS5 knows only
 * its own sockets, as sceNetSocketClose above); else libkernel's shutdown (kernel_socket.c: the
 * read side shut wakes its waiters), its failure as base | errno. AnyPS5 5e58891
 * Export.cpp:1877-1900 (6c1efc7 :1703-1726) and its tests GuestNetSocketState.cpp:37-38 (how -1
 * and 3 errno 22, a closed socket 9), GuestNetKernelForwards.cpp:188 (level 3). Title E's
 * libfmod.prx imports it. */
int ariel_shutdown(int d, int how);

int sceNetShutdown(int s, int how)
{
	ARIEL_CALL("%d, %d", s, how);
	if (how < 0 || how > 2)
		return net_fail(NET_EINVAL);
	struct stat st;
	if (s < 0 || fstat(s, &st) || !S_ISSOCK(st.st_mode))
		return net_fail(NET_EBADF);
	return (int)net_kernel(ariel_shutdown(s, how));
}

/* int sceNetGetsockname(int s, SceNetSockaddr *addr, uint32_t *addrlen): either pointer null
 * EINVAL (:2206) */
int sceNetGetsockname(int s, void *addr, uint32_t *addrlen)
{
	ARIEL_CALL("%d, %p, %p", s, addr, (void *)addrlen);
	if (!addr || !addrlen)
		return net_fail(NET_EINVAL);
	return (int)net_kernel(ariel_getsockname(s, addr, addrlen));
}

/* int64_t sceNetSendto(int s, const void *buf, size_t len, int flags, const SceNetSockaddr *to,
 * uint32_t tolen): no data with a length, or a length without an address, EINVAL (:1721, :1736);
 * the flags pass as sceNetSend's */
int64_t sceNetSendto(int s, const void *buf, size_t len, int flags, const void *to, uint32_t tolen)
{
	ARIEL_CALL_HOT("%d, %p, %#zx, %#x, %p, %u", s, buf, len, flags, to, tolen);
	if ((!buf && len) || (!to && tolen))
		return net_fail(NET_EINVAL);
	return net_kernel(ariel_sendto(s, buf, len, flags, to, tolen));
}

/* int64_t sceNetRecvfrom(int s, void *buf, size_t len, int flags, SceNetSockaddr *from,
 * uint32_t *fromlen): no buffer with a length, or an address without a length, EINVAL (:1651,
 * :1653) */
int64_t sceNetRecvfrom(int s, void *buf, size_t len, int flags, void *from, uint32_t *fromlen)
{
	ARIEL_CALL_HOT("%d, %p, %#zx, %#x, %p, %p", s, buf, len, flags, from, (void *)fromlen);
	if ((!buf && len) || (from && !fromlen))
		return net_fail(NET_EINVAL);
	return net_kernel(ariel_recvfrom(s, buf, len, flags, from, fromlen));
}

/* int sceNetGetsockopt(int s, int level, int optname, void *optval, uint32_t *optlen): a null
 * value or length EINVAL (:2044); the library's three own options read back as the int of
 * microseconds they were given in (:2134-2153, timeout_option :677-681): 0x1105 / 0x1106 from
 * libkernel's SO_SNDTIMEO / SO_RCVTIMEO timeval, 0x1109 the library's connect timeout; a length
 * below an int EINVAL, the value cut to the caller's length (FreeBSD sooptcopyout). Everything
 * else is libkernel's table (an option no title has shown stops there, naming it). */
int sceNetGetsockopt(int s, int level, int optname, void *optval, uint32_t *optlen)
{
	ARIEL_CALL("%d, %#x, %#x, %p, %p", s, level, optname, optval, (void *)optlen);
	if (!optval || !optlen)
		return net_fail(NET_EINVAL);
	if (level != NET_SOL_SOCKET || (optname != NET_SO_SCE_SNDTIMEO && optname != NET_SO_SCE_RCVTIMEO &&
					  optname != NET_SO_SCE_CONNTIMEO))
		return (int)net_kernel(ariel_getsockopt(s, level, optname, optval, optlen));
	if (*optlen < sizeof(int))
		return net_fail(NET_EINVAL);
	int us = 0;
	if (optname == NET_SO_SCE_CONNTIMEO) {
		int err;
		pthread_mutex_lock(&g_lock);
		int row = conn_row(s, &err);
		if (row >= 0)
			us = g_conn[row].us;
		pthread_mutex_unlock(&g_lock);
		if (err)
			return net_fail(err);
	} else {
		int64_t tv[2] = { 0, 0 };
		uint32_t tl = sizeof tv;
		int kname = optname == NET_SO_SCE_SNDTIMEO ? NET_SO_SNDTIMEO : NET_SO_RCVTIMEO;
		int k = (int)net_kernel(ariel_getsockopt(s, level, kname, tv, &tl));
		if (k < 0)
			return k;
		int64_t v = tv[0] * 1000000 + tv[1];
		us = v > 0x7fffffff ? 0x7fffffff : (int)v;
	}
	memcpy(optval, &us, sizeof us);
	*optlen = sizeof us;
	return 0;
}

/* ---- address text (research/clean-room/lot5.md section 2) ----
 * The address families are the console's numbers (IPv6 is 28); reading and writing the text itself is
 * the host's inet_pton(3) / inet_ntop(3). Known deviation: the text written is not FreeBSD's for every
 * address. For ::0.0.1.2 glibc writes "::102", FreeBSD's source the dotted form.
 *
 * NET_TEXT_MUTATION (test builds only, system/Makefile): 0 in every real build. Each value breaks one
 * rule and system/test_net.c must fail in the check that names it: 1 VT and FF do not end a text,
 * 2 leading white space skipped, 3 a text that is no address sets errno, 4 one byte too few asked of
 * the output's size. */
#ifndef NET_TEXT_MUTATION
#define NET_TEXT_MUTATION 0
#endif
#define NET_ENOSPC 28                      /* FreeBSD sys/errno.h */
#if NET_TEXT_MUTATION == 1
#define NET_TEXT_ENDS " \t\n\r"
#else
#define NET_TEXT_ENDS " \t\n\v\f\r"
#endif


/* int sceNetInetPton(int af, const char *src, void *dst): 1 converted, 0 not an address (dst and the
 * errno cells as they were), or an error.
 * Measured on a PS5 13.60 and a PS4 10.71 (a third party's report, rank 4): dotted text ends at the
 * first white space byte, whatever follows it, and white space in front is no address; the dotted tail
 * of an IPv6 text ends the same way, hexadecimal IPv6 text does not (PS5). A null dst with IPv4 text
 * only answers; an IPv6 conversion into one crashed the process, so it stops the run here. A null src
 * EINVAL (one emulator's answer, rank 6), another family EAFNOSUPPORT. */
int sceNetInetPton(int af, const char *src, void *dst)
{
	ARIEL_CALL("%d, \"%s\", %p", af, src ? src : "(null)", dst);
	if (!src)
		return net_fail(NET_EINVAL);
	if (af != NET_AF_INET && af != NET_AF_INET6)
		return net_fail(NET_EAFNOSUPPORT);
	if (NET_TEXT_MUTATION == 2)
		src += strspn(src, NET_TEXT_ENDS);

	/* the part before the white space, terminated for the host; no address is longer than the buffer */
	char text[INET6_ADDRSTRLEN];
	size_t len = strcspn(src, NET_TEXT_ENDS);
	int dotted = memchr(src, '.', len) != NULL;
	uint8_t addr[sizeof(struct in6_addr)];
	int found = 0;
	if (len < sizeof text && (dotted || !src[len])) {
		memcpy(text, src, len);
		text[len] = 0;
		found = inet_pton(af == NET_AF_INET ? AF_INET : AF_INET6, text, addr) == 1;
	}
	if (!found) {
		if (NET_TEXT_MUTATION == 3)
			net_fail(NET_EINVAL);
		return 0;
	}
	if (dst)
		memcpy(dst, addr, af == NET_AF_INET ? sizeof(struct in_addr) : sizeof addr);
	else if (af == NET_AF_INET6)
		ariel_stop("sceNetInetPton: an IPv6 address into a null destination (the PS5's call crashes)\n");
	return 1;
}

/* const char *sceNetInetNtop(int af, const void *src, char *dst, uint32_t size): dst, or null with the
 * errno cells set: a null src or dst EINVAL (rank 6), another family EAFNOSUPPORT, a size below the
 * text and its terminator ENOSPC with dst untouched (FreeBSD lib/libc/inet/inet_ntop.c). */
const char *sceNetInetNtop(int af, const void *src, char *dst, uint32_t size)
{
	ARIEL_CALL("%d, %p, %p, %u", af, src, (void *)dst, size);
	int err = 0;
	char text[INET6_ADDRSTRLEN] = "";
	if (!src || !dst)
		err = NET_EINVAL;
	else if (af != NET_AF_INET && af != NET_AF_INET6)
		err = NET_EAFNOSUPPORT;
	else if (!inet_ntop(af == NET_AF_INET ? AF_INET : AF_INET6, src, text, sizeof text))
		ariel_stop("sceNetInetNtop: the host's inet_ntop refused a full-size buffer\n");
	else if (strlen(text) + (NET_TEXT_MUTATION != 4) > size)
		err = NET_ENOSPC;
	if (err) {
		net_fail(err);
		return NULL;
	}
	return strcpy(dst, text);
}

/* Byte order (research/libSceNet-spec/class-b-steps-4-6.md "Class B, step 6"): the console is little-endian x86-64,
 * network order is big-endian, so each call swaps the bytes of its argument and touches nothing
 * else (no errno). AnyPS5 Export.cpp:2795-2801 and its test GuestSceNet.cpp:590-606, shadPS4
 * 811bfcd src/core/libraries/net/net.cpp:1752-1762, 1900-1910 (level 3). The NIDs are the hashes
 * of these names (tools/ps5scan nid()).
 * The 16-bit pair is uint16_t on the console. The x86-64 psABI leaves the upper bits of a 16-bit
 * argument and of a 16-bit answer unspecified, so these read only the low 16 bits of the register
 * and answer them zero-extended: right for a caller that relies on either side extending. */
uint32_t sceNetHtonl(uint32_t host32)
{
	ARIEL_CALL_HOT("%#x", host32);
	return __builtin_bswap32(host32);
}

uint32_t sceNetHtons(uint32_t host16)
{
	ARIEL_CALL_HOT("%#x", host16 & 0xffffu);
	return __builtin_bswap16((uint16_t)host16);
}

uint32_t sceNetNtohl(uint32_t net32)
{
	ARIEL_CALL_HOT("%#x", net32);
	return __builtin_bswap32(net32);
}

uint32_t sceNetNtohs(uint32_t net16)
{
	ARIEL_CALL_HOT("%#x", net16 & 0xffffu);
	return __builtin_bswap16((uint16_t)net16);
}

/* ---- title E's lot (research/libSceNet-spec/title-e.md) ----
 * int sceNetEtherNtostr(const SceNetEtherAddr *n, char *str, size_t len): the six bytes of the
 * address (AnyPS5 SceTypes.hpp:1417, uint8_t data[6]) as "xx:xx:xx:xx:xx:xx", two lower-case
 * hexadecimal digits each, 17 characters and the terminator; a null address or text, or a length
 * under 18, EINVAL with nothing written; else 0 and the errno cells untouched (AnyPS5 5e58891
 * Export.cpp:2878-2889, 6c1efc7 :2640-2646, level 3). The text is 18 bytes whatever len is. */
int sceNetEtherNtostr(const void *n, char *str, size_t len)
{
	ARIEL_CALL("%p, %p, %zu", n, (void *)str, len);
	if (!n || !str || len < 18)
		return net_fail(NET_EINVAL);
	static const char hex[] = "0123456789abcdef";
	const uint8_t *a = n;
	for (int i = 0; i < 6; i++) {
		str[i * 3] = hex[a[i] >> 4];
		str[i * 3 + 1] = hex[a[i] & 15];
		str[i * 3 + 2] = i < 5 ? ':' : 0;
	}
	return 0;
}

/* The library's two IPv6 address constants, data objects a title links to (a data import binds to
 * the object's address, nid_table.c "data objects"). struct in6_addr is the 128-bit address, 16
 * bytes in network order (RFC 4291 section 2; the host's <netinet/in.h> the same size, checked
 * below): in6addr_any is :: (all zero, RFC 4291 2.5.2), in6addr_loopback ::1 (2.5.3). AnyPS5
 * 5e58891 Export.cpp:3150-3151 (6c1efc7 :2900-2901) exports them under these names (its
 * "_nid_postfix" suffix is dropped before hashing), 16 bytes with these values; the 4-byte
 * alignment is the one AnyPS5 gives its sce_net_ copies of the same constants (:972-976). Level 3.
 * The C names carry Ariel's prefix so they never meet the host's own in6addr_any. */
const uint8_t ariel_in6addr_any[16] __attribute__((aligned(4))) = { 0 };
const uint8_t ariel_in6addr_loopback[16] __attribute__((aligned(4))) = { 0, 0, 0, 0, 0, 0, 0, 0,
									  0, 0, 0, 0, 0, 0, 0, 1 };
_Static_assert(sizeof ariel_in6addr_any == sizeof(struct in6_addr), "struct in6_addr is 16 bytes");

/* ---- the resolver (sdk/PROPOSAL-net.md 3A, research/libSceNet-spec/sockets-resolver.md "The resolver") ----
 * A name is looked up by the board's resolver (getaddrinfo, the board's DNS), as AnyPS5 does
 * (Export.cpp:2701-2735, level 3), but bounded by the title's timeout and retries, which AnyPS5
 * ignores. The failures, by case: no answer in time RESOLVER_ETIMEDOUT, no such name
 * RESOLVER_ENOHOST, either one with no DNS server configured RESOLVER_ENODNS: the names of Kyty
 * 4733b7e Errno.h:503-519 read as their meaning (level 6, an inference; which code a console
 * answers for which failure is not measured). Any other failure stops the run, named. */
#define NET_ENOENT                 2       /* FreeBSD errno; AnyPS5 Export.cpp:104 */
#define NET_ETIMEDOUT              60      /* FreeBSD errno; AnyPS5 Export.cpp:130 */
#define NET_RESOLVER_ENODNS        ((int)0x804101E1u)   /* Kyty Errno.h:508, AnyPS5 Export.cpp:136 */
#define NET_RESOLVER_ETIMEDOUT     ((int)0x804101E2u)   /* Kyty Errno.h:509 */
#define NET_RESOLVER_ENOHOST       ((int)0x804101E6u)   /* Kyty Errno.h:513 */
#define NET_RESOLVER_ID_FIRST      1024    /* AnyPS5 Export.cpp:416, the lowest free id from here */
#define NET_RESOLVERS              64      /* Ariel's table; AnyPS5 allows 0x4000 - 1024 */
#define NET_RESOLVER_ASYNC         0x1     /* AnyPS5 Export.cpp:160 (shadPS4's name) */
#define NET_RESOLVER_NO_LITERAL    0x10000 /* IP address literals off: AnyPS5's note :105 */
#define NET_RESOLVER_MIN_TIMEOUT   1000000 /* microseconds; 0 counts as this (AnyPS5's note :105) */

#define NET_RESOLVER_RECORDS       10      /* a NetResolverInfo's records (AnyPS5 include/Net.hpp:238) */

/* a live resolver's slot: its creation number (0 = free; a destroy and a new create on the same
 * id are told apart) and its status, the answer of its last lookup (sceNetResolverGetError) */
static unsigned g_resolver[NET_RESOLVERS];
static int g_resolver_status[NET_RESOLVERS];
static unsigned g_resolver_made;

/* where the board's DNS servers are listed, and the lookups themselves; the test replaces them */
const char *ariel_net_resolv_conf = "/etc/resolv.conf";

/* the name's IPv4 addresses in the resolver's order, each once, at most max: 0 and *n, or a
 * getaddrinfo code */
static int host_lookup(const char *name, uint32_t *addr, int max, int *n)
{
	struct addrinfo hints, *res;
	memset(&hints, 0, sizeof hints);
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;    /* one entry per address, not one per socket type */
	int r = getaddrinfo(name, NULL, &hints, &res);
	if (r)
		return r;
	int k = 0;
	for (const struct addrinfo *e = res; e && k < max; e = e->ai_next) {
		uint32_t a = ((const struct sockaddr_in *)e->ai_addr)->sin_addr.s_addr;
		int seen = 0;
		for (int i = 0; i < k && !seen; i++)
			seen = addr[i] == a;
		if (!seen)
			addr[k++] = a;
	}
	freeaddrinfo(res);
	if (!k)
		return EAI_NONAME;
	*n = k;
	return 0;
}

/* the name of an IPv4 address (network order) by the board's reverse lookup: a name is required,
 * so an address with none is EAI_NONAME, not its text */
static int host_reverse(uint32_t addr, char *name, size_t len)
{
	struct sockaddr_in sa;
	memset(&sa, 0, sizeof sa);
	sa.sin_family = AF_INET;
	sa.sin_addr.s_addr = addr;
	return getnameinfo((const struct sockaddr *)&sa, sizeof sa, name, (socklen_t)len, NULL, 0, NI_NAMEREQD);
}

int (*ariel_net_resolver_lookup)(const char *name, uint32_t *addr, int max, int *n) = host_lookup;
int (*ariel_net_resolver_reverse)(uint32_t addr, char *name, size_t len) = host_reverse;

static int has_dns_server(void)
{
	FILE *f = fopen(ariel_net_resolv_conf, "r");
	if (!f)
		return 0;
	char line[256];
	int found = 0;
	while (!found && fgets(line, sizeof line, f))
		found = !strncmp(line, "nameserver", 10) && (line[10] == ' ' || line[10] == '\t');
	fclose(f);
	return found;
}

/* what a lookup found: the addresses of a name, or the name of an address */
struct lookup_result {
	int n;
	uint32_t addr[NET_RESOLVER_RECORDS];
	char host[NI_MAXHOST];
};

/* One lookup on a thread of its own, so the caller can stop waiting at the title's time: the
 * thread finishes the host call (which cannot be interrupted) and the last of the two to leave
 * frees the job. */
struct lookup_job {
	pthread_mutex_t lock;
	pthread_cond_t done_cv;
	int done, refs, result, reverse;
	uint32_t of;                /* the address, for a reverse lookup */
	struct lookup_result res;
	char name[];
};

static void job_release(struct lookup_job *j)
{
	pthread_mutex_lock(&j->lock);
	int last = --j->refs == 0;
	pthread_mutex_unlock(&j->lock);
	if (last) {
		pthread_cond_destroy(&j->done_cv);
		pthread_mutex_destroy(&j->lock);
		free(j);
	}
}

static void *lookup_thread(void *arg)
{
	struct lookup_job *j = arg;
	struct lookup_result res;
	memset(&res, 0, sizeof res);
	int r = j->reverse ? ariel_net_resolver_reverse(j->of, res.host, sizeof res.host) :
		ariel_net_resolver_lookup(j->name, res.addr, NET_RESOLVER_RECORDS, &res.n);
	pthread_mutex_lock(&j->lock);
	j->result = r;
	j->res = res;
	j->done = 1;
	pthread_cond_signal(&j->done_cv);
	pthread_mutex_unlock(&j->lock);
	job_release(j);
	return NULL;
}

/* the name's addresses (name) or the address's name (name NULL, *of): 0 and *out, a getaddrinfo
 * code, or -1 when the time ran out */
static int lookup_bounded(const char *func, const char *name, const uint32_t *of, uint64_t budget_us,
			  struct lookup_result *out)
{
	size_t n = name ? strlen(name) + 1 : 1;
	struct lookup_job *j = calloc(1, sizeof *j + n);
	char why[120];
	if (!j) {
		snprintf(why, sizeof why, "%s: out of host memory\n", func);
		ariel_stop(why);
	}
	if (name)
		memcpy(j->name, name, n);
	else {
		j->reverse = 1;
		j->of = *of;
	}
	j->refs = 2;
	pthread_mutex_init(&j->lock, NULL);
	pthread_condattr_t ca;
	pthread_condattr_init(&ca);
	pthread_condattr_setclock(&ca, CLOCK_MONOTONIC);
	pthread_cond_init(&j->done_cv, &ca);
	pthread_condattr_destroy(&ca);
	pthread_t t;
	pthread_attr_t ta;
	pthread_attr_init(&ta);
	pthread_attr_setdetachstate(&ta, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&t, &ta, lookup_thread, j)) {
		snprintf(why, sizeof why, "%s: no host thread for the lookup\n", func);
		ariel_stop(why);
	}
	pthread_attr_destroy(&ta);
	struct timespec end;
	clock_gettime(CLOCK_MONOTONIC, &end);
	end.tv_sec += (time_t)(budget_us / 1000000);
	end.tv_nsec += (long)(budget_us % 1000000) * 1000;
	if (end.tv_nsec >= 1000000000L) {
		end.tv_sec++;
		end.tv_nsec -= 1000000000L;
	}
	pthread_mutex_lock(&j->lock);
	while (!j->done && pthread_cond_timedwait(&j->done_cv, &j->lock, &end) != ETIMEDOUT)
		;
	int r = j->done ? j->result : -1;
	if (r == 0)
		*out = j->res;
	pthread_mutex_unlock(&j->lock);
	job_release(j);
	return r;
}

static int resolver_slot(int rid)
{
	return rid >= NET_RESOLVER_ID_FIRST && rid < NET_RESOLVER_ID_FIRST + NET_RESOLVERS ?
		rid - NET_RESOLVER_ID_FIRST : -1;
}

/* the resolver's error answer: the code itself (not base | errno), both errno cells set as
 * AnyPS5 sets its library's (Export.cpp:2707, :2718) */
static int resolver_fail(int code, int err)
{
	ariel_thread()->errno_bsd = err;
	ariel_thread()->errno_net = err;
	return code;
}

/* a lookup's start: the resolver's slot and creation number, or 0 when the id is not alive */
static unsigned resolver_begin(int rid, int *slot)
{
	int i = resolver_slot(rid);
	pthread_mutex_lock(&g_lock);
	unsigned made = i >= 0 ? g_resolver[i] : 0;
	pthread_mutex_unlock(&g_lock);
	*slot = i;
	return made;
}

/* a lookup's end: its answer becomes the resolver's status (AnyPS5 Export.cpp:632-640), unless
 * the resolver was destroyed while it ran */
static int resolver_end(int slot, unsigned made, int answer)
{
	pthread_mutex_lock(&g_lock);
	if (g_resolver[slot] == made)
		g_resolver_status[slot] = answer;
	pthread_mutex_unlock(&g_lock);
	return answer;
}

/* a lookup's failure by case (research/libSceNet-spec/sockets-resolver.md, "The resolver"): the answer, or the
 * run stops, named */
static int lookup_failure(const char *func, int r)
{
	if (r == -1)
		return resolver_fail(NET_RESOLVER_ETIMEDOUT, NET_ETIMEDOUT);
	if (r == EAI_NONAME || r == EAI_NODATA || r == EAI_AGAIN) {
		if (!has_dns_server())
			return resolver_fail(NET_RESOLVER_ENODNS, NET_ENOENT);
		return r == EAI_AGAIN ? resolver_fail(NET_RESOLVER_ETIMEDOUT, NET_ETIMEDOUT) :
			resolver_fail(NET_RESOLVER_ENOHOST, NET_ENOENT);
	}
	char why[200];
	snprintf(why, sizeof why, "%s: the board's resolver failed with %d (%s), a case with no console "
		 "answer mapped\n", func, r, gai_strerror(r));
	ariel_stop(why);
	return NET_RESOLVER_ENODNS;
}

/* the wait of StartNtoa's arguments (timeout 0 = 1 s, times retry + 1) for the calls whose own
 * checks are not known: a value StartNtoa refuses stops the run, named, instead of a guess */
static uint64_t lookup_budget(const char *func, int timeout, int retry)
{
	if (timeout < 0 || (timeout && timeout < NET_RESOLVER_MIN_TIMEOUT) || retry < 0) {
		char why[200];
		snprintf(why, sizeof why, "%s: timeout %d, retry %d (StartNtoa refuses these; this call's "
			 "answer is not known)\n", func, timeout, retry);
		ariel_stop(why);
	}
	return (uint64_t)(timeout ? timeout : NET_RESOLVER_MIN_TIMEOUT) * ((uint64_t)retry + 1);
}

/* int sceNetResolverCreate(const char *name, int memid, int flags): flags other than 0 EINVAL;
 * the name and the pool are not checked; the lowest free id from 1024, status 0 (AnyPS5
 * Export.cpp:2681-2690, a new resolver's error 0 :430) */
int sceNetResolverCreate(const char *name, int memid, int flags)
{
	ARIEL_CALL("\"%s\", %d, %#x", name ? name : "(null)", memid, flags);
	if (flags != 0)
		return net_fail(NET_EINVAL);
	int id = 0;
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < NET_RESOLVERS && !id; i++)
		if (!g_resolver[i]) {
			if (!++g_resolver_made)
				g_resolver_made = 1;
			g_resolver[i] = g_resolver_made;
			g_resolver_status[i] = 0;
			id = NET_RESOLVER_ID_FIRST + i;
		}
	pthread_mutex_unlock(&g_lock);
	if (!id)
		ariel_stop("sceNetResolverCreate: more than 64 live resolvers in Ariel (the console's limit is "
			   "not known)\n");
	return id;
}

/* int sceNetResolverDestroy(int rid): an id not alive EBADF (AnyPS5 Export.cpp:2693-2699) */
int sceNetResolverDestroy(int rid)
{
	ARIEL_CALL("%d", rid);
	int i = resolver_slot(rid), ok = 0;
	pthread_mutex_lock(&g_lock);
	if (i >= 0 && g_resolver[i]) {
		g_resolver[i] = 0;
		ok = 1;
	}
	pthread_mutex_unlock(&g_lock);
	return ok ? 0 : net_fail(NET_EBADF);
}

/* int sceNetResolverGetError(int rid, int *status): the answer of the resolver's last lookup, 0
 * before any; a null status EINVAL, then an id not alive EBADF (AnyPS5 Export.cpp:3090-3097) */
int sceNetResolverGetError(int rid, int *status)
{
	ARIEL_CALL("%d, %p", rid, (void *)status);
	if (!status)
		return net_fail(NET_EINVAL);
	int i = resolver_slot(rid), alive = 0, st = 0;
	pthread_mutex_lock(&g_lock);
	if (i >= 0 && g_resolver[i]) {
		alive = 1;
		st = g_resolver_status[i];
	}
	pthread_mutex_unlock(&g_lock);
	if (!alive)
		return net_fail(NET_EBADF);
	*status = st;
	return 0;
}

/* int sceNetResolverStartNtoa(int rid, const char *hostname, SceNetInAddr *addr, int timeout,
 * int retry, int flags): the first IPv4 address of the name, 4 bytes in network order. The
 * checks in AnyPS5's order (Export.cpp:2747-2752 and its note :105, from a reading of the module
 * and a firmware 13.42 run): a negative timeout or retry, a timeout from 1 to 999999 (micro-
 * seconds) or another flag bit than 0x1 and 0x10000 EINVAL; a null name or result EINVAL; then
 * an id not alive EBADF. The wait: timeout (0 = 1 s) times retry + 1, Ariel's reading of the two
 * arguments as one try and its retries. The asynchronous flag and the literal switch, not seen in
 * a title yet, stop the run. */
int sceNetResolverStartNtoa(int rid, const char *hostname, void *addr, int timeout, int retry, int flags)
{
	ARIEL_CALL("%d, \"%s\", %p, %d, %d, %#x", rid, hostname ? hostname : "(null)", addr, timeout, retry,
		   flags);
	if (timeout < 0 || (timeout && timeout < NET_RESOLVER_MIN_TIMEOUT) || retry < 0 ||
	    ((unsigned)flags & ~(unsigned)(NET_RESOLVER_ASYNC | NET_RESOLVER_NO_LITERAL)))
		return net_fail(NET_EINVAL);
	if (!hostname || !addr)
		return net_fail(NET_EINVAL);
	int i;
	unsigned made = resolver_begin(rid, &i);
	if (!made)
		return net_fail(NET_EBADF);
	if (flags) {
		char why[160];
		snprintf(why, sizeof why, "sceNetResolverStartNtoa: flags %#x (asynchronous 0x1 or literals off "
			 "0x10000: not seen in a title yet)\n", flags);
		ariel_stop(why);
	}
	uint64_t budget = (uint64_t)(timeout ? timeout : NET_RESOLVER_MIN_TIMEOUT) * ((uint64_t)retry + 1);
	struct lookup_result res;
	int r = lookup_bounded(__func__, hostname, NULL, budget, &res);
	if (r)
		return resolver_end(i, made, lookup_failure(__func__, r));
	memcpy(addr, &res.addr[0], 4);
	char text[INET_ADDRSTRLEN];
	inet_ntop(AF_INET, &res.addr[0], text, sizeof text);
	printf("[net] resolver %d: \"%s\" is %s\n", rid, hostname, text);
	return resolver_end(i, made, 0);
}

/* SceNetResolverInfo, 384 bytes (AnyPS5 include/Net.hpp:20-25, :238-243, static_assert
 * Export.cpp:3020): ten records of 32 bytes, then the count and the IPv4 count */
struct net_resolver_record { uint32_t addr; uint8_t addr6[12]; int32_t family, reserved[3]; };
struct net_resolver_info {
	struct net_resolver_record rec[NET_RESOLVER_RECORDS];
	int32_t count, count4, reserved[14];
};
_Static_assert(sizeof(struct net_resolver_info) == 384, "SceNetResolverInfo");
_Static_assert(offsetof(struct net_resolver_info, count) == 320, "SceNetResolverInfo.count");

/* int sceNetResolverStartNtoaMultipleRecords(int rid, const char *hostname, SceNetResolverInfo
 * *info, int timeout, int retry, int flags): the name's IPv4 addresses, at most ten, each record
 * the address and family 2, count and count4 the number, the rest 0 (AnyPS5 Export.cpp:3022-3041).
 * Flags other than 0 stop the run, named (AnyPS5 throws for all; its note :120 reads 0 at three
 * titles' sites); a null name or info EINVAL, then an id not alive EBADF. The wait is
 * StartNtoa's (AnyPS5 ignores timeout and retry). A failure leaves info untouched. */
int sceNetResolverStartNtoaMultipleRecords(int rid, const char *hostname, void *info, int timeout, int retry,
					   int flags)
{
	ARIEL_CALL("%d, \"%s\", %p, %d, %d, %#x", rid, hostname ? hostname : "(null)", info, timeout, retry,
		   flags);
	if (flags) {
		char why[160];
		snprintf(why, sizeof why, "sceNetResolverStartNtoaMultipleRecords: flags %#x (meaning not "
			 "known)\n", flags);
		ariel_stop(why);
	}
	if (!hostname || !info)
		return net_fail(NET_EINVAL);
	int i;
	unsigned made = resolver_begin(rid, &i);
	if (!made)
		return net_fail(NET_EBADF);
	uint64_t budget = lookup_budget(__func__, timeout, retry);
	struct lookup_result res;
	int r = lookup_bounded(__func__, hostname, NULL, budget, &res);
	if (r)
		return resolver_end(i, made, lookup_failure(__func__, r));
	struct net_resolver_info out;
	memset(&out, 0, sizeof out);
	out.count = out.count4 = res.n;
	for (int k = 0; k < res.n; k++) {
		out.rec[k].addr = res.addr[k];
		out.rec[k].family = NET_AF_INET;
	}
	memcpy(info, &out, sizeof out);
	char text[INET_ADDRSTRLEN];
	inet_ntop(AF_INET, &res.addr[0], text, sizeof text);
	printf("[net] resolver %d: \"%s\" has %d address(es), the first %s\n", rid, hostname, res.n, text);
	return resolver_end(i, made, 0);
}

/* int sceNetResolverStartAton(int rid, const SceNetInAddr *addr, char *hostname, int len,
 * int timeout, int retry, int flags): the name of an IPv4 address by the board's reverse lookup
 * (a name required), written with its end into hostname (AnyPS5 Export.cpp:3048-3078; the
 * signature SharpProspero's, its note :82). A null address or name or a len of 0 or less EINVAL,
 * then an id not alive EBADF. Flags other than 0 stop (AnyPS5 ignores them; their meaning is not
 * known); the wait is StartNtoa's. The failures are StartNtoa's by case; a name that does not
 * fit len stops the run, named (AnyPS5 answers ENODNS; a console might truncate). A failure
 * leaves hostname untouched. */
int sceNetResolverStartAton(int rid, const void *addr, char *hostname, int len, int timeout, int retry, int flags)
{
	ARIEL_CALL("%d, %p, %p, %d, %d, %d, %#x", rid, addr, (void *)hostname, len, timeout, retry, flags);
	if (!addr || !hostname || len <= 0)
		return net_fail(NET_EINVAL);
	int i;
	unsigned made = resolver_begin(rid, &i);
	if (!made)
		return net_fail(NET_EBADF);
	char why[200];
	if (flags) {
		snprintf(why, sizeof why, "sceNetResolverStartAton: flags %#x (meaning not known)\n", flags);
		ariel_stop(why);
	}
	uint64_t budget = lookup_budget(__func__, timeout, retry);
	uint32_t of;
	memcpy(&of, addr, 4);
	struct lookup_result res;
	int r = lookup_bounded(__func__, NULL, &of, budget, &res);
	if (r)
		return resolver_end(i, made, lookup_failure(__func__, r));
	char text[INET_ADDRSTRLEN];
	inet_ntop(AF_INET, &of, text, sizeof text);
	size_t n = strlen(res.host) + 1;
	if (n > (size_t)len) {
		snprintf(why, sizeof why, "sceNetResolverStartAton: the name of %s is %zu bytes with its end, "
			 "len %d (the console's answer is not known)\n", text, n, len);
		ariel_stop(why);
	}
	memcpy(hostname, res.host, n);
	printf("[net] resolver %d: %s is \"%s\"\n", rid, text, res.host);
	return resolver_end(i, made, 0);
}

/* int sceNetPoolCreate(const char *name, int size, int flags): a size of 0 or less answers EINVAL;
 * the name and flags are not checked (AnyPS5) */
int sceNetPoolCreate(const char *name, int size, int flags)
{
	ARIEL_CALL("\"%s\", %#x, %#x", name ? name : "(null)", size, flags);
	if (size <= 0)
		return net_fail(NET_EINVAL);
	pthread_mutex_lock(&g_lock);
	int id = 0, slot = -1;
	for (int i = 0; slot < 0 && i < NET_MAX_POOLS; i++)
		if (!g_pool[i].size)
			slot = i;
	if (slot >= 0 && g_next_pool < INT_MAX) {
		id = g_next_pool++;
		g_pool[slot].id = id;
		g_pool[slot].size = size;
	}
	pthread_mutex_unlock(&g_lock);
	if (!id)
		ariel_stop("sceNetPoolCreate: more than 64 live pools, or ids past INT_MAX, in Ariel (the "
			   "console's limit is not known)\n");
	printf("[net] pool %d \"%s\": %#x bytes\n", id, name ? name : "", size);
	return id;
}

/* int sceNetPoolDestroy(int memid): a pool that does not exist answers EBADF (AnyPS5
 * Export.cpp:1122-1125); the id is not given out again */
int sceNetPoolDestroy(int memid)
{
	ARIEL_CALL("%d", memid);
	int ok = 0;
	pthread_mutex_lock(&g_lock);
	int slot = pool_slot(memid);
	if (slot >= 0) {
		g_pool[slot].size = 0;
		ok = 1;
	}
	pthread_mutex_unlock(&g_lock);
	return ok ? 0 : net_fail(NET_EBADF);
}

/* int sceNetGetMemoryPoolStats(int memid, SceNetMemoryPoolStats *stats): three size_t, the pool's
 * size, its peak use and its current use (AnyPS5 include/Net.hpp:192-196, Export.cpp:2354-2365).
 * The pool is checked first (EBADF), then the pointer (EINVAL). AnyPS5's note
 * (docs/dev/debt/libSceNet.md:36) measured the layout and the codes on a PS5 (firmware 13.60) and
 * that console reports 4 bytes in use for a new Net pool; Ariel answers 4 for the current use and
 * the same 4 for the peak (the peak is at least the current use; its own value was not given). */
struct net_pool_stats { uint64_t pool_size, max_inuse, cur_inuse; };

int sceNetGetMemoryPoolStats(int memid, void *stats)
{
	ARIEL_CALL("%d, %p", memid, stats);
	pthread_mutex_lock(&g_lock);
	int slot = pool_slot(memid);
	int size = slot >= 0 ? g_pool[slot].size : 0;
	pthread_mutex_unlock(&g_lock);
	if (!size)
		return net_fail(NET_EBADF);
	if (!stats)
		return net_fail(NET_EINVAL);
	struct net_pool_stats st = { (uint64_t)size, NET_POOL_IN_USE, NET_POOL_IN_USE };
	memcpy(stats, &st, sizeof st);
	return 0;
}

/*
 * The console's MAC address is its own Ethernet adapter's. Ariel's network is the board's (the
 * decision of 2026-11-10), so the address is the board's wired adapter: under <sysfs>
 * (/sys/class/net), an interface with a device behind it (a physical one, not a bridge, veth or
 * tunnel), of type 1 (ARPHRD_ETHER, linux/if_arp.h) and not wireless (no "wireless" or "phy80211"
 * entry), the lowest ifindex of those. Its "address" file is six hex bytes with colons. 0 and the
 * address and name filled, or -1 when the host has no such interface. Exported for test_net.
 */
static int read_line(const char *dir, const char *name, const char *file, char *out, size_t len)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s/%s", dir, name, file);
	FILE *f = fopen(path, "r");
	if (!f)
		return -1;
	int ok = fgets(out, (int)len, f) != NULL;
	fclose(f);
	if (!ok)
		return -1;
	out[strcspn(out, "\n")] = 0;
	return 0;
}

static int has_entry(const char *dir, const char *name, const char *entry)
{
	char path[512];
	snprintf(path, sizeof path, "%s/%s/%s", dir, name, entry);
	return access(path, F_OK) == 0;
}

static int parse_mac(const char *s, uint8_t mac[6])
{
	unsigned v[6];
	char tail;
	if (sscanf(s, "%2x:%2x:%2x:%2x:%2x:%2x%c", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &tail) != 6)
		return -1;
	for (int i = 0; i < 6; i++)
		mac[i] = (uint8_t)v[i];
	return 0;
}

int ariel_net_host_mac(const char *sysfs, uint8_t mac[6], char *ifname, size_t ifname_len)
{
	DIR *d = opendir(sysfs);
	if (!d)
		return -1;
	long best = -1;
	struct dirent *e;
	while ((e = readdir(d))) {
		char line[64];
		uint8_t m[6];
		if (e->d_name[0] == '.' || !has_entry(sysfs, e->d_name, "device") ||
		    has_entry(sysfs, e->d_name, "wireless") || has_entry(sysfs, e->d_name, "phy80211"))
			continue;
		if (read_line(sysfs, e->d_name, "type", line, sizeof line) || strcmp(line, "1"))
			continue;
		if (read_line(sysfs, e->d_name, "ifindex", line, sizeof line))
			continue;
		long index = strtol(line, NULL, 10);
		if (read_line(sysfs, e->d_name, "address", line, sizeof line) || parse_mac(line, m))
			continue;
		if (best >= 0 && index >= best)
			continue;
		best = index;
		memcpy(mac, m, 6);
		snprintf(ifname, ifname_len, "%s", e->d_name);
	}
	closedir(d);
	return best >= 0 ? 0 : -1;
}

/* int sceNetGetMacAddress(SceNetEtherAddr *addr, int flags): six bytes. A null address or flags
 * other than 0 answer EINVAL and leave the address untouched (AnyPS5 Export.cpp:2670-2678, its
 * test GuestSceNet.cpp:901-911). AnyPS5 answers a made-up address instead of the host's; Ariel
 * answers the board's wired adapter (a deviation from AnyPS5, not from the console). An address
 * the title cannot write faults in the title (AnyPS5 answers EFAULT; on a console this is
 * unmeasured). The address is read once; a host with no wired adapter stops the run. */
int sceNetGetMacAddress(void *addr, int flags)
{
	ARIEL_CALL("%p, %#x", addr, flags);
	static pthread_mutex_t once = PTHREAD_MUTEX_INITIALIZER;
	static int have;
	static uint8_t mac[6];
	if (!addr || flags != 0)
		return net_fail(NET_EINVAL);
	pthread_mutex_lock(&once);
	if (!have) {
		char ifname[64];
		if (ariel_net_host_mac("/sys/class/net", mac, ifname, sizeof ifname)) {
			pthread_mutex_unlock(&once);
			ariel_stop("sceNetGetMacAddress: the host has no wired Ethernet adapter (a PS5 always "
				   "has one)\n");
		}
		have = 1;
		/* the vendor half only: the address identifies the board */
		printf("[net] the MAC address: the board's %s, %02x:%02x:%02x:..\n", ifname, mac[0], mac[1],
		       mac[2]);
	}
	pthread_mutex_unlock(&once);
	memcpy(addr, mac, 6);
	return 0;
}

/* ---- epoll (research/libSceNet-spec/class-b-steps-1-3.md, "Class B, step 2") ----
 * The console's epoll is the network stack's: an id that watches sockets and reports the ready
 * ones. Ariel's is one epoll of the board's kernel per id: the title's sockets are the board's
 * descriptors (1A, above), so readiness, a closed socket leaving the set and what a registration
 * is tied to are the kernel's (AnyPS5's note docs/dev/debt/libSceNet.md:109 follows Linux epoll(7)
 * for the same). The checks and answers of each call: AnyPS5 5e58891
 * core/libs/prx/libSceNet/Export.cpp:2483-2790 (level 3), with prosper's reading of the module
 * for the create checks and the order of the control checks (AnyPS5's notes :111-112). No console
 * measurement stands behind any of this.
 * The event: 24 bytes, {u32 events, u32 reserved, u64 ident, u64 data} (AnyPS5
 * core/libs/SceTypes.hpp:1419-1431); events 0x1 IN, 0x2 OUT, 0x8 ERR, 0x10 HUP (Export.cpp:170-171
 * and the poll mapping :2727-2735, :2777-2782). Ids count up from 0x4000 and are not reused
 * (Export.cpp:441; above the resolvers' 1024.., so an epoll id is never a socket's or a
 * resolver's). A waiter on an epoll that is destroyed answers EBADF (AnyPS5's guest test
 * GuestSceNet.cpp:865-869): each epoll holds an eventfd for that wake. */
#define NET_EPOLL_ID_FIRST  0x4000
#define NET_EPOLLS          64          /* Ariel's table of live epolls */
#define NET_EPOLL_CTL_ADD   1           /* AnyPS5 Export.cpp:167-169 */
#define NET_EPOLL_CTL_MOD   2
#define NET_EPOLL_CTL_DEL   3
#define NET_EPOLLIN         0x1u
#define NET_EPOLLOUT        0x2u
#define NET_EPOLLERR        0x8u
#define NET_EPOLLHUP        0x10u
#define NET_EPOLL_KNOWN     (NET_EPOLLIN | NET_EPOLLOUT | NET_EPOLLERR | NET_EPOLLHUP)
#define NET_EPOLL_WAKE      UINT64_MAX  /* the eventfd's mark in the kernel's epoll */
#define NET_EPOLL_BATCH     64

struct net_epoll_event { uint32_t events, reserved; uint64_t ident, data; };
_Static_assert(sizeof(struct net_epoll_event) == 24, "the console's SceNetEpollEvent");

static struct {
	int id;           /* 0 = free */
	int dead;         /* destroyed while a wait was in the kernel's epoll */
	int waiters;
	int efd, wake;
	uint64_t *data;   /* the title's data word of each registered descriptor */
} g_epoll[NET_EPOLLS];
static int g_next_epoll = NET_EPOLL_ID_FIRST;

/* the live epoll's row, -1 when no live epoll has that id; under g_lock */
static int epoll_row(int eid)
{
	for (int i = 0; i < NET_EPOLLS; i++)
		if (g_epoll[i].id == eid && eid && !g_epoll[i].dead)
			return i;
	return -1;
}

static void epoll_free(int i)
{
	close(g_epoll[i].efd);
	close(g_epoll[i].wake);
	free(g_epoll[i].data);
	memset(&g_epoll[i], 0, sizeof g_epoll[i]);
}

/* int sceNetEpollCreate(const char *name, int flags): a null name or flags other than 0 EINVAL
 * (prosper's reading of the module, AnyPS5's note :111; Export.cpp:2483-2491) */
int sceNetEpollCreate(const char *name, int flags)
{
	ARIEL_CALL("\"%s\", %#x", name ? name : "(null)", flags);
	if (!name || flags != 0)
		return net_fail(NET_EINVAL);
	int efd = epoll_create1(EPOLL_CLOEXEC), wake = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	uint64_t *data = calloc(NET_SOCKS, sizeof *data);
	struct epoll_event we = { .events = EPOLLIN, .data.u64 = NET_EPOLL_WAKE };
	if (efd < 0 || wake < 0 || !data || epoll_ctl(efd, EPOLL_CTL_ADD, wake, &we))
		ariel_stop("sceNetEpollCreate: the board's epoll or eventfd failed\n");
	int id = 0;
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < NET_EPOLLS && !id; i++)
		if (!g_epoll[i].id) {
			id = g_next_epoll++;
			g_epoll[i].id = id, g_epoll[i].efd = efd, g_epoll[i].wake = wake;
			g_epoll[i].data = data;
		}
	pthread_mutex_unlock(&g_lock);
	if (!id)
		ariel_stop("sceNetEpollCreate: more than 64 live epolls in Ariel (the console's limit is not "
			   "known)\n");
	printf("[net] epoll %#x \"%s\"\n", id, name);
	return id;
}

/* int sceNetEpollDestroy(int eid): an id not alive EBADF (Export.cpp:2592-2603); a wait on it
 * returns EBADF */
int sceNetEpollDestroy(int eid)
{
	ARIEL_CALL("%#x", eid);
	pthread_mutex_lock(&g_lock);
	int i = epoll_row(eid);
	if (i >= 0) {
		if (g_epoll[i].waiters) {
			g_epoll[i].dead = 1;
			uint64_t one = 1;
			if (write(g_epoll[i].wake, &one, sizeof one) != sizeof one)
				ariel_stop("sceNetEpollDestroy: the wake of the waiters failed\n");
		} else {
			epoll_free(i);
		}
	}
	pthread_mutex_unlock(&g_lock);
	return i >= 0 ? 0 : net_fail(NET_EBADF);
}

/* the kernel's epoll mask of the console's; -1 for a bit with no known meaning */
static int epoll_mask(uint32_t ev, uint32_t *out)
{
	if (ev & ~NET_EPOLL_KNOWN)
		return -1;
	*out = (ev & NET_EPOLLIN ? EPOLLIN : 0) | (ev & NET_EPOLLOUT ? EPOLLOUT : 0) |
		(ev & NET_EPOLLERR ? EPOLLERR : 0) | (ev & NET_EPOLLHUP ? EPOLLHUP : 0);
	return 0;
}

/* int sceNetEpollControl(int eid, int op, int id, SceNetEpollEvent *event): the checks in the
 * module's order (prosper's reading, AnyPS5's note :112): EINVAL unless op is add (1), modify (2) or
 * delete (3); EINVAL when an add or modify has a null event or an empty events mask; then the epoll
 * (EBADF), then the descriptor: not an open socket EBADF (Export.cpp:2621-2630; a socket made by
 * libkernel's socket() counts, the note :110). Added twice EADDRINUSE, a modify or delete of one
 * not registered ENOENT (:2632-2645). A resolver id stops the run (Ariel's resolver answers
 * synchronously; no title has shown one in an epoll), as do event bits other than the four
 * known ones. */
int sceNetEpollControl(int eid, int op, int id, const void *event)
{
	ARIEL_CALL("%#x, %d, %d, %p", eid, op, id, event);
	struct net_epoll_event ev = { 0 };
	if (op != NET_EPOLL_CTL_ADD && op != NET_EPOLL_CTL_MOD && op != NET_EPOLL_CTL_DEL)
		return net_fail(NET_EINVAL);
	if (op != NET_EPOLL_CTL_DEL) {
		if (!event)
			return net_fail(NET_EINVAL);
		memcpy(&ev, event, sizeof ev);
		if (!ev.events)
			return net_fail(NET_EINVAL);
	}
	pthread_mutex_lock(&g_lock);
	int i = epoll_row(eid), efd = i >= 0 ? g_epoll[i].efd : -1;
	int resolver = resolver_slot(id) >= 0 && g_resolver[resolver_slot(id)];
	pthread_mutex_unlock(&g_lock);
	if (i < 0)
		return net_fail(NET_EBADF);
	if (resolver)
		ariel_stop("sceNetEpollControl: a resolver in an epoll (Ariel's resolver answers "
			   "synchronously; not seen in a title yet)\n");
	struct stat st;
	if (id < 0 || fstat(id, &st) || !S_ISSOCK(st.st_mode))
		return net_fail(NET_EBADF);
	uint32_t mask = 0;
	if (op != NET_EPOLL_CTL_DEL && epoll_mask(ev.events, &mask)) {
		char why[160];
		snprintf(why, sizeof why, "sceNetEpollControl: events %#x (bits other than IN 0x1, OUT 0x2, "
			 "ERR 0x8, HUP 0x10 have no known meaning)\n", ev.events);
		ariel_stop(why);
	}
	if (id >= NET_SOCKS) {
		char why[160];
		snprintf(why, sizeof why, "sceNetEpollControl: descriptor %d, past Ariel's table of %d\n", id,
			 NET_SOCKS);
		ariel_stop(why);
	}
	struct epoll_event ke = { .events = mask, .data.u64 = (uint64_t)id };
	int kop = op == NET_EPOLL_CTL_ADD ? EPOLL_CTL_ADD : op == NET_EPOLL_CTL_MOD ? EPOLL_CTL_MOD :
		EPOLL_CTL_DEL;
	pthread_mutex_lock(&g_lock);
	int r = epoll_row(eid) == i ? epoll_ctl(efd, kop, id, &ke) : (errno = EBADF, -1);
	int err = errno;
	if (!r && op != NET_EPOLL_CTL_DEL)
		g_epoll[i].data[id] = ev.data;
	pthread_mutex_unlock(&g_lock);
	if (!r)
		return 0;
	if (err == EEXIST)
		return net_fail(NET_EADDRINUSE);
	if (err == ENOENT)
		return net_fail(NET_ENOENT);
	if (err == EBADF)
		return net_fail(NET_EBADF);
	char why[160];
	snprintf(why, sizeof why, "sceNetEpollControl: the board's epoll_ctl failed with errno %d, a case "
		 "with no console answer mapped\n", err);
	ariel_stop(why);
	return net_fail(NET_EINVAL);
}

/* int sceNetEpollWait(int eid, SceNetEpollEvent *events, int maxevents, int timeout): a null
 * array or maxevents below 1 EINVAL, then the epoll EBADF (Export.cpp:2648-2667); timeout in
 * microseconds, 0 = no wait, below 0 = no limit (:2659-2661); the count of ready sockets, 0 when
 * the time ran out. Each event: the console's bits that are ready (IN, OUT as asked; ERR, HUP
 * always, as the kernel's), the reserved word 0, ident = the socket, data = the registration's
 * (:2783-2787). A wait whose epoll is destroyed EBADF (above). */
int sceNetEpollWait(int eid, void *events, int maxevents, int timeout)
{
	ARIEL_CALL_HOT("%#x, %p, %d, %d", eid, events, maxevents, timeout);
	if (!events || maxevents <= 0)
		return net_fail(NET_EINVAL);
	pthread_mutex_lock(&g_lock);
	int i = epoll_row(eid), efd = i >= 0 ? g_epoll[i].efd : -1;
	if (i >= 0)
		g_epoll[i].waiters++;
	pthread_mutex_unlock(&g_lock);
	if (i < 0)
		return net_fail(NET_EBADF);

	struct epoll_event ke[NET_EPOLL_BATCH];
	int max = maxevents < NET_EPOLL_BATCH ? maxevents : NET_EPOLL_BATCH, n;
	struct timespec end;
	clock_gettime(CLOCK_MONOTONIC, &end);
	end.tv_sec += timeout / 1000000;
	end.tv_nsec += (long)(timeout % 1000000) * 1000;
	if (end.tv_nsec >= 1000000000)
		end.tv_sec++, end.tv_nsec -= 1000000000;
	for (;;) {
		struct timespec left = { 0, 0 }, *tp = timeout < 0 ? NULL : &left;
		if (timeout > 0) {
			struct timespec now;
			clock_gettime(CLOCK_MONOTONIC, &now);
			left.tv_sec = end.tv_sec - now.tv_sec;
			left.tv_nsec = end.tv_nsec - now.tv_nsec;
			if (left.tv_nsec < 0)
				left.tv_sec--, left.tv_nsec += 1000000000;
			if (left.tv_sec < 0)
				left.tv_sec = 0, left.tv_nsec = 0;
		}
		n = epoll_pwait2(efd, ke, max, tp, NULL);
		if (n >= 0 || errno != EINTR)
			break;
	}
	int err = errno, count = 0, dead;
	struct net_epoll_event *out = events;
	pthread_mutex_lock(&g_lock);
	dead = g_epoll[i].dead;
	for (int k = 0; k < n && !dead; k++) {
		if (ke[k].data.u64 == NET_EPOLL_WAKE)
			continue;
		uint32_t e = ke[k].events, fd = (uint32_t)ke[k].data.u64;
		uint32_t ce = (e & (EPOLLIN | EPOLLPRI) ? NET_EPOLLIN : 0) | (e & EPOLLOUT ? NET_EPOLLOUT : 0) |
			(e & EPOLLERR ? NET_EPOLLERR : 0) | (e & EPOLLHUP ? NET_EPOLLHUP : 0);
		struct net_epoll_event ev = { ce, 0, fd, g_epoll[i].data[fd] };
		memcpy(&out[count++], &ev, sizeof ev);
	}
	if (--g_epoll[i].waiters == 0 && dead)
		epoll_free(i);
	pthread_mutex_unlock(&g_lock);
	if (dead)
		return net_fail(NET_EBADF);
	if (n < 0) {
		char why[160];
		snprintf(why, sizeof why, "sceNetEpollWait: the board's epoll_pwait2 failed with errno %d\n", err);
		ariel_stop(why);
	}
	return count;
}

/* ---- the socket abort (sdk/PROPOSAL-net-abort.md, approved 2026-11-15: 1A, 3A, 4A) ----
 * int sceNetSocketAbort(int s, int flags): the calls blocked on s at that moment end with EINTR
 * (kernel_socket.c, the interruptible wait); the socket, its connection and its queued data stay.
 * With nothing blocked the answer is ENOTBLK (FreeBSD errno 15). shadPS4 811bfcd
 * src/core/net/guest_net.cpp:24-25, :1028-1079 (level 3; its comment names the PS4 for ENOTBLK,
 * not measured). Title A calls it once, Abort(fd, 0) then SocketClose(fd) (PSN.prx +0x1fea5, the
 * answer ignored).
 * Not supplied, each stops named: flags other than 0 (shadPS4's 0x1 / 0x2 / 0x4 keep the abort for
 * the next call on a side, net_types.h:68-71; no title passes them, 3A), and a socket held by one
 * of Ariel's epolls while a thread waits on it (shadPS4 reports a hang-up to that wait,
 * guest_net.cpp:1031-1054; Ariel's epoll is the board's kernel's, 4A). Which epolls hold the
 * socket is read from the kernel's own list, /proc/self/fdinfo of each waited-on epoll
 * ("tfd: <fd> ... ino:<inode>", Linux v6.12 fs/eventpoll.c:1053-1058). */
#define NET_ENOTBLK 15                 /* FreeBSD sys/sys/errno.h */
int ariel_socket_wake(int d);

/* 1 when a waited-on epoll of Ariel's holds socket s (inode ino) */
static int epoll_waits_on(int s, ino_t ino)
{
	int efds[NET_EPOLLS], n = 0;
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < NET_EPOLLS; i++)
		if (g_epoll[i].id && !g_epoll[i].dead && g_epoll[i].waiters)
			efds[n++] = g_epoll[i].efd;
	pthread_mutex_unlock(&g_lock);
	for (int k = 0; k < n; k++) {
		char path[64], line[256];
		snprintf(path, sizeof path, "/proc/self/fdinfo/%d", efds[k]);
		FILE *f = fopen(path, "r");
		if (!f)
			continue;
		int held = 0;
		while (!held && fgets(line, sizeof line, f)) {
			int fd;
			const char *ip = strstr(line, "ino:");
			if (sscanf(line, "tfd: %d", &fd) == 1 && fd == s && ip &&
			    strtoull(ip + 4, NULL, 16) == (unsigned long long)ino)
				held = 1;
		}
		fclose(f);
		if (held)
			return 1;
	}
	return 0;
}

int sceNetSocketAbort(int s, int flags)
{
	ARIEL_CALL("%d, %#x", s, flags);
	struct stat st;
	if (s < 0 || fstat(s, &st) || !S_ISSOCK(st.st_mode))
		return net_fail(NET_EBADF);
	if (flags) {
		char why[200];
		snprintf(why, sizeof why, "sceNetSocketAbort: flags %#x (shadPS4's preservation flags 0x1 / "
			 "0x2 / 0x4; not seen in a title yet)\n", flags);
		ariel_stop(why);
	}
	if (epoll_waits_on(s, st.st_ino))
		ariel_stop("sceNetSocketAbort: the socket is in an epoll a thread is waiting on (the console "
			   "reports a hang-up there; not seen in a title yet)\n");
	int n = ariel_socket_wake(s);
	printf("[net] abort of socket %d: %d blocked call(s) woken\n", s, n);
	return n ? 0 : net_fail(NET_ENOTBLK);
}

/* ---- a socket's record (research/libSceNet-spec/class-b-steps-4-6.md, "Class B, step 4") ----
 * int sceNetGetSockInfo(int s, SceNetSockInfo *info, int n, int flags). The record is 0xA0 bytes,
 * AnyPS5 5e58891 Export.cpp:2244-2277 (level 3; its static_assert pins s 0x24, local_adr 0x34,
 * local_port 0x3C, recv_buffer_size 0x64). Written from the board's socket, as AnyPS5 does
 * (Export.cpp:2317-2355): s, the type, the addresses and ports as the kernel keeps them (network
 * order), flags SELF 0x1 | NONBLOCK 0x200000, the buffer sizes the kernel reports, the receive
 * queue; priority 0x10, measured by obSCEne on a PS5 (12.40, AnyPS5's note :102). The name, pid,
 * policy, state, send queue, virtual ports, rates, drops and waits have no source: 0, AnyPS5's
 * answer (a PS4 Pro gave pid 0x87 and state 2 for a bound UDP socket, note :107). Both titles'
 * calls read only the receive queue (A: an ioctl(FIONREAD) of its own, C: a bytes-waiting check;
 * the spec).
 * The receive queue: a stream socket's waiting bytes (FIONREAD, AnyPS5 :2347-2350). A datagram
 * socket's is, on a PS4 Pro (10.71), each queued datagram's payload plus 16, as FreeBSD 11.4's
 * receive buffer counts (note :107); the board's kernel cannot give that sum, so an empty queue is
 * 0 (the console's answer too) and a queue with a datagram stops the run, named. A listening
 * stream socket (the board answers FIONREAD with EINVAL there) stops too.
 * Order (AnyPS5 :2366-2390): flags other than 0x40 EINVAL; a null info EINVAL; n 0 answers 0 (the
 * PS4 Pro, note :107; AnyPS5 EINVAL), n below 0 EINVAL; no open socket EBADF, a family other than
 * AF_INET EAFNOSUPPORT; then 1, the record written. 0x40 (sockets in TIME_WAIT, SharpProspero's
 * name) adds nothing for one socket. s below 0 lists the process's sockets on the console: no
 * title does, and the board resolver's own sockets share the table, so it stops, named. */
#define NET_SOCKINFO_TIME_WAIT  0x40        /* AnyPS5 Export.cpp:2240 */
#define NET_SOCKINFO_F_SELF     0x1         /* :2237 */
#define NET_SOCKINFO_F_NONBLOCK 0x200000    /* :2238 */
#define NET_SOCKINFO_PRIORITY   0x10        /* :2242, obSCEne's PS5 measurement */

struct net_sock_info {
	char name[32];
	int32_t pid, s;
	int8_t socket_type, policy, priority, reserved8;
	int32_t recv_queue_length, send_queue_length;
	uint32_t local_adr, remote_adr;
	uint16_t local_port, remote_port, local_vport, remote_vport;
	int32_t state, flags, tx_bps, rx_bps, max_tx_bps, max_rx_bps, tx_vbps, rx_vbps;
	int32_t recv_buffer_size, send_buffer_size, reserved6[8];
	int32_t tx_drops, rx_drops, tx_wait, reserved[2];
};
_Static_assert(sizeof(struct net_sock_info) == 0xA0 && offsetof(struct net_sock_info, s) == 0x24 &&
	       offsetof(struct net_sock_info, recv_queue_length) == 0x2c &&
	       offsetof(struct net_sock_info, local_adr) == 0x34 &&
	       offsetof(struct net_sock_info, local_port) == 0x3C &&
	       offsetof(struct net_sock_info, recv_buffer_size) == 0x64,
	       "the console's record (AnyPS5 Export.cpp:2276-2277)");

/* the record of socket s, or a FreeBSD errno */
static int sock_info(int s, struct net_sock_info *r)
{
	struct stat st;
	int fam = 0, type = 0, listening = 0, rcv = 0, snd = 0;
	socklen_t l = sizeof fam;
	if (fstat(s, &st) || !S_ISSOCK(st.st_mode) || getsockopt(s, SOL_SOCKET, SO_DOMAIN, &fam, &l))
		return NET_EBADF;
	if (fam != AF_INET)
		return NET_EAFNOSUPPORT;
	l = sizeof type;
	getsockopt(s, SOL_SOCKET, SO_TYPE, &type, &l);
	l = sizeof listening;
	getsockopt(s, SOL_SOCKET, SO_ACCEPTCONN, &listening, &l);
	l = sizeof rcv;
	getsockopt(s, SOL_SOCKET, SO_RCVBUF, &rcv, &l);
	l = sizeof snd;
	getsockopt(s, SOL_SOCKET, SO_SNDBUF, &snd, &l);
	struct sockaddr_in local = { 0 }, remote = { 0 };
	l = sizeof local;
	getsockname(s, (struct sockaddr *)&local, &l);
	l = sizeof remote;
	if (getpeername(s, (struct sockaddr *)&remote, &l))
		memset(&remote, 0, sizeof remote);      /* ENOTCONN: no peer */
	int queued = 0;
	if (type == SOCK_STREAM) {
		if (listening)
			ariel_stop("sceNetGetSockInfo: a listening stream socket (its receive queue on the "
				   "console is not known; not seen in a title yet)\n");
		if (ioctl(s, FIONREAD, &queued))
			queued = 0;
	} else if (recv(s, NULL, 0, MSG_PEEK | MSG_DONTWAIT) >= 0) {
		char why[200];
		snprintf(why, sizeof why, "sceNetGetSockInfo: datagram socket %d has a datagram queued (the "
			 "console counts each one's payload plus 16; the board cannot sum them)\n", s);
		ariel_stop(why);
	}
	int fl = fcntl(s, F_GETFL);
	memset(r, 0, sizeof *r);
	r->s = s;
	r->socket_type = (int8_t)type;
	r->priority = NET_SOCKINFO_PRIORITY;
	r->recv_queue_length = queued;
	r->local_adr = local.sin_addr.s_addr;
	r->remote_adr = remote.sin_addr.s_addr;
	r->local_port = local.sin_port;
	r->remote_port = remote.sin_port;
	r->flags = NET_SOCKINFO_F_SELF | (fl >= 0 && (fl & O_NONBLOCK) ? NET_SOCKINFO_F_NONBLOCK : 0);
	r->recv_buffer_size = rcv;
	r->send_buffer_size = snd;
	return 0;
}

int sceNetGetSockInfo(int s, void *info, int n, int flags)
{
	ARIEL_CALL("%d, %p, %d, %#x", s, info, n, flags);
	if (flags & ~NET_SOCKINFO_TIME_WAIT)
		return net_fail(NET_EINVAL);
	if (s < 0)
		ariel_stop("sceNetGetSockInfo: the list of all sockets (s below 0; not seen in a title "
			   "yet, and the board resolver's sockets share the table)\n");
	if (!info)
		return net_fail(NET_EINVAL);
	if (n == 0)
		return 0;
	if (n < 0)
		return net_fail(NET_EINVAL);
	struct net_sock_info r;
	int err = sock_info(s, &r);
	if (err)
		return net_fail(err);
	memcpy(info, &r, sizeof r);
	return 1;
}
