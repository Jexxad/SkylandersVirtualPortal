/* libPortalController.so for Skylanders Cloud Patrol 1.9.6 - the portal library Android never got.
 *
 * The game's C# code (LibPortal.cs) still calls a native "PortalController" library for its
 * Bluetooth portal, and the Android build does not contain one. This is it: the portal is the
 * Wi-Fi server that VirtPort phones use (../Battlegrounds/virtport.c, port 5678), with one slot,
 * because the game takes one toy at a time.
 *
 * It is loaded when the game's activity starts, and the server starts then (JNI_OnLoad).
 * Achievement progress stays in the game's own save; patch.cs reports it here for /achievements. */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef unsigned int size_t;

int socket(int, int, int);
int send(int, const void *, size_t, int);
int recv(int, void *, size_t, int);
int close(int);
int usleep(u32);
int *__errno(void);
int pthread_create(void *, const void *, void *(*)(void *), void *);
int setsockopt(int, int, int, const void *, u32);
int __android_log_print(int, const char *, const char *, ...);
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
#define LOG(...) __android_log_print(4, "PortalController", __VA_ARGS__)
#define API __attribute__((visibility("default")))

struct sockaddr_in { unsigned short fam; unsigned short port; u32 addr; u8 zero[8]; };

static int streq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }

/* what virtport.c expects of a game with a raw portal driver; this game asks for the toy instead */
static int link_state, verbose;
static u32 n_sent, n_recv;
static void hex(char *o, const u8 *b, int n) { (void)b; (void)n; *o = 0; }
static u32 drv_reportout(void *b, u32 n) { (void)b; (void)n; return 0; }
static void drv_reportin(const void *b, u32 n) { (void)b; (void)n; }
static void record_figure(const u8 *b) { (void)b; }

/* ---- achievements, as the game last reported them ---- */
#define MAX_ACH 40
static struct ach { char name[32]; u8 pct, done; } ach[MAX_ACH];
static int n_ach;
static void ach_load(void) {}

#define VP_INFO "{\"emulator\":\"Cloud Patrol\",\"portal\":\"skylanders-mobile\",\"game\":\"cloudpatrol\",\"slotCount\":1}"
#define VP_SLOTS 1
#define VP_ACHIEVEMENTS "cloudpatrol_achievements.h"
#include "virtport.c"

/* AchievementData.step was loaded or changed (game thread) */
API void vpAchievement(const char *id, int step, int count)
{
    if (!id || count <= 0) return;
    int i = 0, k = 0;
    while (__sync_lock_test_and_set(&vp_ach_lk, 1)) p_usleep(100);
    while (i < n_ach && !streq(ach[i].name, id)) i++;
    if (i < MAX_ACH) {
        if (i == n_ach) {
            for (; k < 31 && id[k]; k++) ach[i].name[k] = id[k];
            n_ach++;
        }
        ach[i].done = step >= count;
        ach[i].pct = ach[i].done ? 100 : step <= 0 ? 0 : (u8)((float)step * 100.0f / (float)count);
    }
    __sync_lock_release(&vp_ach_lk);
}

/* ---- the portal, one toy on index 0 ---- */
static u8 enabled, color[3], present, done_reading;
static u8 tag[VP_FIG];          /* the toy as it was read, so a phone can't change it halfway */

API void pcSet_Enabled(int on) { enabled = on & 1; done_reading = 0; }
API int pcGet_Enabled(void) { return enabled; }
API void pcSet_Connect(int on) { (void)on; }
API int pcGet_Connect(void) { return 1; }
API void pcSet_AntennaEnabled(int on) { (void)on; }
API int pcGet_AntennaEnabled(void) { return 1; }
API void pcSet_Verbose(int on) { (void)on; }
API int pcGet_Verbose(void) { return 0; }
API void pcSet_Color(u8 r, u8 g, u8 b) { color[0] = r; color[1] = g; color[2] = b; }
API void pcGet_Color(u8 *r, u8 *g, u8 *b) { *r = color[0]; *g = color[1]; *b = color[2]; }
API int pcGet_Connected(void) { return vp_listen >= 0; }
API int pcGet_ConnectionState(void) { return vp_listen >= 0; }
API int pcGet_AntennaState(void) { return 1; }
API float pcGet_BatteryRemaining(void) { return 1.0f; }
API int pcGet_BatteryStatus(void) { return 0; }     /* green */
API void pcTickle(void) {}
API int pcGet_PortalTagCount(void) { return 1; }

