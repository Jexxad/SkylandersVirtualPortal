/* virtport.c - a portal inside the game, for VirtPort phones on the same Wi-Fi.
 * Included by portalbridge.c.
 *
 * When no Battlegrounds Manager answers on port 7777, the bridge answers the
 * game's portal reports itself, like virtual_portal.Backend, with the figures
 * that VirtPort phones put on it. Phones reach it over HTTP on port 5678 with the
 * same API as VirtPort's emulator bridges (Cemu, Dolphin, RPCS3, Azahar):
 *   /ping /info /heartbeat /slots /claim /upload /download /?cmd=SUMMON /?cmd=CLEAR
 * and /achievements (what the bridge keeps instead of Google Play Games).
 *
 * VirtPort slots: 0, 1 the two Skylanders; 2 the Treasure Chest; 3, 4 (Swapper
 * Mode) the other half of the Swap Force figure in slot 0 / 1. They are the
 * portal's slots 0-4. What the game writes stays in memory; the phone fetches it
 * with /download and keeps it.
 *
 * The game's thread (the portal reports, through vp_pump_*) and VP_WORKERS HTTP
 * threads, each answering its own requests so one slow phone can't stall the
 * others. They share the slots under vp_lock. */
/* Another game's bridge sets VP_INFO (its /info), VP_SLOTS and VP_ACHIEVEMENTS (its table) before including this. */
#ifndef VP_INFO
#define VP_INFO "{\"emulator\":\"Battlegrounds\",\"portal\":\"skylanders-mobile\",\"slotCount\":3,\"swapperSlotCount\":5}"
#define VP_SLOTS 5
#define VP_ACHIEVEMENTS "achievements_table.h"
#endif
#include VP_ACHIEVEMENTS

#define VP_PORT 5678
#define VP_FIG 1024
#define VP_DEVICES 8
#define VP_ID 40
#define VP_WORKERS 6            /* requests answered at once */
#define VP_TIMEOUT 10           /* seconds without a heartbeat before a phone's figures come off */

static volatile int vp_lk;
static void vp_lock(void) { while (__sync_lock_test_and_set(&vp_lk, 1)) p_usleep(100); }
static void vp_unlock(void) { __sync_lock_release(&vp_lk); }

/* the portal (game thread, and the server under the lock) */
static u8 vp_fig[VP_SLOTS][VP_FIG];       /* figure on the portal */
static u8 vp_on[VP_SLOTS];
static u8 vp_flag[VP_SLOTS];               /* 0 none, 1 present, 3 added, 2 removed */
static u8 vp_up[VP_SLOTS][VP_FIG];        /* last upload, waiting for SUMMON */
static u8 vp_have_up[VP_SLOTS];
static int vp_active;
static u8 vp_counter;
/* phones */
static char vp_owner[VP_SLOTS][VP_ID];
static struct { char id[VP_ID]; u32 beat; } vp_dev[VP_DEVICES];

/* replies waiting for the game (game thread only) */
static u8 vp_q[32][32];
static int vp_qn;
static u32 vp_last_status;

struct timespec_ { long sec, nsec; };
static u32 vp_ms(void)
{
    struct timespec_ t;
    clock_gettime(1 /*CLOCK_MONOTONIC*/, &t);
    return (u32)t.sec * 1000u + (u32)(t.nsec / 1000000);
}

static void vp_copy(u8 *d, const u8 *s, int n) { while (n-- > 0) *d++ = *s++; }

/* ---- portal reports (game thread) ---- */
static void vp_reply(const u8 *r, int n)
{
    if (vp_qn >= 32) return;
    u8 *o = vp_q[vp_qn++];
    for (int i = 0; i < 32; i++) o[i] = i < n ? r[i] : 0;
}

static void vp_status(void)         /* caller holds the lock */
{
    u32 bits = 0;
    for (int i = 0; i < VP_SLOTS; i++) {
        bits |= (u32)(vp_flag[i] & 3) << (2 * i);
        if (vp_flag[i] == 3) vp_flag[i] = 1;
        else if (vp_flag[i] == 2) vp_flag[i] = 0;
    }
    vp_counter++;
    u8 r[7] = {'S', (u8)bits, (u8)(bits >> 8), (u8)(bits >> 16), (u8)(bits >> 24), vp_counter, (u8)(vp_active ? 1 : 0)};
    vp_reply(r, 7);
}

