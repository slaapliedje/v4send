/* vsock: see vsock.h. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "vsock.h"
#include <signal.h>

#if defined(__amigaos__) || defined(__AMIGA__)
#define VS_AMIGA 1
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/bsdsocket.h>
#include <dos/dos.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
struct Library *SocketBase;
#define ERRNO() Errno()
#define CLOSE(s) CloseSocket(s)
#elif defined(_WIN32)
#include <ws2tcpip.h>
typedef int socklen_t;
#define ERRNO() WSAGetLastError()
#define CLOSE(s) closesocket(s)
#else
#include <errno.h>
#include <netdb.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <fcntl.h>
#define ERRNO() errno
#define CLOSE(s) close((int)(s))
#endif

static char why[200];
static int stopped;

const char *vsWhy(void) { return why; }

static void fail(const char *what)
{
	long e = (long)ERRNO();
	const char *t = "network error";
#ifdef _WIN32
	switch (e) {
	case WSAECONNREFUSED: t = "connection refused (is v4recv running there?)"; break;
	case WSAETIMEDOUT: t = "timed out"; break;
	case WSAEHOSTUNREACH: case WSAENETUNREACH: t = "no route to that machine"; break;
	case WSAECONNRESET: t = "connection reset"; break;
	case WSAEADDRINUSE: t = "address already in use"; break;
	}
#else
	switch (e) {                                        /* the same numbers in bsdsocket and on Linux differ: both are listed */
#ifdef VS_AMIGA
	case 61: t = "connection refused (is v4recv running there?)"; break;
	case 60: t = "timed out"; break;
	case 65: case 51: t = "no route to that machine"; break;
	case 54: t = "connection reset"; break;
	case 32: t = "broken pipe"; break;
	case 48: t = "address already in use"; break;
#else
	case ECONNREFUSED: t = "connection refused (is v4recv running there?)"; break;
	case ETIMEDOUT: t = "timed out"; break;
	case EHOSTUNREACH: case ENETUNREACH: t = "no route to that machine"; break;
	case ECONNRESET: t = "connection reset"; break;
	case EPIPE: t = "broken pipe"; break;
	case EADDRINUSE: t = "address already in use"; break;
#endif
	}
#endif
	snprintf(why, sizeof why, "%s: %s (%ld)", what, t, e);
}

#ifdef VS_AMIGA
static void shut(void) { if (SocketBase) { CloseLibrary(SocketBase); SocketBase = NULL; } }
#endif

int vsInit(void)
{
#ifdef VS_AMIGA
	if (SocketBase) return 0;
	if (!(SocketBase = OpenLibrary((CONST_STRPTR)"bsdsocket.library", 4))) { snprintf(why, sizeof why, "no TCP/IP stack is running (bsdsocket.library)"); return -1; }
	atexit(shut);
#elif defined(_WIN32)
	static int done;
	WSADATA d;
	if (!done && WSAStartup(MAKEWORD(2, 2), &d)) { snprintf(why, sizeof why, "Winsock did not start"); return -1; }
	done = 1;
#endif
#if !defined(VS_AMIGA) && !defined(_WIN32)
	signal(SIGPIPE, SIG_IGN);                           /* the other side going away is an error to report, not a silent end */
#endif
	return 0;
}

#ifdef VS_AMIGA
unsigned long vsExtraSig;
void (*vsExtraFn)(void);
#endif
int vsStopped(void)
{
#ifdef VS_AMIGA
	if (SetSignal(0, SIGBREAKF_CTRL_C) & SIGBREAKF_CTRL_C) stopped = 1;
#endif
	return stopped;
}

static void addr(struct sockaddr_in *a, uint32_t ip, int port)
{
	memset(a, 0, sizeof *a);
#ifdef VS_AMIGA
	a->sin_len = sizeof *a;
#endif
	a->sin_family = AF_INET; a->sin_port = htons((unsigned short)port); a->sin_addr.s_addr = htonl(ip);
}