/* Once a frame, after the game looked at the toy. A new toy is "not there" for one frame first:
 * the game only reads a toy again after it saw the portal empty. */
API void pcUpdate(float dt)
{
    (void)dt;
    vp_lock();
    expire();
    if (vp_flag[0] == 3) { present = 0; done_reading = 0; }
    else present = vp_on[0];
    vp_flag[0] = vp_on[0];
    vp_unlock();
}

API int ptGet_Presence(int i) { return i == 0 && present; }     /* kPresent : kNotPresent */
API void ptReadTagData(int i)
{
    if (i) return;
    vp_lock();
    vp_copy(tag, vp_fig[0], VP_FIG);
    vp_unlock();
    done_reading = 1;
    LOG("toy read: %u variant %u", tag[16] | tag[17] << 8, tag[28] | tag[29] << 8);
}
API int ptGet_DoneReading(int i) { return i == 0 && done_reading; }
API int ptGet_ReadingTagData(int i) { (void)i; return 0; }
API u32 ptGet_SerialNumber(int i) { return i ? 0 : tag[0] | tag[1] << 8 | tag[2] << 16 | (u32)tag[3] << 24; }
API int ptGet_SubType(int i) { return i ? 0 : tag[28] | tag[29] << 8; }     /* block 1, never encrypted */
/* The variant's top 4 bits are the game a toy came with: 0 Spyro's Adventure, 1 Giants. Later toys of the same
 * characters are no toy this game knows (0xffff: "That's not ..."), except the Dark Spyro it has a rule for.
 * Magic Items (200-207) are the same toy in every game. The game's PowerupData.MatchesToyAndSubtype trades the
 * ids of Healing Elixir (202) and Winged Boots (206), so they are traded here too. */
API int ptGet_ToyType(int i)
{
    int toy = tag[16] | tag[17] << 8, sub = ptGet_SubType(0);
    if (!i && toy >= 200 && toy <= 207) return toy == 202 ? 206 : toy == 206 ? 202 : toy;
    return i ? 0 : sub >> 12 <= 1 || (toy == 16 && sub == 11266) ? toy : 0xffff;
}
/* No server can check a toy's code any more. patch.cs links a toy only when it carries this mark,
 * which no typed code can equal: the game adds a "-" to these 11 characters, and cuts typed codes to 11. */
API void ptGet_WebCode(u8 *buf, u32 n, int i)
{
    static const char mark[] = "*PORTAL*TOY";
    (void)i;
    for (u32 k = 0; k < n; k++) buf[k] = k < 11 ? (u8)mark[k] : 0;
}

/* The game declares these and never calls them: it reads nothing else and writes no toys. */
API void ptReadMagicMoment(int i) { (void)i; }
API void ptReadData(int i) { (void)i; }
API void ptWrite(int i) { (void)i; }
API void ptReset(int i) { (void)i; }
API void ptFormat(int i) { (void)i; }
API void ptCorrupt(int i) { (void)i; }
API int ptGet_DoneWriting(int i) { (void)i; return 1; }
API int ptGet_Error(int i) { (void)i; return 0; }
API int ptGet_ReadingMagicMoment(int i) { (void)i; return 0; }
API int ptGet_ReadingData(int i) { (void)i; return 0; }
API void ptSet_ToyType(u16 v, int i) { (void)v; (void)i; }
API void ptSet_SubType(u16 v, int i) { (void)v; (void)i; }
API int ptGet_Experience(int i) { (void)i; return 0; }
API void ptSet_Experience(int v, int i) { (void)v; (void)i; }
API int ptGet_Money(int i) { (void)i; return 0; }
API void ptSet_Money(short v, int i) { (void)v; (void)i; }

API int JNI_OnLoad(void *vm, void *r)
{
    (void)vm; (void)r;
    vp_start();
    return 0x10006;     /* JNI_VERSION_1_6 */
}