/* one report from the game: same answers as virtual_portal.Backend.command */
static void vp_command(const u8 *b)
{
    u8 r[19];
    int slot = b[1] & 0x0f, blk = b[2];
    switch (b[0]) {
    case 'R': vp_active = 0; r[0] = 0x52; r[1] = 0x02; r[2] = 0x1b; vp_reply(r, 3); break;
    case 'A': vp_active = b[1] == 1; r[0] = 0x41; r[1] = b[1]; r[2] = 0xff; r[3] = 0x77; vp_reply(r, 4); break;
    case 'S': vp_lock(); vp_status(); vp_unlock(); break;
    case 'J': r[0] = 0x4a; vp_reply(r, 1); break;
    case 'M': r[0] = 0x4d; r[1] = b[1]; r[2] = 0; r[3] = 0x19; vp_reply(r, 4); break;
    case 'Q':
    case 'W':
        r[0] = b[0];
        r[2] = (u8)blk;
        vp_lock();
        if (slot >= VP_SLOTS || !vp_on[slot] || blk >= 64) {
            vp_unlock();
            r[1] = 0x01;
            vp_reply(r, 3);
            break;
        }
        r[1] = (u8)(0x10 | slot);
        if (b[0] == 'W') {
            vp_copy(vp_fig[slot] + blk * 16, b + 3, 16);
            vp_unlock();
            vp_reply(r, 3);
        } else {
            vp_copy(r + 3, vp_fig[slot] + blk * 16, 16);
            vp_unlock();
            vp_reply(r, 19);
        }
        break;
    default: break;      /* C (colour), L (lights), V (speaker): no answer */
    }
}

static void vp_pump_out(void)
{
    u8 buf[64];
    for (int guard = 0; guard < 8; guard++) {
        for (int i = 0; i < 64; i++) buf[i] = 0;
        if (!drv_reportout(buf, 32)) break;
        if (verbose && buf[0] != 'S') { char t[41]; hex(t, buf, 20); LOG("out %s (Wi-Fi portal)", t); }
        vp_command(buf);
        n_sent++;
    }
}

static void vp_pump_in(void)
{
    u32 now = vp_ms();
    if (vp_active && now - vp_last_status >= 50) {      /* a real portal sends ~20 status reports/s */
        vp_last_status = now;
        vp_lock(); vp_status(); vp_unlock();
    }
    for (int i = 0; i < vp_qn; i++) {
        u8 *r = vp_q[i];
        if (r[0] == 'Q' && (r[1] & 0xf0) == 0x10 && r[2] == 1) record_figure(r + 3);
        drv_reportin(r, 32);
        n_recv++;
    }
    vp_qn = 0;
}

static void vp_reset_link(void) { vp_active = 0; vp_qn = 0; }

/* ---- HTTP (worker threads) ---- */
struct vp_work { char req[4096 + VP_FIG]; char out[16384]; int outn; };
static struct vp_work vp_work[VP_WORKERS];
static void put(struct vp_work *w, const char *s) { while (*s && w->outn < (int)sizeof w->out) w->out[w->outn++] = *s++; }
static void put_n(struct vp_work *w, const u8 *s, int n) { while (n-- > 0 && w->outn < (int)sizeof w->out) w->out[w->outn++] = (char)*s++; }
static void put_u(struct vp_work *w, u32 v) { char t[12]; int i = 11; t[i] = 0; do { t[--i] = (char)('0' + v % 10); v /= 10; } while (v); put(w, t + i); }

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static int ieq(const char *a, const char *b) { while (*a && lower(*a) == lower(*b)) { a++; b++; } return !*a && !*b; }

static void send_all(int c, const char *p, int n)
{
    while (n > 0) {
        int k = p_send(c, p, n, 0x4000 /*MSG_NOSIGNAL*/);
        if (k <= 0) return;
        p += k; n -= k;
    }
}

