/* v53: this boot's disk-repair note becomes a notification after login (bootnote.h and boot_note_check in the real
 * desktop.c). Harness from tz_ui_test.c. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include "include/kernel/fsent.h"
#include "include/kernel/fstime.h"

typedef struct { char path[160]; unsigned char* data; int len; } MemFile;
static MemFile MF[64]; static int NMF;
typedef struct { int f, pos, used; } Fd;
static Fd FDS[8];
static uint64_t fake_ticks = 1000; static int n_saved; static int fake_chunk = 65536; static int n_reads;
static char dbg_all[16384]; static int dbg_len;
static void put(const char* path, const void* data, int len) {
    int slot = -1;
    for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) { slot = i; break; }
    if (slot < 0) for (int i = 0; i < NMF; i++) if (!MF[i].path[0]) { slot = i; break; }          /* reuse a dropped slot */
    if (slot < 0) { if (NMF >= (int)(sizeof MF / sizeof MF[0])) { printf("  FAIL  (test setup) fake disk full\n"); exit(2); } slot = NMF++; MF[slot].data = 0; }
    free(MF[slot].data); MF[slot].data = malloc((size_t)len + 1); memcpy(MF[slot].data, data, (size_t)len); MF[slot].len = len;
    snprintf(MF[slot].path, sizeof MF[slot].path, "%s", path);
}
static MemFile* get(const char* path) { for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) return &MF[i]; return 0; }
static void drop(const char* path) { for (int i = 0; i < NMF; i++) if (!strcmp(MF[i].path, path)) { MF[i].path[0] = 0; } }
static const char* LOG = ""; static int no_log;
uint64_t host_sc(uint64_t n, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e) {
    (void)c; (void)d; (void)e;
    if (n == 15) return fake_ticks;
    if (n == 28) { if (no_log) return (uint64_t)-1; int k = (int)strlen(LOG); if (k > (int)b - 1) k = (int)b - 1; memcpy((void*)a, LOG, (size_t)k); ((char*)a)[k] = 0; return (uint64_t)k; }
    return 0;
}
#define main desktop_real_main
#include DESKTOP_SRC
#undef main

static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
static int note(const char* log) { LOG = log; notif_count = 0; notif_popup_active = 0; boot_note_check(); return notif_count; }

int main(void) {
    expect(note("") == 0 && note("=== boot ===\n[YCFS][1] hello.txt OK\n") == 0, "a clean boot: no notification");
    expect(note("=== boot ===\n[RECOVERY][12] Disk checked, nothing needed repair\n[YCFS][13] x\n") == 1
           && !strcmp(notif_title[0], "Unclean shutdown") && !strcmp(notif_msg[0], "Disk checked, nothing needed repair"), "a repair line of this boot: one notification with its text");
    expect(notif_popup_active == 1 && notif_popup_expire == fake_ticks + NOTIF_POPUP_TICKS, "the popup lasts from now");
    expect(note("=== boot 1 ===\n[RECOVERY][12] old news\n=== boot 2 ===\n[YCFS][1] fine\n") == 0, "an earlier boot's repair line is not shown again");
    expect(note("=== boot 1 ===\n[RECOVERY][12] old news\n=== boot 2 ===\n[RECOVERY][7] new news\n") == 1 && !strcmp(notif_msg[0], "new news"), "only this boot's line");
    expect(note("=== boot ===\n[SAVEFILE][3] [RECOVERY][1] fake\n") == 0, "the tag only counts at the start of a line");
    expect(note("=== boot ===\n[RECOVERY][12]") == 0 && note("=== boot ===\n[RECOVERY][12] ") == 0 && note("[RECOVERY][") == 0, "a cut-off line is ignored");
    { static char l[300]; strcpy(l, "[RECOVERY][1] "); memset(l + 14, 'z', 200); expect(note(l) == 1 && strlen(notif_msg[0]) == 62, "a long text is cut to what a notification holds"); }
    { static char big[12000]; int p = 0; while (p < 9000) p += sprintf(big + p, "[N][1] filler line\n"); expect(note(big) == 0, "a log longer than the buffer is read safely"); }
    no_log = 1; expect(note("x") == 0, "no log: nothing"); no_log = 0;
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
