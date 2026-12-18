/* vsock: the few socket calls v4send and v4recv need, on AmigaOS (bsdsocket.library), POSIX and
 * Windows (Winsock). Blocking sockets; every read waits first, with a time limit, so a peer that
 * vanishes cannot hang the program, and on the Amiga Ctrl-C stops the wait. */
#ifndef VSOCK_H
#define VSOCK_H

#include <stdint.h>

#ifdef _WIN32
#include <winsock2.h>
typedef SOCKET vsock;
#define VS_BAD INVALID_SOCKET
#else
typedef long vsock;
#define VS_BAD (-1L)
#endif

int vsInit(void);                                   /* 0 ok; -1 no TCP/IP (vsWhy says why) */
const char *vsWhy(void);                            /* the last failure, in words */
vsock vsListen(int port);                           /* TCP, any address */
vsock vsUdp(int port);                              /* UDP bound to the port (0: any), broadcasts allowed */
vsock vsAccept(vsock l, char *peer, int n);         /* the peer's address into peer */
vsock vsConnect(const char *host, int port, int ms);
int vsWait(vsock a, vsock b, int ms);               /* 1 a readable, 2 b readable, 0 time out, -1 stopped or error */
int vsSendAll(vsock s, const void *p, long n);      /* 0 all sent, -1 not */
long vsRecv(vsock s, void *p, long n, int ms);      /* > 0 bytes, 0 the peer closed, -1 error, time out or stopped */
int vsSendTo(vsock s, const void *p, int n, uint32_t addr, int port);   /* addr in host order, 0xffffffff broadcast */
int vsRecvFrom(vsock s, void *p, int n, uint32_t *addr, int *port);
void vsClose(vsock s);
const char *vsAddr(uint32_t a);                     /* dotted; a static buffer */
uint32_t vsResolve(const char *host);               /* host order, 0 unknown */
uint32_t vsMyAddr(void);                            /* this machine's own address (the Amiga), 0 unknown */
#if defined(__amigaos__) || defined(__AMIGA__)
extern unsigned long vsExtraSig;                       /* signals that also wake a wait (a window's), and what answers them */
extern void (*vsExtraFn)(void);
#endif
int vsStopped(void);                                /* 1 the user asked to stop (Amiga: Ctrl-C) */

/* A line and byte reader over a socket. */
typedef struct { vsock s; unsigned char b[16384]; int n, p; } VsReader;
void vsReader(VsReader *r, vsock s);
int vsLine(VsReader *r, char *line, int max, int ms);           /* 1 a line (without the newline), 0 closed, -1 error */
long vsBytes(VsReader *r, void *p, long n, int ms);             /* up to n bytes: > 0, 0 closed, -1 error */
int vsPrintf(vsock s, const char *fmt, ...);                    /* a formatted line, sent whole */

#endif
