// SPDX-License-Identifier: MIT
/*
 * Project Ariel - board-free test of libs/kernel_socket.c against research/libkernel-spec/
 * sockets.md (batch 2c; the board's network since sdk/PROPOSAL-net.md step 2): the title's
 * FreeBSD values in, the host's sockets under them, the FreeBSD values back. Real sockets on the
 * container's loopback and its own address; nothing leaves the host. Run by
 * `make -C system check`. Exit 0 = every expectation held and the controls failed as they must.
 */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

#include "process.h"

struct ariel_process g_ariel;
static __thread uint8_t g_block[ARIEL_TLS_BLOCK] __attribute__((aligned(64), tls_model("local-exec")));
struct ariel_thread *ariel_thread(void) { return (struct ariel_thread *)(void *)g_block; }
void ariel_stop(const char *why) { printf("[stop] %s", why); fflush(stdout); _exit(7); }
uint64_t sceKernelGetProcessTimeCounter(void) { return 0; }   /* for kernel_apr.c; kernel_time.c is not part of this test */

int ariel_socket(int family, int type, int protocol);
int ariel_socketpair(int family, int type, int protocol, int *sv);
int ariel_bind(int d, const void *addr, uint32_t len);
int ariel_connect(int d, const void *addr, uint32_t len);
int ariel_listen(int d, int backlog);
int ariel_accept(int d, void *addr, uint32_t *len);
int ariel_shutdown(int d, int how);
int ariel_getsockname(int d, void *addr, uint32_t *len);
int ariel_getpeername(int d, void *addr, uint32_t *len);
int ariel_setsockopt(int d, int level, int name, const void *val, uint32_t len);
int ariel_getsockopt(int d, int level, int name, void *val, uint32_t *len);
int64_t ariel_send(int d, const void *buf, size_t n, int flags);
int64_t ariel_recv(int d, void *buf, size_t n, int flags);
int64_t ariel_sendto(int d, const void *buf, size_t n, int flags, const void *addr, uint32_t len);
int64_t ariel_recvfrom(int d, void *buf, size_t n, int flags, void *addr, uint32_t *len);
struct bmsghdr { void *name; uint32_t namelen; struct iovec *iov; int iovlen; void *control; uint32_t controllen; int flags; };
int64_t ariel_sendmsg(int d, const struct bmsghdr *m, int flags);
int64_t ariel_recvmsg(int d, struct bmsghdr *m, int flags);
int ariel_select(int nfds, void *r, void *w, void *x, const void *timeout);
struct bpollfd { int fd; short events, revents; };
int ariel_poll(struct bpollfd *fds, unsigned nfds, int timeout);
int ariel_fcntl(int d, int cmd, intptr_t arg);
int ariel_ioctl(int d, uint64_t request, void *arg);
const char *ariel_inet_ntop(int family, const void *src, char *dst, uint32_t size);
int ariel_inet_pton(int family, const char *src, void *dst);
int ariel_tcgetattr(int d, void *attr);
int ariel_close(int d);

static int g_bad, g_checks;
static int expect(const char *what, long long got, long long want)
{
	g_checks++;
	if (got == want)
		return 1;
	printf("[bad] %s: got %#llx, want %#llx\n", what, (unsigned long long)got, (unsigned long long)want);
	g_bad++;
	return 0;
}
static int err(void) { return ariel_thread()->errno_bsd; }

/* a FreeBSD sockaddr_in: {len 16, family 2, port (network order), address (network order)} */
static void sin_b(uint8_t a[16], uint32_t ip, uint16_t port)
{
	memset(a, 0, 16);
	a[0] = 16, a[1] = 2;
	a[2] = (uint8_t)(port >> 8), a[3] = (uint8_t)port;
	a[4] = (uint8_t)(ip >> 24), a[5] = (uint8_t)(ip >> 16), a[6] = (uint8_t)(ip >> 8), a[7] = (uint8_t)ip;
}

/* The host's own answer to a UDP connect to ip:9 (no packet leaves: a UDP connect only picks a
 * route): 0, or the FreeBSD errno of the host's failure (ENETUNREACH 101 -> 51) */
static int host_udp_connect(uint32_t ip)
{
	int d = socket(AF_INET, SOCK_DGRAM, 0);
	struct sockaddr_in s = { .sin_family = AF_INET, .sin_port = htons(9), .sin_addr.s_addr = htonl(ip) };
	int r = connect(d, (struct sockaddr *)&s, sizeof s) ? errno : 0;
	close(d);
	return r == 0 ? 0 : r == ENETUNREACH ? 51 : -r;
}

/* the host's first IPv4 address that is not loopback, 0 if it has none (a container with
 * --network none) */
