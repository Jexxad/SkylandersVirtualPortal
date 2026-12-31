/* libportalbridge.so for Skylanders Lost Islands 2.0.2 - the portal Android never got.
 *
 * The game keeps its whole portal stack: the driver, the tag reader and the portal
 * screen that links a figure without asking a server. Only the platform glue
 * (portalInitialize/Update/...) is empty on Android. build.py sends those calls, and
 * the two achievement calls, to pb_dispatch() here. The portal itself is the Wi-Fi
 * server that VirtPort phones use (../Battlegrounds/virtport.c, port 5678).
 *
 * The Battlegrounds bridge (portalbridge.c in revival.patch) is the same idea for the
 * same engine; this is the part of it that Lost Islands needs. */
typedef unsigned int u32;
typedef unsigned char u8;
typedef unsigned int size_t;

#include "offsets.h"        /* made by build.py from the game's exported names */

#define NSLOTS 16
#define NBUFFERS 64
#define TAG_UPDATER_SIZE 0x800
#define DRIVER_SIZE 0x400
#define ACH_FILE "/data/data/com.activision.skylanders.lostislands/files/virtport_achievements.bin"

int socket(int, int, int);
int send(int, const void *, size_t, int);
int recv(int, void *, size_t, int);
int close(int);
int usleep(u32);
int *__errno(void);
void *calloc(size_t, size_t);
int pthread_create(void *, const void *, void *(*)(void *), void *);
int setsockopt(int, int, int, const void *, u32);
int __android_log_print(int, const char *, const char *, ...);
int open(const char *, int, ...);
int read(int, void *, size_t);
int write(int, const void *, size_t);
int rename(const char *, const char *);
int bind(int, const void *, u32);
int listen(int, int);
int accept(int, void *, void *);
int clock_gettime(int, void *);
#define p_socket socket
#define p_send send
#define p_recv recv
#define p_close close
#define p_usleep usleep
#define p_errno __errno
#define p_pthread_create pthread_create
#define p_setsockopt setsockopt
#define LOG(...) __android_log_print(4, "portalbridge", __VA_ARGS__)

struct sockaddr_in { unsigned short fam; unsigned short port; u32 addr; u8 zero[8]; };

static u32 base;
static void *drv, *updaters[NSLOTS];
static int inited, started, link_state, verbose;
static u32 n_sent, n_recv;

static int streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static void hex(char *o, const u8 *b, int n)
{
    static const char h[] = "0123456789abcdef";
    for (int i = 0; i < n; i++) { o[2 * i] = h[b[i] >> 4]; o[2 * i + 1] = h[b[i] & 15]; }
    o[2 * n] = 0;
}

/* ---- game functions (`this` first) ---- */
#define GAME(o) ((void *)(base + (o)))
static u32 drv_reportout(void *b, u32 n) { return ((u32 (*)(void *, void *, u32))GAME(O_DRV_REPORTOUT))(drv, b, n); }
static void drv_reportin(const void *b, u32 n) { ((void (*)(void *, const void *, u32))GAME(O_DRV_REPORTIN))(drv, b, n); }

/* ---- achievements (stand in for Google Play Games) ----
 * The scripts decide when one is earned and ask Game Center whether it was already
 * completed. findAchievementInternal gets our own objects, and submitAchievement is
 * kept in the app's files folder, where VirtPort reads it through /achievements. */
#define MAX_ACH 16
static struct ach { char name[32]; u8 pct, done; u8 *obj; } ach[MAX_ACH];
static int n_ach, ach_loaded;

static void ach_load(void)
{
    if (ach_loaded) return;
    ach_loaded = 1;
    int fd = open(ACH_FILE, 0);
    if (fd < 0) return;
    struct { char name[32]; u8 pct, done, pad[2]; } r;
    while (n_ach < MAX_ACH && read(fd, &r, sizeof r) == (int)sizeof r) {
        for (int i = 0; i < 31; i++) ach[n_ach].name[i] = r.name[i];
        ach[n_ach].pct = r.pct; ach[n_ach].done = r.done;
        n_ach++;
    }
    close(fd);
}

static void ach_save(void)
{
    int fd = open(ACH_FILE ".new", 0x241 /*O_WRONLY|O_CREAT|O_TRUNC*/, 0600), ok = fd >= 0;
    for (int i = 0; ok && i < n_ach; i++) {
        struct { char name[32]; u8 pct, done, pad[2]; } r = {{0}, ach[i].pct, ach[i].done, {0}};
        for (int k = 0; k < 31; k++) r.name[k] = ach[i].name[k];
        ok = write(fd, &r, sizeof r) == (int)sizeof r;
    }
    if (fd >= 0) close(fd);
    if (!ok || rename(ACH_FILE ".new", ACH_FILE)) LOG("could not save achievements (errno %d)", *p_errno());
}

static struct ach *ach_get(const char *id)
{
    ach_load();
    for (int i = 0; i < n_ach; i++) if (streq(ach[i].name, id)) return &ach[i];
    if (n_ach >= MAX_ACH) return 0;
    struct ach *a = &ach[n_ach];
    for (int k = 0; k < 31 && id[k]; k++) a->name[k] = id[k];
    n_ach++;
    return a;
}