static void respond(int c, int code, const char *ctype, const u8 *body, int n)
{
    const char *st = code == 200 ? "200 OK" : code == 400 ? "400 Bad Request" : code == 404 ? "404 Not Found" :
                     code == 409 ? "409 Conflict" : "405 Method Not Allowed";
    const char *parts[] = {"HTTP/1.1 ", st, "\r\nContent-Type: ", ctype, "\r\nConnection: close\r\n"
                           "Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Methods: GET, POST, OPTIONS\r\n"
                           "Access-Control-Allow-Headers: Content-Type, X-Device-Id\r\nContent-Length: ", 0};
    char head[512], t[12], *h = head;
    for (int i = 0; parts[i]; i++) for (const char *s = parts[i]; *s; s++) *h++ = *s;
    int i = 11;
    u32 v = (u32)n;
    t[i] = 0;
    do { t[--i] = (char)('0' + v % 10); v /= 10; } while (v);
    for (const char *s = t + i; *s; s++) *h++ = *s;
    *h++ = '\r'; *h++ = '\n'; *h++ = '\r'; *h++ = '\n';
    send_all(c, head, (int)(h - head));      /* the header is its own buffer: the body may be in w->out */
    send_all(c, (const char *)body, n);
}

static void text(int c, int code, const char *s)
{
    int n = 0;
    while (s[n]) n++;
    respond(c, code, "text/plain", (const u8 *)s, n);
}

/* value of name=... in the query (no percent-decoding: VirtPort's values are plain); 0 if missing */
static int param(const char *q, const char *name, char *out, int cap)
{
    while (q && *q) {
        const char *a = q, *b = name;
        while (*b && *a == *b) { a++; b++; }
        if (!*b && *a == '=') {
            a++;
            int n = 0;
            while (*a && *a != '&' && n < cap - 1) out[n++] = *a++;
            out[n] = 0;
            return 1;
        }
        while (*q && *q != '&') q++;
        if (*q) q++;
    }
    out[0] = 0;
    return 0;
}