static uint32_t host_own_ip(void)
{
	struct ifaddrs *l, *i;
	uint32_t ip = 0;
	if (getifaddrs(&l))
		return 0;
	for (i = l; i && !ip; i = i->ifa_next)
		if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET) {
			uint32_t v = ntohl(((struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr);
			if ((v >> 24) != 127)
				ip = v;
		}
	freeifaddrs(l);
	return ip;
}

/* The host's own answer to joining ff02::1:3 with interface 0 (the route to the group picks the
 * interface; a container with no IPv6 route has none): 0, or the FreeBSD errno Ariel must give
 * (Linux ENODEV -> EADDRNOTAVAIL 49), or -errno for anything else */
static int host_join6(void)
{
	int d = socket(AF_INET6, SOCK_DGRAM, 0);
	struct ipv6_mreq m;
	memset(&m, 0, sizeof m);
	m.ipv6mr_multiaddr.s6_addr[0] = 0xff, m.ipv6mr_multiaddr.s6_addr[1] = 0x02;
	m.ipv6mr_multiaddr.s6_addr[13] = 1, m.ipv6mr_multiaddr.s6_addr[15] = 3;
	int r = setsockopt(d, IPPROTO_IPV6, IPV6_ADD_MEMBERSHIP, &m, sizeof m) ? errno : 0;
	close(d);
	return r == 0 ? 0 : r == ENODEV ? 49 : -r;
}

static int stops(int which)
{
	fflush(stdout);
	pid_t p = fork();
	if (p == 0) {
		int d = ariel_socket(2, 1, 0), v = 1;
		uint8_t buf[4];
		switch (which) {
		case 0: ariel_setsockopt(d, 0xffff, 0x1009, &v, 4); break;     /* SO_LABEL: not in the table */
		case 1: ariel_send(d, buf, 1, 0x100); break;                    /* MSG_EOF */
		case 2: ariel_ioctl(d, 0x80046366ull, &v); break;               /* a 'c' device request */
		case 3: ariel_socket(2, 3, 0); break;                           /* raw */
		case 4: ariel_fcntl(d, 12, 0); break;                           /* F_SETLK */
		case 5: ariel_getsockopt(d, 0xffff, 0x0800, &v, (uint32_t *)&v); break;  /* SO_NOSIGPIPE back */
		case 8: case 9: {                                               /* an interface index */
			int u6 = ariel_socket(28, 2, 0);
			uint8_t mr[20] = { 0 };
			mr[15] = 1, mr[16] = 1;                                 /* ::1, not multicast */
			if (which == 8)
				ariel_setsockopt(u6, 41, 9, &v, 4);             /* IPV6_MULTICAST_IF 1 */
			else
				ariel_setsockopt(u6, 41, 12, mr, 20);           /* JOIN on 1: the index first */
			break;
		}
		case 6: case 7: {                                               /* control data, out and in */
			struct iovec iv = { buf, 1 };
			struct bmsghdr m = { .iov = &iv, .iovlen = 1, .control = buf, .controllen = 4 };
			if (which == 6)
				ariel_sendmsg(d, &m, 0);
			else
				ariel_recvmsg(d, &m, 0);
			break;
		}
		}
		_exit(0);
	}
	int st = 0;
	waitpid(p, &st, 0);
	return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

int main(void)
{
	setvbuf(stdout, NULL, _IOLBF, 0);

	/* 1. families and types: AF_INET / AF_INET6 / AF_UNIX; others EAFNOSUPPORT 47; an unknown type
	 * EPROTONOSUPPORT 43; AF_INET6 starts V6ONLY (FreeBSD's default) */
	expect("socket(17): EAFNOSUPPORT", ariel_socket(17, 1, 0) == -1 && err() == 47, 1);
	expect("socket type 9: EPROTONOSUPPORT", ariel_socket(2, 9, 0) == -1 && err() == 43, 1);
	int s6 = ariel_socket(28, 2, 0);
	expect("socket(AF_INET6, DGRAM)", s6 >= 0, 1);
	int v = 0;
	uint32_t vl = 4;
	expect("AF_INET6 starts V6ONLY", ariel_getsockopt(s6, 41, 27, &v, &vl) == 0 && v == 1 && vl == 4, 1);
	ariel_close(s6);
	int nb = ariel_socket(2, 1 | 0x20000000 | 0x10000000, 0);           /* SOCK_NONBLOCK | SOCK_CLOEXEC */
	expect("SOCK_NONBLOCK: F_GETFL has O_NONBLOCK 4, O_RDWR 2", ariel_fcntl(nb, 3, 0), 6);
	expect("SOCK_CLOEXEC: F_GETFD 1", ariel_fcntl(nb, 1, 0), 1);
	expect("SO_TYPE: SOCK_STREAM 1", (vl = 4, ariel_getsockopt(nb, 0xffff, 0x1008, &v, &vl)) == 0 && v == 1, 1);
	ariel_close(nb);

	/* 2. a TCP round trip on loopback: listen on INADDR_ANY (it stays 0.0.0.0), connect to
	 * 127.0.0.1, accept, names in FreeBSD's form */
	int ls = ariel_socket(2, 1, 0);
	v = 1;
	expect("SO_REUSEADDR", ariel_setsockopt(ls, 0xffff, 4, &v, 4), 0);
	uint8_t a[32], b[32];
	sin_b(a, 0, 0);
	expect("bind INADDR_ANY:0", ariel_bind(ls, a, 16), 0);
	uint32_t al = sizeof b;
	expect("getsockname", ariel_getsockname(ls, b, &al), 0);
	expect("the name: len 16, AF_INET 2, 0.0.0.0 (the bind stays on every interface)",
	       al == 16 && b[0] == 16 && b[1] == 2 && b[4] == 0 && b[5] == 0 && b[7] == 0, 1);
	uint16_t port = (uint16_t)(b[2] << 8 | b[3]);
	expect("a port given", port != 0, 1);
	al = 8;
	expect("getsockname, 8 bytes asked: 8 copied, 8 answered", ariel_getsockname(ls, b, &al) == 0 && al == 8, 1);
	expect("listen", ariel_listen(ls, 4), 0);
	expect("SO_ACCEPTCONN on the listener: FreeBSD's bit 0x2, 4 bytes",
	       (vl = 4, ariel_getsockopt(ls, 0xffff, 0x2, &v, &vl)) == 0 && v == 2 && vl == 4, 1);
	int cs = ariel_socket(2, 1, 0);
	sin_b(a, 0x7f000001u, port);
	expect("connect 127.0.0.1", ariel_connect(cs, a, 16), 0);
	al = sizeof b;
	int ss = ariel_accept(ls, b, &al);
	expect("accept", ss >= 0, 1);
	expect("the peer in FreeBSD's form", al == 16 && b[0] == 16 && b[1] == 2 && b[4] == 127, 1);
	v = 1;
	expect("TCP_NODELAY", ariel_setsockopt(cs, 6, 1, &v, 4), 0);
	v = 30;
	expect("TCP_KEEPIDLE (0x100)", ariel_setsockopt(cs, 6, 0x100, &v, 4), 0);
	/* TCP_MAXSEG shares SO_ACCEPTCONN's number 2 at another level: neither read only nor a bit */
	v = 1000;
	expect("TCP_MAXSEG 1000 set (not SO_ACCEPTCONN's ENOPROTOOPT)", ariel_setsockopt(cs, 6, 2, &v, 4), 0);
	expect("TCP_MAXSEG read: a size, not SO_ACCEPTCONN's bit",
	       (v = 0, vl = 4, ariel_getsockopt(cs, 6, 2, &v, &vl)) == 0 && v > 2, 1);
	expect("send 5", ariel_send(cs, "hello", 5, 0), 5);
	char rb[16] = { 0 };
	expect("recv with MSG_PEEK (2): 5", ariel_recv(ss, rb, sizeof rb, 2), 5);
	expect("recv: 5, the bytes", ariel_recv(ss, rb, sizeof rb, 0) == 5 && !memcmp(rb, "hello", 5), 1);
	expect("recv MSG_DONTWAIT (0x80) on an empty stream: EAGAIN 35",
	       ariel_recv(ss, rb, sizeof rb, 0x80) == -1 && err() == 35, 1);
	int nread = -1;
	ariel_send(cs, "abc", 3, 0);
	usleep(10000);
	expect("FIONREAD 0x4004667f: 3", ariel_ioctl(ss, 0x4004667full, &nread) == 0 && nread == 3, 1);

	/* select / poll: readable after the send */
	uint64_t rs[16] = { 0 };
	rs[ss / 64] |= 1ull << (ss % 64);
	int64_t tv[2] = { 1, 0 };
	expect("select: 1 readable", ariel_select(ss + 1, rs, NULL, NULL, tv), 1);
	expect("select: the bit kept", (rs[ss / 64] >> (ss % 64)) & 1, 1);
	expect("select: the timeout left as it was", tv[0] == 1 && tv[1] == 0, 1);
	int64_t badtv[2] = { 0, 1000000 };
	expect("select: 1000000 us EINVAL", ariel_select(1, NULL, NULL, NULL, badtv) == -1 && err() == 22, 1);
	struct bpollfd pf[2] = { { ss, 0x1 | 0x40, 0 }, { cs, 0x4, 0 } };
	expect("poll: 2 ready", ariel_poll(pf, 2, 1000), 2);
	expect("poll: IN | RDNORM on the server", pf[0].revents, 0x41);
	expect("poll: OUT on the client (Linux's WRNORM folded into 4)", pf[1].revents, 0x4);
	expect("poll: a timeout of -2 EINVAL", ariel_poll(pf, 1, -2) == -1 && err() == 22, 1);
	expect("tcgetattr on an internet socket: EADDRNOTAVAIL 49", ariel_tcgetattr(ss, rb) == -1 && err() == 49, 1);

	/* shutdown and the peer's end */
	expect("shutdown SHUT_WR", ariel_shutdown(cs, 1), 0);
	ariel_recv(ss, rb, sizeof rb, 0);
	expect("recv after the peer's shutdown: 0", ariel_recv(ss, rb, sizeof rb, 0), 0);
	ariel_close(ss);
	usleep(10000);
	expect("send to a closed peer: EPIPE 32 or ECONNRESET 54, no SIGPIPE", (ariel_send(cs, "x", 1, 0),
	       ariel_send(cs, "x", 1, 0)) == -1 && (err() == 32 || err() == 54), 1);
	ariel_close(cs);

	/* 3. the board's network: a UDP connect to 192.0.2.1 (TEST-NET-1, RFC 5737) answers what the
	 * host answers (0 with a default route, ENETUNREACH 51 without one); bind 192.0.2.5, an address
	 * the host does not have, the host's EADDRNOTAVAIL 49; a short address EINVAL; null EFAULT;
	 * past 255 ENAMETOOLONG */
	int host = host_udp_connect(0xc0000201u);
	printf("[ksocket] the host's UDP connect to 192.0.2.1: %d (%s)\n", host,
	       host == 0 ? "a default route" : host == 51 ? "no route" : "other");
	int uc = ariel_socket(2, 2, 0);
	sin_b(a, 0xc0000201u, 9);
	int got = ariel_connect(uc, a, 16) ? err() : 0;
	expect("UDP connect 192.0.2.1: the host's answer, no refusal of Ariel's", got, host);
	ariel_close(uc);
	cs = ariel_socket(2, 1, 0);
	sin_b(a, 0xc0000205u, 0);
	expect("bind 192.0.2.5: EADDRNOTAVAIL", ariel_bind(cs, a, 16) == -1 && err() == 49, 1);
	expect("bind with 8 bytes: EINVAL", ariel_bind(cs, a, 8) == -1 && err() == 22, 1);
	expect("connect null: EFAULT", ariel_connect(cs, NULL, 16) == -1 && err() == 14, 1);
	expect("connect 300 bytes: ENAMETOOLONG", ariel_connect(cs, a, 300) == -1 && err() == 63, 1);
	sin_b(a, 0x7f000001u, port);
	expect("connect to the closed listener's port: ECONNREFUSED 61",
	       (ariel_close(ls), ariel_connect(cs, a, 16)) == -1 && err() == 61, 1);
	ariel_close(cs);
	int us = ariel_socket(2, 2, 0);

	/* UDP on loopback, with the address back */
	sin_b(a, 0, 0);
	ariel_bind(us, a, 16);
	al = sizeof b;
	ariel_getsockname(us, b, &al);
	int us2 = ariel_socket(2, 2, 0);
	expect("sendto 127.0.0.1", ariel_sendto(us2, "dgram", 5, 0, b, 16), 5);
	al = sizeof a;
	memset(a, 0xee, sizeof a);
	expect("recvfrom: 5", ariel_recvfrom(us, rb, sizeof rb, 0, a, &al), 5);
	expect("recvfrom: the sender, 16 bytes, AF_INET, 127.0.0.1", al == 16 && a[0] == 16 && a[1] == 2 && a[4] == 127, 1);
	/* the socket bound on 0.0.0.0 is reached on the host's own address too (not only loopback) */
	uint32_t own = host_own_ip();
	if (own) {
		uint8_t o[16];
		sin_b(o, own, (uint16_t)(b[2] << 8 | b[3]));
		expect("sendto the host's own address", ariel_sendto(us2, "own", 3, 0, o, 16), 3);
		al = sizeof a;
		expect("recvfrom (DONTWAIT): 3, the bytes", ariel_recvfrom(us, rb, sizeof rb, 0x80, a, &al) == 3 &&
		       !memcmp(rb, "own", 3), 1);
	} else {
		printf("[ksocket] the host has no address past loopback: the own-address check skipped\n");
	}

	/* sendmsg / recvmsg (lot 10): FreeBSD's 48-byte msghdr, scattered buffers as title A's
	 * socket layer sends them (flags MSG_NOSIGNAL 0x20000), the sender back, TRUNC in the flags */
	struct iovec gv[2] = { { (void *)"sca", 3 }, { (void *)"tter", 4 } };
	struct bmsghdr mh;
	memset(&mh, 0, sizeof mh);
	mh.name = b, mh.namelen = 16, mh.iov = gv, mh.iovlen = 2;
	expect("sendmsg two buffers to 127.0.0.1: 7", ariel_sendmsg(us2, &mh, 0x20000), 7);
	char r1[4] = { 0 }, r2[8] = { 0 };
	struct iovec rv[2] = { { r1, 2 }, { r2, 8 } };
	memset(&mh, 0xee, sizeof mh);
	memset(a, 0, sizeof a);
	mh.name = a, mh.namelen = sizeof a, mh.iov = rv, mh.iovlen = 2, mh.control = NULL, mh.controllen = 0;
	expect("recvmsg into 2 + 8: 7", ariel_recvmsg(us, &mh, 0), 7);
	expect("recvmsg scattered: \"sc\" + \"atter\"", !memcmp(r1, "sc", 2) && !memcmp(r2, "atter", 5), 1);
	expect("recvmsg: the sender, 16 bytes, 127.0.0.1", mh.namelen == 16 && a[0] == 16 && a[1] == 2 && a[4] == 127, 1);
	expect("recvmsg: controllen 0, flags 0", mh.controllen == 0 && mh.flags == 0, 1);
	gv[0].iov_len = 3, gv[1].iov_len = 4;
	memset(&mh, 0, sizeof mh);
	mh.name = b, mh.namelen = 16, mh.iov = gv, mh.iovlen = 2;
	ariel_sendmsg(us2, &mh, 0);
	struct iovec small = { r1, 4 };
	memset(&mh, 0, sizeof mh);
	mh.iov = &small, mh.iovlen = 1;
	expect("recvmsg 7 into 4: 4", ariel_recvmsg(us, &mh, 0x80), 4);
	expect("recvmsg truncated: flags DONTWAIT 0x80 | TRUNC 0x10, namelen 0", mh.flags == 0x90 && mh.namelen == 0, 1);
	memset(&mh, 0, sizeof mh);
	mh.iov = gv, mh.iovlen = 1025;
	expect("sendmsg 1025 buffers: EMSGSIZE 40", ariel_sendmsg(us2, &mh, 0) == -1 && err() == 40, 1);
	mh.iovlen = -1;
	expect("recvmsg -1 buffers: EMSGSIZE 40", ariel_recvmsg(us, &mh, 0) == -1 && err() == 40, 1);
	struct iovec huge[2] = { { r1, (size_t)SSIZE_MAX }, { r2, 8 } };
	mh.iov = huge, mh.iovlen = 2;
	expect("sendmsg past SSIZE_MAX: EINVAL", ariel_sendmsg(us2, &mh, 0) == -1 && err() == 22, 1);
	if (own) {
		sin_b(a, own, (uint16_t)(b[2] << 8 | b[3]));
		memset(&mh, 0, sizeof mh);
		mh.name = a, mh.namelen = 16, mh.iov = gv, mh.iovlen = 2;
		expect("sendmsg to the host's own address: 7", ariel_sendmsg(us2, &mh, 0), 7);
		expect("and received", ariel_recv(us, r2, sizeof r2, 0x80), 7);
	}
	expect("sendmsg null header: EFAULT", ariel_sendmsg(us2, NULL, 0) == -1 && err() == 14, 1);
	int mp[2] = { -1, -1 };
	ariel_socketpair(1, 1, 0, mp);
	memset(&mh, 0, sizeof mh);
	mh.iov = gv, mh.iovlen = 2;
	ariel_sendmsg(mp[0], &mh, 0);
	memset(a, 0xee, sizeof a);
	memset(&mh, 0, sizeof mh);
	mh.name = a, mh.namelen = sizeof a, mh.iov = rv, mh.iovlen = 2;
	expect("recvmsg on a stream: 7, namelen 0", ariel_recvmsg(mp[1], &mh, 0) == 7 && mh.namelen == 0, 1);
	ariel_close(mp[0]), ariel_close(mp[1]);
	ariel_close(us), ariel_close(us2);

	/* 4. socketpair: AF_UNIX STREAM with CLOEXEC | NONBLOCK (title H's 0x30000001); AF_INET
	 * EOPNOTSUPP 45; a protocol EPROTONOSUPPORT; the local socket's terminal answer EOPNOTSUPP */
	int sv[2] = { -1, -1 };
	expect("socketpair(AF_UNIX, 0x30000001)", ariel_socketpair(1, 0x30000001, 0, sv), 0);
	expect("the pair non-blocking and close-on-exec", ariel_fcntl(sv[0], 3, 0) == 6 && ariel_fcntl(sv[1], 1, 0) == 1, 1);
	expect("the pair carries bytes", ariel_send(sv[0], "p", 1, 0) == 1 && ariel_recv(sv[1], rb, 4, 0) == 1 && rb[0] == 'p', 1);
	al = sizeof b;
	expect("an unnamed local name: {16, AF_LOCAL}", ariel_getsockname(sv[0], b, &al) == 0 && al == 16 && b[0] == 16 && b[1] == 1, 1);
	expect("tcgetattr on a local socket: EOPNOTSUPP 45", ariel_tcgetattr(sv[0], rb) == -1 && err() == 45, 1);
	ariel_close(sv[0]), ariel_close(sv[1]);
	expect("socketpair(AF_INET): EOPNOTSUPP", ariel_socketpair(2, 1, 0, sv) == -1 && err() == 45, 1);
	expect("socketpair protocol 6: EPROTONOSUPPORT", ariel_socketpair(1, 1, 6, sv) == -1 && err() == 43, 1);

	/* 5. fcntl on a file; FIONBIO 0x8004667e; the console's 0x1200 switch; options read only */
	int fd = open("/dev/null", O_RDWR);
	expect("F_GETFL on a file: O_RDWR 2", ariel_fcntl(fd, 3, 0), 2);
	expect("F_SETFL O_NONBLOCK | O_APPEND (0xc)", ariel_fcntl(fd, 4, 0xc), 0);
	expect("F_GETFL: 2 | 4 | 8", ariel_fcntl(fd, 3, 0), 0xe);
	int dup = ariel_fcntl(fd, 17, 100);
	expect("F_DUPFD_CLOEXEC 17 from 100", dup >= 100 && ariel_fcntl(dup, 1, 0) == 1, 1);
	expect("an unknown command 99: EINVAL", ariel_fcntl(fd, 99, 0) == -1 && err() == 22, 1);
	expect("tcgetattr on /dev/null: ENOTTY 25", ariel_tcgetattr(fd, rb) == -1 && err() == 25, 1);
	close(dup), close(fd);
	int t = ariel_socket(2, 1, 0);
	v = 1;
	expect("FIONBIO 1", ariel_ioctl(t, 0x8004667eull, &v), 0);
	expect("non-blocking after FIONBIO", ariel_fcntl(t, 3, 0) & 4, 4);
	v = 0;
	expect("the 0x1200 switch, off", ariel_setsockopt(t, 0xffff, 0x1200, &v, 4), 0);
	expect("blocking after it", ariel_fcntl(t, 3, 0) & 4, 0);
	expect("set SO_ERROR: ENOPROTOOPT 42", ariel_setsockopt(t, 0xffff, 0x1007, &v, 4) == -1 && err() == 42, 1);
	expect("SO_ACCEPTCONN before listen: 0", (vl = 4, ariel_getsockopt(t, 0xffff, 0x2, &v, &vl)) == 0 && v == 0, 1);
	{       /* title E's call: an AF_INET6 datagram socket, non-blocking, then SO_ACCEPTCONN set */
		int u6 = ariel_socket(28, 2, 0);
		expect("F_SETFL 0x6 on it", ariel_fcntl(u6, 4, 0x6), 0);
		v = 1;
		expect("set SO_ACCEPTCONN: ENOPROTOOPT 42 (read only)",
		       ariel_setsockopt(u6, 0xffff, 0x2, &v, 4) == -1 && err() == 42, 1);
		/* FreeBSD's default never reads the value (uipc_socket.c:2681-2686): 2 bytes still
		 * ENOPROTOOPT; without the read-only branch Ariel's length check answers EINVAL 22 */
		expect("set SO_ACCEPTCONN with 2 bytes: ENOPROTOOPT 42, the value not read",
		       ariel_setsockopt(u6, 0xffff, 0x2, &v, 2) == -1 && err() == 42, 1);
		ariel_close(u6);
	}
	{       /* title E's multicast socket (IPv6 datagram): IPV6_MULTICAST_LOOP 11, _IF 9, _JOIN_GROUP 12 */
		int u6 = ariel_socket(28, 2, 0);
		expect("MULTICAST_LOOP starts 1 (in6.h:521)", (vl = 4, ariel_getsockopt(u6, 41, 11, &v, &vl)) == 0 && v == 1, 1);
		v = 0;
		expect("MULTICAST_LOOP 0 and back", ariel_setsockopt(u6, 41, 11, &v, 4) == 0 &&
		       (v = 9, vl = 4, ariel_getsockopt(u6, 41, 11, &v, &vl)) == 0 && v == 0, 1);
		v = 2;
		expect("MULTICAST_LOOP 2: EINVAL", ariel_setsockopt(u6, 41, 11, &v, 4) == -1 && err() == 22, 1);
		int64_t big = 1;
		expect("MULTICAST_LOOP with 8 bytes: EINVAL (exactly a u_int)",
		       ariel_setsockopt(u6, 41, 11, &big, 8) == -1 && err() == 22, 1);
		v = 0;
		expect("MULTICAST_IF 0 and back 0", ariel_setsockopt(u6, 41, 9, &v, 4) == 0 &&
		       (v = 9, vl = 4, ariel_getsockopt(u6, 41, 9, &v, &vl)) == 0 && v == 0, 1);
		uint8_t mr[24] = { 0xff, 0x02 };
		mr[13] = 1, mr[15] = 3;                                         /* ff02::1:3, interface 0 */
		expect("JOIN_GROUP with 19 bytes: EINVAL", ariel_setsockopt(u6, 41, 12, mr, 19) == -1 && err() == 22, 1);
		uint8_t lo[20] = { 0 };
		lo[15] = 1;                                                     /* ::1, not multicast */
		expect("JOIN_GROUP ::1: EINVAL", ariel_setsockopt(u6, 41, 12, lo, 20) == -1 && err() == 22, 1);
		int hj = host_join6();
		printf("[ksocket] the host's join of ff02::1:3 on interface 0: %d%s\n", hj,
		       hj == 49 ? " (no interface: EADDRNOTAVAIL)" : "");
		int got = ariel_setsockopt(u6, 41, 12, mr, 20) ? err() : 0;
		expect("JOIN_GROUP ff02::1:3 on interface 0: the host's answer", got, hj);
		if (hj == 0)
			expect("JOIN_GROUP again: EINVAL (Linux EADDRINUSE)",
			       ariel_setsockopt(u6, 41, 12, mr, 20) == -1 && err() == 22, 1);
		expect("JOIN_GROUP read: ENOPROTOOPT", (vl = 20, ariel_getsockopt(u6, 41, 12, mr, &vl)) == -1 && err() == 42, 1);
		v = 1;
		expect("IP_HDRINCL on IPv6: EINVAL", ariel_setsockopt(u6, 0, 2, &v, 4) == -1 && err() == 22, 1);
		ariel_close(u6);
		int t6 = ariel_socket(28, 1, 0), u4 = ariel_socket(2, 2, 0);
		v = 1;
		expect("MULTICAST_LOOP on IPv6 TCP: EOPNOTSUPP", ariel_setsockopt(t6, 41, 11, &v, 4) == -1 && err() == 45, 1);
		expect("MULTICAST_LOOP on IPv6 TCP with 2 bytes: EOPNOTSUPP before the length",
		       ariel_setsockopt(t6, 41, 11, &v, 2) == -1 && err() == 45, 1);
		expect("MULTICAST_LOOP on IPv4 UDP: EINVAL", ariel_setsockopt(u4, 41, 11, &v, 4) == -1 && err() == 22, 1);
		expect("IP_HDRINCL on IPv4 UDP, 2 bytes: ENOPROTOOPT (the value not read)",
		       ariel_setsockopt(u4, 0, 2, &v, 2) == -1 && err() == 42, 1);
		expect("IP_HDRINCL read on IPv4 UDP: ENOPROTOOPT", (vl = 4, ariel_getsockopt(u4, 0, 2, &v, &vl)) == -1 && err() == 42, 1);
		ariel_close(t6), ariel_close(u4);
	}
	expect("an int option with 2 bytes: EINVAL", ariel_setsockopt(t, 0xffff, 4, &v, 2) == -1 && err() == 22, 1);
	int64_t tmo[2] = { 2, 500000 }, tmo2[2] = { 0, 0 };
	vl = 16;
	expect("SO_RCVTIMEO 2.5 s and back", ariel_setsockopt(t, 0xffff, 0x1006, tmo, 16) == 0 &&
	       ariel_getsockopt(t, 0xffff, 0x1006, tmo2, &vl) == 0 && tmo2[0] == 2 && tmo2[1] == 500000 && vl == 16, 1);
	v = 1;
	expect("IP_DONTFRAG 67 and IP_RECVDSTADDR 7 taken", ariel_setsockopt(t, 0, 67, &v, 4) == 0 &&
	       ariel_setsockopt(t, 0, 7, &v, 4) == 0, 1);
	int pmtu = -1;
	socklen_t pl = sizeof pmtu;
	getsockopt(t, IPPROTO_IP, IP_MTU_DISCOVER, &pmtu, &pl);
	expect("IP_DONTFRAG on: the host's IP_PMTUDISC_DO", pmtu, IP_PMTUDISC_DO);
	v = 0;
	ariel_setsockopt(t, 0, 67, &v, 4);
	getsockopt(t, IPPROTO_IP, IP_MTU_DISCOVER, &pmtu, &pl);
	expect("IP_DONTFRAG off: IP_PMTUDISC_WANT", pmtu, IP_PMTUDISC_WANT);
	expect("SO_ERROR: 0", (vl = 4, ariel_getsockopt(t, 0xffff, 0x1007, &v, &vl)) == 0 && v == 0, 1);
	ariel_close(t);

	/* 6. the address text: 2 / 28 only (EAFNOSUPPORT), ntop's room ENOSPC 28 */
	uint8_t ip[16];
	char txt[64];
	expect("pton 127.0.0.1", ariel_inet_pton(2, "127.0.0.1", ip) == 1 && ip[0] == 127 && ip[3] == 1, 1);
	expect("pton ::1 (28)", ariel_inet_pton(28, "::1", ip) == 1 && ip[15] == 1, 1);
	expect("pton a bad text: 0", ariel_inet_pton(2, "1.2.3", ip), 0);
	expect("pton family 10 (Linux's AF_INET6): EAFNOSUPPORT", ariel_inet_pton(10, "::1", ip) == -1 && err() == 47, 1);
	expect("ntop ::1", ariel_inet_ntop(28, ip, txt, sizeof txt) && !strcmp(txt, "::1"), 1);
	ip[0] = 10, ip[1] = 20, ip[2] = 30, ip[3] = 40;
	expect("ntop 10.20.30.40", ariel_inet_ntop(2, ip, txt, sizeof txt) && !strcmp(txt, "10.20.30.40"), 1);
	expect("ntop into 4 bytes: ENOSPC", ariel_inet_ntop(2, ip, txt, 4) == NULL && err() == 28, 1);
	/* the rest of dst: zeroed up to size for family 28, untouched for family 2 (title E's
	 * libScePosix inet_ntop is this function) */
	{
		uint8_t lo6[16] = { [15] = 1 };
		char wide[80];
		int zero = 1, kept = 1;
		memset(wide, 'Z', sizeof wide);
		expect("ntop ::1 into 46 of 80", ariel_inet_ntop(28, lo6, wide, 46) == wide && !strcmp(wide, "::1"), 1);
		for (int i = 4; i < 46; i++)
			zero &= wide[i] == 0;
		for (int i = 46; i < 80; i++)
			kept &= wide[i] == 'Z';
		expect("  bytes 4..45 are zero", zero, 1);
		expect("  bytes 46..79 are untouched", kept, 1);
		memset(wide, 'Z', sizeof wide);
		expect("ntop ::1 into exactly 4", ariel_inet_ntop(28, lo6, wide, 4) == wide && wide[3] == 0 && wide[4] == 'Z', 1);
		memset(wide, 'Z', sizeof wide);
		expect("ntop ::1 into 3: ENOSPC", ariel_inet_ntop(28, lo6, wide, 3) == NULL && err() == 28, 1);
		expect("  the refused dst is untouched", wide[0] == 'Z' && wide[1] == 'Z' && wide[2] == 'Z', 1);
		memset(wide, 'Z', sizeof wide);
		kept = 1;
		expect("ntop 10.20.30.40 into 64 of 80", ariel_inet_ntop(2, ip, wide, 64) == wide && !strcmp(wide, "10.20.30.40"), 1);
		for (int i = 12; i < 80; i++)
			kept &= wide[i] == 'Z';
		expect("  family 2: bytes 12..79 are untouched", kept, 1);
		/* control: the host's inet_ntop leaves the tail, so the zero check sees a missing fill */
		memset(wide, 'Z', sizeof wide);
		inet_ntop(AF_INET6, lo6, wide, 46);
		expect("control: the host's ntop leaves byte 4", wide[4], 'Z');
	}

	/* 7. what is not translated stops */
	expect("an unknown socket option stops", stops(0), 7);
	expect("MSG_EOF stops", stops(1), 7);
	expect("a device ioctl request stops", stops(2), 7);
	expect("a raw socket stops", stops(3), 7);
	expect("F_SETLK stops", stops(4), 7);
	expect("reading back SO_NOSIGPIPE stops", stops(5), 7);
	expect("sendmsg with control data stops", stops(6), 7);
	expect("recvmsg with a control buffer stops", stops(7), 7);
	expect("MULTICAST_IF with an interface index stops", stops(8), 7);
	expect("JOIN_GROUP with an interface index stops", stops(9), 7);

	/* control: the UDP connect to 192.0.2.1 expected to answer the other way than the host does
	 * must fail */
	int before = g_bad;
	printf("[ksocket] control (must fail):\n");
	uc = ariel_socket(2, 2, 0);
	sin_b(a, 0xc0000201u, 9);
	got = ariel_connect(uc, a, 16) ? err() : 0;
	expect("control: UDP connect 192.0.2.1 answers the other way", got, host == 0 ? 51 : 0);
	ariel_close(uc);
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[ksocket] control failed as it must\n");
	} else {
		printf("[bad] control: a wrong expectation was not seen\n");
		g_bad = before + 1;
	}

	/* control 2 (lot 10): read recvmsg's flags at Linux's offset (+48, msghdr of 56 bytes) instead
	 * of FreeBSD's (+44): a truncated datagram's TRUNC must not be seen there */
	before = g_bad;
	printf("[ksocket] control 2 (must fail):\n");
	int u1 = ariel_socket(2, 2, 0), u2 = ariel_socket(2, 2, 0);
	sin_b(a, 0, 0);
	ariel_bind(u1, a, 16);
	al = sizeof b;
	ariel_getsockname(u1, b, &al);
	ariel_sendto(u2, "control", 7, 0, b, 16);
	uint8_t raw[56];
	memset(raw, 0, sizeof raw);
	char cb[2];
	struct iovec cv = { cb, 2 };
	struct bmsghdr *cm = (struct bmsghdr *)raw;
	cm->iov = &cv, cm->iovlen = 1;
	ariel_recvmsg(u1, cm, 0);
	int linux_flags;
	memcpy(&linux_flags, raw + 48, 4);
	expect("control 2: TRUNC at Linux's msg_flags offset", linux_flags & 0x10, 0x10);
	ariel_close(u1), ariel_close(u2);
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[ksocket] control 2 failed as it must\n");
	} else {
		printf("[bad] control 2: a wrong expectation was not seen\n");
		g_bad = before + 1;
	}
	/* control 3: SO_ACCEPTCONN read back as Linux answers it (1) instead of FreeBSD's bit (0x2)
	 * must fail on a listener */
	before = g_bad;
	printf("[ksocket] control 3 (must fail):\n");
	int l3 = ariel_socket(2, 1, 0);
	sin_b(a, 0x7f000001u, 0);
	ariel_bind(l3, a, 16);
	ariel_listen(l3, 1);
	v = -1, vl = 4;
	ariel_getsockopt(l3, 0xffff, 0x2, &v, &vl);
	expect("control 3: SO_ACCEPTCONN is Linux's 1", v, 1);
	ariel_close(l3);
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[ksocket] control 3 failed as it must\n");
	} else {
		printf("[bad] control 3: a wrong expectation was not seen\n");
		g_bad = before + 1;
	}
	/* control 4: IPV6_MULTICAST_LOOP on an IPv6 TCP socket answered as Linux does (taken, 0)
	 * instead of FreeBSD's EOPNOTSUPP must fail */
	before = g_bad;
	printf("[ksocket] control 4 (must fail):\n");
	int t4 = ariel_socket(28, 1, 0);
	v = 1;
	expect("control 4: MULTICAST_LOOP on TCP taken as Linux takes it", ariel_setsockopt(t4, 41, 11, &v, 4), 0);
	ariel_close(t4);
	if (g_bad == before + 1) {
		g_bad = before;
		printf("[ksocket] control 4 failed as it must\n");
	} else {
		printf("[bad] control 4: a wrong expectation was not seen\n");
		g_bad = before + 1;
	}
	printf("[ksocket] %d checks, %d bad\n", g_checks, g_bad);
	return g_bad ? 1 : 0;
}
