/* Sockets, shared by the local ones (ipc.c) and the network (net.c).
 * A connection over the network looks like a local one: the program's socket has a partner, whose queue holds what is to be
 * sent until the other side has it. Behind the partner stands a Tcb instead of a program. */
#ifndef SOCK_H
#define SOCK_H
#include "k.h"
enum { SOCKBUF = 262144, SOCKMSG = 1024 };      /* so many bytes, and so many messages, wait in one socket */
typedef struct Msg { List l; u32 len, off; u32 nf; File *f[28]; i32 cred[3]; struct Sock *from; char *name; u32 nlen; u8 d[]; } Msg;
typedef struct Sock { int type, ref, fam; bool taken, reuse; List q; u32 qlen, qn; struct Sock *peer; Wq wq; bool listening, shut_r, shut_w, closed, passcred, connected; List pend; int backlog, npend; List pl; char *name; u32 namelen; Node *node; i32 cred[3]; u64 act; int err; struct Sock *dst; List all; struct Tcb *net; bool connecting; u32 rip; u16 rport; } Sock;
extern List socks; Sock *sk_new(int type); void sk_put(Sock *); void msg_free(Msg *);
i64 tcp_connect(Sock *, u32 ip, u16 port); void tcp_kick(Sock *partner); void tcp_room(Sock *partner); i64 udp_send(Sock *, u32 ip, u16 port, const u8 *d, u32 n);
Sock *sock_of(File *); void net_cut(Sock *partner); i64 net_ioctl(u32 c, u64 a); extern u32 net_ip; bool net_up(void);
#endif
