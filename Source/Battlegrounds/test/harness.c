/* Windows test harness for virtport.c: real sockets, a fake game driving the portal reports. */
#include <stdio.h>
typedef unsigned int u32; typedef unsigned char u8; typedef unsigned int size_t_;
#define __stdcall __attribute__((stdcall))
__declspec(dllimport) int __stdcall WSAStartup(unsigned short, void *);
__declspec(dllimport) int __stdcall WSAGetLastError(void);
__declspec(dllimport) unsigned int __stdcall socket(int, int, int);
__declspec(dllimport) int __stdcall bind(unsigned int, const void *, int);
__declspec(dllimport) int __stdcall listen(unsigned int, int);
__declspec(dllimport) unsigned int __stdcall accept(unsigned int, void *, void *);
__declspec(dllimport) int __stdcall recv(unsigned int, void *, int, int);
__declspec(dllimport) int __stdcall send(unsigned int, const void *, int, int);
__declspec(dllimport) int __stdcall closesocket(unsigned int);
__declspec(dllimport) int __stdcall setsockopt(unsigned int, int, int, const void *, int);
__declspec(dllimport) void __stdcall Sleep(u32);
__declspec(dllimport) void *__stdcall CreateThread(void *, size_t_, void *, void *, u32, void *);
__declspec(dllimport) u32 __stdcall GetTickCount(void);
static int err;
static int w_socket(int a, int b, int c) { return (int)socket(a, b, c); }
static int w_bind(int s, const void *a, u32 n) { return bind(s, a, n); }
static int w_listen(int s, int n) { return listen(s, n); }
static int w_accept(int s, void *a, void *b) { return (int)accept(s, a, b); }
static int w_recv(int s, void *b, u32 n, int f) { (void)f; return recv(s, b, n, 0); }
static int w_send(int s, const void *b, u32 n, int f) { (void)f; return send(s, b, n, 0); }
static int w_close(int s) { return closesocket(s); }
static int w_setsockopt(int s, int l, int o, const void *v, u32 n)
{   /* Linux numbers to Winsock: SOL_SOCKET 1, SO_REUSEADDR 2, SO_RCVTIMEO 20, SO_SNDTIMEO 21 (Winsock wants ms) */
    if (l != 1) return setsockopt(s, l, o, v, n);
    if (o == 2) return setsockopt(s, 0xffff, 4, v, n);
    u32 ms = (u32)((const long *)v)[0] * 1000 + (u32)((const long *)v)[1] / 1000;
    return setsockopt(s, 0xffff, o == 20 ? 0x1006 : 0x1005, &ms, 4);
}
static int w_usleep(u32 us) { Sleep(us / 1000); return 0; }
static int *w_errno(void) { err = WSAGetLastError(); return &err; }
struct thr { void *(*f)(void *); void *a; };
static u32 __stdcall thr_main(void *p) { struct thr *t = p; t->f(t->a); return 0; }
static int w_pthread_create(void *th, const void *at, void *(*f)(void *), void *a)
{ (void)th; (void)at; static struct thr t[16]; static int n; t[n].f = f; t[n].a = a; CreateThread(0, 0, thr_main, &t[n++], 0, 0); return 0; }
static int w_clock_gettime(int c, void *ts) { (void)c; u32 ms = GetTickCount(); ((long *)ts)[0] = ms / 1000; ((long *)ts)[1] = (ms % 1000) * 1000000; return 0; }
#define p_socket w_socket
#define p_recv w_recv
#define p_send w_send
#define p_close w_close
#define p_setsockopt w_setsockopt
#define p_usleep w_usleep
#define p_errno w_errno
#define p_pthread_create w_pthread_create
#define bind w_bind
#define listen w_listen
#define accept w_accept
#define clock_gettime w_clock_gettime
#define LOG(...) (printf(__VA_ARGS__), printf("\n"), fflush(stdout))
/* what portalbridge.c provides */
static int verbose = 0;
static int link_state = 1;
static u32 n_sent, n_recv;
static int streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static void hex(char *o, const u8 *b, int n) { static const char h[] = "0123456789abcdef"; for (int i = 0; i < n; i++) { o[2*i] = h[b[i]>>4]; o[2*i+1] = h[b[i]&15]; } o[2*n] = 0; }
struct sockaddr_in { unsigned short fam; unsigned short port; u32 addr; u8 zero[8]; };
static struct ach { char name[32]; u8 pct, done, sent, off; u8 *obj; } ach[64] = {{"combatant", 100, 1}, {"LIVINGLARGE", 50, 0}};
static int n_ach = 2;
static void ach_load(void) {}
static void record_figure(const u8 *b) { LOG("RECORD toy %u", b[0] | b[1] << 8); }
/* the fake game's driver */
static u8 cmds[64][32]; static int ncmd, icmd;
static void cmd(u8 a, u8 b, u8 c, u8 fill) { u8 *o = cmds[ncmd++]; for (int i = 0; i < 32; i++) o[i] = i >= 3 && i < 19 ? fill : 0; o[0] = a; o[1] = b; o[2] = c; }
static u32 drv_reportout(void *buf, u32 n) { (void)n; if (icmd >= ncmd) return 0; for (int i = 0; i < 32; i++) ((u8 *)buf)[i] = cmds[icmd][i]; icmd++; return 32; }
static u32 last_bits = 0xffffffff;
static void drv_reportin(const void *b, u32 n)
{
    (void)n; const u8 *r = b;
    if (r[0] == 'S') { u32 bits = r[1] | r[2] << 8 | r[3] << 16 | (u32)r[4] << 24; if (bits != last_bits) LOG("STATUS %x active %d", bits, r[6]); last_bits = bits; }
    else if (r[0] == 'Q') LOG("Q %02x blk %d first %02x", r[1], r[2], r[3]);
    else if (r[0] == 'W') LOG("W %02x blk %d", r[1], r[2]);
    else LOG("REPLY %c %02x", r[0], r[1]);
}
#include "virtport.c"
int main(void)
{
    u8 wsa[512]; WSAStartup(0x202, wsa);
    vp_start();
    cmd('R', 0, 0, 0); cmd('A', 1, 0, 0);
    vp_pump_out(); vp_pump_in();
    for (int frame = 0;; frame++) {
        if (frame % 50 == 25 && ncmd < 60) { ncmd = icmd = 0; cmd('Q', 0x10, 1, 0); cmd('W', 0x10, 5, 0xab); cmd('Q', 0x13, 1, 0); }
        vp_pump_out(); Sleep(16); vp_pump_in();
    }
}