static void ach_sync_obj(struct ach *a)
{
    if (!a->obj) return;
    *(u32 *)(a->obj + 0x10) = 100;                  /* total steps */
    *(float *)(a->obj + 0x14) = a->pct / 100.0f;
    a->obj[0x18] = a->done;
}

/* GameCenter::findAchievementInternal(this, id) */
static u8 *ach_find(const char *id)
{
    struct ach *a = id ? ach_get(id) : 0;
    if (!a) return 0;
    if (!a->obj) {
        void *pool = ((void *(*)(int))GAME(O_GET_POOL))(*(int *)GAME(O_POOL_ID));
        a->obj = ((u8 *(*)(void *))GAME(O_ACH_INSTANTIATE))(pool);
        if (!a->obj) return 0;
        ((void (*)(void *, const char *))GAME(O_STRREF_ASSIGN))(a->obj + 0xc, a->name);
        ach_sync_obj(a);
    }
    return a->obj;
}

/* GameCenter::submitAchievement(id, percent, completed): these five are all-or-nothing */
static void ach_submit(const char *id, int done)
{
    struct ach *a = id && done ? ach_get(id) : 0;
    if (!a || a->done) return;
    a->pct = 100;
    a->done = 1;
    ach_sync_obj(a);
    ach_save();
    LOG("achievement earned: %s", a->name);
}

/* Once the scripts' Game Center callback exists, tell them the achievements are loaded:
 * that is when they ask for the ids. */
static void ach_update(void)
{
    static int fired, ticks;
    if (fired || ++ticks < 45) return;
    u8 *gc = ((u8 *(*)(void))GAME(O_GC_INSTANCE))();
    if (!gc || !*(void **)(gc + 8)) return;
    fired = 1;
    ach_load();
    ((void (*)(void))GAME(O_GC_LOADED_OK))();
    LOG("gave the game its saved achievements (%d)", n_ach);
}

/* ---- the Wi-Fi portal ---- */
#define VP_INFO "{\"emulator\":\"Lost Islands\",\"portal\":\"skylanders-mobile\",\"game\":\"lostislands\",\"slotCount\":2}"
#define VP_SLOTS 2
#define VP_ACHIEVEMENTS "lostislands_achievements.h"
static void record_figure(const u8 *b) { LOG("figure read: toy %u variant %x", b[0] | b[1] << 8, b[12] | b[13] << 8); }
#include "virtport.c"

static void init(void)
{
    if (inited) return;
    inited = 1;
    u32 memsz = ((u32 (*)(u32))GAME(O_DRV_MEMSIZE))(NBUFFERS);
    ((void (*)(void *, u32))GAME(O_DRV_SETMEM))(calloc(1, memsz), memsz);
    drv = calloc(1, DRIVER_SIZE);
    ((void (*)(void *))GAME(O_DRV_CTOR))(drv);
    for (int i = 0; i < NSLOTS; i++) {
        updaters[i] = calloc(1, TAG_UPDATER_SIZE);
        ((void (*)(void *))GAME(O_SPYRO_CTOR))(updaters[i]);
        ((void (*)(void *, void *))GAME(O_TU_ACTIVATE))(updaters[i], ((void *(*)(void *, u32))GAME(O_DRV_GETTAG))(drv, i));
    }
    LOG("portal bridge ready");
}

/* from any call the scripts make every frame */
static void tick(void)
{
    if (!started) { started = 1; vp_start(); }
    ach_update();
}

static void update(float dt)
{
    init();
    if (!link_state) {
        link_state = 1;
        vp_reset_link();
        ((void (*)(void *, int))GAME(O_DRV_CONNECTED))(drv, 1);
    }
    vp_pump_in();
    ((void (*)(void *, float))GAME(O_DRV_UPDATE))(drv, dt);
    vp_pump_out();
    for (int i = 0; i < NSLOTS; i++) ((void (*)(void *))GAME(O_TU_UPDATE))(updaters[i]);
}

__attribute__((visibility("default")))
u32 pb_dispatch(int which, u32 lib_base, u32 *args)
{
    base = lib_base;
    switch (which) {
    case 0: init(); tick(); return 0;                           /* portalInitialize */
    case 1: update(*(float *)&args[0]); tick(); return 0;       /* portalUpdate(float) */
    case 2: init(); return (u32)drv;                            /* portalGetDriver */
    case 3: init(); return args[0] < NSLOTS ? (u32)updaters[args[0]] : 0;   /* portalGetTagUpdater(int) */
    case 4: tick();                                             /* portalIsConnected */
        return link_state && ((int (*)(void *))GAME(O_DRV_CONNSTATE))(drv);
    case 5: return (u32)ach_find((const char *)args[1]);        /* GameCenter::findAchievementInternal */
    case 6: ach_submit((const char *)args[0], args[2] & 0xff); return 0;    /* GameCenter::submitAchievement */
    }
    return 0;
}