vsock vsListen(int port)
{
	struct sockaddr_in a;
	int yes = 1;
	vsock s = socket(AF_INET, SOCK_STREAM, 0);
	if (s == VS_BAD) { fail("socket"); return VS_BAD; }
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (void *)&yes, sizeof yes);
	{ int big = 262144; setsockopt(s, SOL_SOCKET, SO_RCVBUF, (void *)&big, sizeof big); }   /* a wide window: the accepted sockets take it */
	addr(&a, 0, port);
	if (bind(s, (struct sockaddr *)&a, sizeof a) < 0 || listen(s, 4) < 0) { char w[32]; snprintf(w, sizeof w, "port %d", port); fail(w); CLOSE(s); return VS_BAD; }
	return s;
}

vsock vsUdp(int port)
{
	struct sockaddr_in a;
	int yes = 1;
	vsock s = socket(AF_INET, SOCK_DGRAM, 0);
	if (s == VS_BAD) { fail("socket"); return VS_BAD; }
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (void *)&yes, sizeof yes);
	setsockopt(s, SOL_SOCKET, SO_BROADCAST, (void *)&yes, sizeof yes);
	addr(&a, 0, port);
	if (bind(s, (struct sockaddr *)&a, sizeof a) < 0) { char w[32]; snprintf(w, sizeof w, "UDP port %d", port); fail(w); CLOSE(s); return VS_BAD; }
	return s;
}

const char *vsAddr(uint32_t a)
{
	static char b[20];
	snprintf(b, sizeof b, "%u.%u.%u.%u", (unsigned)(a >> 24) & 255, (unsigned)(a >> 16) & 255, (unsigned)(a >> 8) & 255, (unsigned)a & 255);
	return b;
}

vsock vsAccept(vsock l, char *peer, int n)
{
	struct sockaddr_in a;
	socklen_t k = sizeof a;
	int yes = 1;
	vsock s = accept(l, (struct sockaddr *)&a, &k);
	if (s == VS_BAD) { fail("accept"); return VS_BAD; }
	if (peer) snprintf(peer, (size_t)n, "%s", vsAddr(ntohl(a.sin_addr.s_addr)));
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (void *)&yes, sizeof yes);
	return s;
}

uint32_t vsResolve(const char *host)
{
	unsigned a, b, c, d;
	struct hostent *h;
	if (sscanf(host, "%u.%u.%u.%u", &a, &b, &c, &d) == 4 && a < 256 && b < 256 && c < 256 && d < 256) return a << 24 | b << 16 | c << 8 | d;
	h = gethostbyname((void *)host);
	if (!h || h->h_addrtype != AF_INET || !h->h_addr_list[0]) return 0;
	return ntohl(((struct in_addr *)h->h_addr_list[0])->s_addr);
}

vsock vsConnect(const char *host, int port, int ms)
{
	struct sockaddr_in a;
	uint32_t ip = vsResolve(host);
	int yes = 1;
	vsock s;
	(void)ms;                                           /* the system's own connect time limit */
	if (!ip) { snprintf(why, sizeof why, "%s: no such machine", host); return VS_BAD; }
	if ((s = socket(AF_INET, SOCK_STREAM, 0)) == VS_BAD) { fail("socket"); return VS_BAD; }
	addr(&a, ip, port);
	if (connect(s, (struct sockaddr *)&a, sizeof a) < 0) { fail(host); CLOSE(s); return VS_BAD; }
	setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (void *)&yes, sizeof yes);
	return s;
}

int vsWait(vsock a, vsock b, int ms)
{
	fd_set r;
	struct timeval tv;
	long n;
	vsock top = a;
	FD_ZERO(&r);
	if (a != VS_BAD) FD_SET(a, &r);
	if (b != VS_BAD) { FD_SET(b, &r); if (b > top || top == VS_BAD) top = b; }
	tv.tv_sec = ms / 1000; tv.tv_usec = (ms % 1000) * 1000;
#ifdef VS_AMIGA
	for (;;) {                                          /* a window's message wakes it too: answered, then it waits again */
		ULONG sig = SIGBREAKF_CTRL_C | vsExtraSig;
		fd_set r2 = r;
		struct timeval t2 = tv;
		n = WaitSelect(top + 1, &r2, NULL, NULL, &t2, &sig);
		if ((sig & vsExtraSig) && vsExtraFn) vsExtraFn();
		if ((sig & SIGBREAKF_CTRL_C) || vsStopped()) { stopped = 1; snprintf(why, sizeof why, "stopped"); return -1; }
		if (n <= 0 && (sig & vsExtraSig)) continue;
		r = r2;
		break;
	}
#else
	n = select((int)top + 1, &r, NULL, NULL, &tv);
#endif
	if (n < 0) { fail("select"); return -1; }
	if (n == 0) return 0;
	if (a != VS_BAD && FD_ISSET(a, &r)) return 1;
	return 2;
}