static int valid_id(const char *s)
{
    for (; *s; s++)
        if (!((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || (*s >= '0' && *s <= '9') || *s == '_' || *s == '-'))
            return 0;
    return 1;
}

static void beat(const char *id)        /* holds the lock */
{
    int free_ = -1, oldest = 0;
    u32 now = vp_ms();
    for (int i = 0; i < VP_DEVICES; i++) {
        if (vp_dev[i].id[0] && streq(vp_dev[i].id, id)) { vp_dev[i].beat = now; return; }
        if (!vp_dev[i].id[0] && free_ < 0) free_ = i;
        if (now - vp_dev[i].beat > now - vp_dev[oldest].beat) oldest = i;
    }
    int k = free_ >= 0 ? free_ : oldest;
    int n = 0;
    for (; id[n] && n < VP_ID - 1; n++) vp_dev[k].id[n] = id[n];
    vp_dev[k].id[n] = 0;
    vp_dev[k].beat = now;
}

static void take_off(int slot)          /* holds the lock */
{
    if (vp_on[slot]) { vp_on[slot] = 0; vp_flag[slot] = 2; }
}

static void expire(void)                /* holds the lock */
{
    u32 now = vp_ms();
    for (int s = 0; s < VP_SLOTS; s++) {
        if (!vp_owner[s][0]) continue;
        int alive = 0;
        for (int i = 0; i < VP_DEVICES; i++)
            if (vp_dev[i].id[0] && streq(vp_dev[i].id, vp_owner[s]) && now - vp_dev[i].beat <= VP_TIMEOUT * 1000u) alive = 1;
        if (!alive) {
            LOG("VirtPort: phone %s stopped answering, slot %d cleared", vp_owner[s], s);
            take_off(s);
            vp_owner[s][0] = 0;
        }
    }
}

static int can_use(int slot, const char *dev) { return !vp_owner[slot][0] || !dev[0] || streq(vp_owner[slot], dev); }

static void claim(int slot, const char *dev)
{
    if (!dev[0]) return;
    int n = 0;
    for (; dev[n] && n < VP_ID - 1; n++) vp_owner[slot][n] = dev[n];
    vp_owner[slot][n] = 0;
    beat(dev);
}

static volatile int vp_ach_lk;          /* ach_load fills one shared table */
static void achievements_json(struct vp_work *w)
{
    while (__sync_lock_test_and_set(&vp_ach_lk, 1)) p_usleep(100);
    ach_load();
    put(w, "{\"achievements\":[");
    for (u32 i = 0; i < sizeof ach_defs / sizeof ach_defs[0]; i++) {
        int pct = 0, done = 0;
        for (int k = 0; k < n_ach; k++)
            if (ieq(ach[k].name, ach_defs[i].id) || ieq(ach[k].name, ach_defs[i].android_id)) {
                pct = ach[k].pct; done = ach[k].done;
            }
        put(w, i ? ",{" : "{");
        put(w, ach_defs[i].json);
        put(w, ",\"pct\":"); put_u(w, (u32)pct);
        put(w, done ? ",\"done\":true" : ",\"done\":false");
        put(w, ",\"when\":null}");
    }
    put(w, "]}");
    __sync_lock_release(&vp_ach_lk);
}

static void handle(int c, struct vp_work *w)
{
    char *vp_req = w->req;
    int n = 0, head = -1;
    while (head < 0) {
        if (n >= 4096) return;
        int k = p_recv(c, vp_req + n, 4096 - n, 0);
        if (k <= 0) return;
        n += k;
        for (int i = 3; i < n; i++)
            if (vp_req[i - 3] == '\r' && vp_req[i - 2] == '\n' && vp_req[i - 1] == '\r' && vp_req[i] == '\n') { head = i + 1; break; }
    }
    /* Content-Length */
    int len = 0;
    for (int i = 0; i + 15 < head; i++) {
        if (vp_req[i] != '\n') continue;
        const char *h = vp_req + i + 1, *want = "content-length:";
        int j = 0;
        while (want[j] && lower(h[j]) == want[j]) j++;
        if (want[j]) continue;
        h += j;
        while (*h == ' ') h++;
        len = 0;
        while (*h >= '0' && *h <= '9' && len <= VP_FIG) len = len * 10 + (*h++ - '0');
    }
    if (len > VP_FIG) { text(c, 400, "Invalid Skylander file"); return; }
    while (n < head + len) {
        int k = p_recv(c, vp_req + n, head + len - n, 0);
        if (k <= 0) return;
        n += k;
    }
    const u8 *body = (const u8 *)vp_req + head;
    vp_req[head - 1] = 0;
    /* "METHOD /path?query HTTP/1.1" */
    char *m = vp_req, *path = m;
    while (*path && *path != ' ') path++;
    if (!*path) return;
    *path++ = 0;
    char *end = path, *query = 0;
    while (*end && *end != ' ' && *end != '\r') { if (*end == '?' && !query) { *end = 0; query = end + 1; } end++; }
    *end = 0;

    char dev[VP_ID], cmd[16], sl[8];
    param(query, "deviceId", dev, sizeof dev);
    param(query, "cmd", cmd, sizeof cmd);
    for (char *p = cmd; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;
    int slot = -1;
    if (param(query, "slot", sl, sizeof sl) && sl[0] >= '0' && sl[0] < '0' + VP_SLOTS && !sl[1]) slot = sl[0] - '0';
    if (!valid_id(dev)) { text(c, 400, "Invalid parameters"); return; }

    if (link_state == 2) { text(c, 409, "The game is using the PC app's portal"); return; }   /* no Wi-Fi portal then */
    if (streq(m, "OPTIONS")) { text(c, 200, ""); return; }
    if (streq(path, "/ping")) { text(c, 200, "PONG"); return; }
    if (streq(path, "/info")) {
        static const char info[] = VP_INFO;
        respond(c, 200, "application/json", (const u8 *)info, sizeof info - 1);
        return;
    }
    if (streq(path, "/achievements")) {
        w->outn = 0;
        achievements_json(w);
        respond(c, 200, "application/json", (const u8 *)w->out, w->outn);
        return;
    }
    int is_cmd = streq(path, "/") && (streq(cmd, "SUMMON") || streq(cmd, "CLEAR"));
    if (!streq(path, "/heartbeat") && !streq(path, "/slots") && !streq(path, "/claim") &&
        !streq(path, "/upload") && !streq(path, "/download") && !is_cmd) {
        text(c, 405, "Method Not Allowed");
        return;
    }

    vp_lock();
    expire();
    if (streq(path, "/heartbeat")) {
        if (dev[0]) beat(dev);
        vp_unlock();
        text(c, 200, "OK");
        return;
    }
    if (streq(path, "/slots")) {
        w->outn = 0;
        put(w, "{\"slots\":[");
        for (int i = 0; i < VP_SLOTS; i++) {
            put(w, i ? ",{\"slot\":" : "{\"slot\":"); put_u(w, (u32)i);
            put(w, ",\"owner\":\""); put(w, vp_owner[i]); put(w, "\"}");
        }
        put(w, "]}");
        vp_unlock();
        respond(c, 200, "application/json", (const u8 *)w->out, w->outn);
        return;
    }
    if (slot < 0) { vp_unlock(); text(c, 400, "Invalid slot"); return; }
    if (streq(path, "/download")) {
        const u8 *src = vp_on[slot] ? vp_fig[slot] : vp_have_up[slot] ? vp_up[slot] : 0;
        if (!src) { vp_unlock(); text(c, 404, "File not found"); return; }
        w->outn = 0;
        put_n(w, src, VP_FIG);
        vp_unlock();
        respond(c, 200, "application/octet-stream", (const u8 *)w->out, w->outn);
        return;
    }
    if (streq(path, "/claim") && !dev[0]) { vp_unlock(); text(c, 400, "Invalid parameters"); return; }
    if (!can_use(slot, dev)) { vp_unlock(); text(c, 409, "Slot owned by another device"); return; }
    if (streq(path, "/claim")) {
        claim(slot, dev);
        vp_unlock();
        text(c, 200, "CLAIMED");
        return;
    }
    if (streq(path, "/upload")) {
        if (!streq(m, "POST") || len != VP_FIG) { vp_unlock(); text(c, 400, "Invalid Skylander file"); return; }
        vp_copy(vp_up[slot], body, VP_FIG);
        vp_have_up[slot] = 1;
        claim(slot, dev);
        vp_unlock();
        text(c, 200, "OK");
        return;
    }
    if (streq(cmd, "SUMMON")) {
        if (!vp_have_up[slot]) { vp_unlock(); text(c, 404, "File not found"); return; }
        vp_copy(vp_fig[slot], vp_up[slot], VP_FIG);
        vp_on[slot] = 1;
        vp_flag[slot] = 3;
        claim(slot, dev);
        vp_unlock();
        LOG("VirtPort: figure placed in slot %d", slot);
        text(c, 200, "SUMMON OK");
        return;
    }
    /* CLEAR */
    take_off(slot);
    vp_owner[slot][0] = 0;
    vp_unlock();
    LOG("VirtPort: slot %d cleared", slot);
    text(c, 200, "CLEAR OK");
}

static int vp_listen = -1;

static void *vp_worker(void *arg)
{
    struct vp_work *w = arg;
    for (;;) {
        int c = accept(vp_listen, 0, 0);
        if (c < 0) { p_usleep(100000); continue; }
        struct { long sec, usec; } tv = {2, 0};        /* a phone that stops mid-request frees this worker in 2 s */
        p_setsockopt(c, 1 /*SOL_SOCKET*/, 20 /*SO_RCVTIMEO*/, &tv, sizeof tv);
        p_setsockopt(c, 1 /*SOL_SOCKET*/, 21 /*SO_SNDTIMEO*/, &tv, sizeof tv);
        handle(c, w);
        p_close(c);
    }
    return 0;
}

static void *vp_server(void *arg)
{
    (void)arg;
    int s;
    for (;;) {
        s = p_socket(2 /*AF_INET*/, 1 /*SOCK_STREAM*/, 0);
        int one = 1;
        if (s >= 0) p_setsockopt(s, 1 /*SOL_SOCKET*/, 2 /*SO_REUSEADDR*/, &one, sizeof one);
        struct sockaddr_in a = {2, (unsigned short)((VP_PORT >> 8) | ((VP_PORT & 0xff) << 8)), 0 /*0.0.0.0*/, {0}};
        if (s >= 0 && bind(s, &a, sizeof a) == 0 && listen(s, 8) == 0) break;
        LOG("VirtPort: cannot open port %d (errno %d), trying again", VP_PORT, *p_errno());
        if (s >= 0) p_close(s);
        p_usleep(5000000);
    }
    LOG("VirtPort Wi-Fi portal listening on port %d", VP_PORT);
    vp_listen = s;
    for (int i = 1; i < VP_WORKERS; i++) { u32 th[4]; p_pthread_create(th, 0, vp_worker, &vp_work[i]); }
    return vp_worker(&vp_work[0]);        /* this thread is a worker too */
}

static void vp_start(void)
{
    u32 th[4];
    p_pthread_create(th, 0, vp_server, 0);
}
