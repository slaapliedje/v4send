/* The v4send protocol, version 1 (docs/protocol.md has it in words). */
#ifndef PROTO_H
#define PROTO_H

#define V4_PORT 47320               /* TCP for the transfer, UDP for "who is waiting?" */
#define V4_PROTO 1
#define V4_VERSION "0.2.1"
#define V4_ASK "V4SEND? 1"          /* the PC's broadcast */
#define V4_ANSWER "V4RECV! 1"       /* a waiting receiver's answer: V4_ANSWER PORT NAME */
#define V4_LINE 1100                /* longest line */
#define V4_PATH 512                 /* longest path */
#define V4_WAIT 60000               /* ms a side waits for the other mid-transfer */

#endif