int vsSendAll(vsock s, const void *p, long n)
{
	const char *c = p;
	while (n > 0) {
		long k = send(s, (void *)c, (int)(n > 65536 ? 65536 : n), 0);
		if (k <= 0) { fail("send"); return -1; }
		c += k; n -= k;
		if (vsStopped()) { snprintf(why, sizeof why, "stopped (Ctrl-C)"); return -1; }
	}
	return 0;
}

long vsRecv(vsock s, void *p, long n, int ms)
{
	long k;
	int w = vsWait(s, VS_BAD, ms);
	if (w == 0) { snprintf(why, sizeof why, "nothing came for %d seconds", ms / 1000); return -1; }
	if (w < 0) return -1;
	k = recv(s, p, (int)n, 0);
	if (k < 0) { fail("recv"); return -1; }
	return k;
}

int vsSendTo(vsock s, const void *p, int n, uint32_t ip, int port)
{
	struct sockaddr_in a;
	addr(&a, ip, port);
	if (sendto(s, (void *)p, n, 0, (struct sockaddr *)&a, sizeof a) < 0) { fail("sendto"); return -1; }
	return 0;
}

int vsRecvFrom(vsock s, void *p, int n, uint32_t *ip, int *port)
{
	struct sockaddr_in a;
	socklen_t k = sizeof a;
	long r = recvfrom(s, p, n, 0, (struct sockaddr *)&a, &k);
	if (r < 0) { fail("recvfrom"); return -1; }
	if (ip) *ip = ntohl(a.sin_addr.s_addr);
	if (port) *port = ntohs(a.sin_port);
	return (int)r;
}

void vsClose(vsock s) { if (s != VS_BAD) CLOSE(s); }

uint32_t vsMyAddr(void)
{
#ifdef VS_AMIGA
	uint32_t a = (uint32_t)gethostid();
	return a == 0xffffffffu ? 0 : a;
#else
	return 0;                                           /* the PC side never needs it */
#endif
}

void vsReader(VsReader *r, vsock s) { r->s = s; r->n = r->p = 0; }

static int fill(VsReader *r, int ms)
{
	long k;
	if (r->p > 0) { memmove(r->b, r->b + r->p, (size_t)(r->n - r->p)); r->n -= r->p; r->p = 0; }
	if (r->n == (int)sizeof r->b) return 1;
	k = vsRecv(r->s, r->b + r->n, (long)sizeof r->b - r->n, ms);
	if (k <= 0) { if (k == 0) snprintf(why, sizeof why, "the other side closed the connection"); return (int)k; }
	r->n += (int)k;
	return 1;
}

int vsLine(VsReader *r, char *line, int max, int ms)
{
	for (;;) {
		int i, f;
		for (i = r->p; i < r->n; i++)
			if (r->b[i] == '\n') {
				int len = i - r->p;
				if (len >= max) len = max - 1;
				memcpy(line, r->b + r->p, (size_t)len); line[len] = 0;
				if (len > 0 && line[len - 1] == '\r') line[len - 1] = 0;
				r->p = i + 1;
				return 1;
			}
		if (r->n - r->p >= (int)sizeof r->b - 1) { snprintf(why, sizeof why, "a line too long"); return -1; }
		if ((f = fill(r, ms)) <= 0) return f;
	}
}

long vsBytes(VsReader *r, void *p, long n, int ms)
{
	long k;
	if (r->p < r->n) {
		k = r->n - r->p; if (k > n) k = n;
		memcpy(p, r->b + r->p, (size_t)k); r->p += (int)k;
		return k;
	}
	k = vsRecv(r->s, p, n, ms);
	if (k == 0) snprintf(why, sizeof why, "the other side closed the connection");
	return k;
}

int vsPrintf(vsock s, const char *fmt, ...)
{
	char b[1200];
	va_list a;
	int n;
	va_start(a, fmt); n = vsnprintf(b, sizeof b - 1, fmt, a); va_end(a);
	if (n < 0 || n >= (int)sizeof b - 1) return -1;
	b[n++] = '\n';
	return vsSendAll(s, b, n);
}
