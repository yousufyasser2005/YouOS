#include <kernel/syslog.h>
#include <kernel/ycfs.h>
#include <kernel/sync.h>
#include <kernel/rtc.h>
#include <stdint.h>

/* The system log: the newest SYSLOG_SIZE-1 bytes of lines, in RAM, mirrored to /ycfs/syslog.log so that the next
 * boot can still show what the last one did (docs/crash_safety.md).
 * syslog_write() only changes RAM: it is called from the timer interrupt (networking) and from fault handlers, where
 * touching the disk is not safe. The disk is written from process context: syslog_tick() (on the desktop's per-frame
 * SYS_TICKS, at most every SLOG_FLUSH_TICKS) and syslog_flush() (mount, shutdown, reboot).
 * The file is always exactly SYSLOG_SIZE bytes (padded with newlines), so rewriting it never allocates or frees. */
#define SYSLOG_SIZE      8192
#define SYSLOG_NAME      "syslog.log"
#define SYSLOG_PATH      "/ycfs/syslog.log"
#define SLOG_LINE_MAX    400
#define SLOG_FLUSH_TICKS 200

#ifdef SYSLOG_HOST_TEST
static inline uint64_t slog_irq_save(void) { return 0; }
static inline void slog_irq_restore(uint64_t f) { (void)f; }
#else
static inline uint64_t slog_irq_save(void) {
    uint64_t f;
    __asm__ volatile ("pushfq; popq %0; cli" : "=r"(f) : : "memory");
    return f;
}
static inline void slog_irq_restore(uint64_t f) { __asm__ volatile ("pushq %0; popfq" : : "r"(f) : "memory", "cc"); }
#endif

static char     slog_buf[SYSLOG_SIZE];
static int      slog_len = 0;
static int      slog_disk = 0;      /* the file system is mounted: the file may be written */
static int      slog_dirty = 0;     /* RAM holds lines the file does not */
static uint64_t slog_last = 0;

extern uint64_t scheduler_get_ticks(void);

/* Append n bytes of whole lines, dropping the oldest whole lines to make room. */
static void sl_append(const char* s, int n) {
    if (n <= 0 || n > SYSLOG_SIZE - 1) return;
    int drop = slog_len + n - (SYSLOG_SIZE - 1);
    if (drop > 0) {
        while (drop < slog_len && slog_buf[drop - 1] != '\n') drop++;
        for (int i = drop; i < slog_len; i++) slog_buf[i - drop] = slog_buf[i];
        slog_len -= drop;
    }
    for (int i = 0; i < n; i++) slog_buf[slog_len++] = s[i];
    slog_buf[slog_len] = 0;
}

static int sl_put(char* d, int p, const char* s) {
    while (*s && p < SLOG_LINE_MAX - 1) { char c = *s++; d[p++] = (c >= 32 && c < 127) ? c : ' '; }   /* one message = one line */
    return p;
}
static int sl_num(char* d, int p, uint64_t v, int width) {
    char t[21]; int i = 20; t[20] = 0;
    do { t[--i] = (char)('0' + v % 10); v /= 10; width--; } while (v || width > 0);
    return sl_put(d, p, t + i);
}

void syslog_init(void) { slog_len = 0; slog_buf[0] = 0; slog_disk = 0; slog_dirty = 0; slog_last = 0; }

void syslog_write(const char* tag, const char* msg) {
    char line[SLOG_LINE_MAX];
    int p = sl_put(line, 0, "[");
    p = sl_put(line, p, tag);  p = sl_put(line, p, "][");
    p = sl_num(line, p, scheduler_get_ticks(), 1);
    p = sl_put(line, p, "] "); p = sl_put(line, p, msg);
    line[p++] = '\n';
    uint64_t f = slog_irq_save();
    sl_append(line, p);
    slog_dirty = 1;
    slog_irq_restore(f);
}

/* The caller holds the storage lock. */
static void slog_store(void) {
    static char out[SYSLOG_SIZE];
    uint64_t f = slog_irq_save();
    int n = slog_len;
    for (int i = 0; i < n; i++) out[i] = slog_buf[i];
    slog_dirty = 0;
    slog_irq_restore(f);
    for (int i = n; i < SYSLOG_SIZE; i++) out[i] = '\n';
    if (ycfs_save_system(SYSLOG_NAME, out, SYSLOG_SIZE) != SYSLOG_SIZE) slog_dirty = 1;   /* try again later */
    slog_last = scheduler_get_ticks();
}

void syslog_flush(void) {
    if (!slog_disk) return;
    storage_lock();
    slog_store();
    storage_unlock();
}

void syslog_tick(void) {
    if (!slog_disk || !slog_dirty) return;
    if (scheduler_get_ticks() - slog_last < SLOG_FLUSH_TICKS) return;
    if (storage_lock_held()) return;       /* never make the desktop wait for a copy just to write the log */
    syslog_flush();
}

/* Once, after YCFS is mounted: the previous boots' lines, a boot marker, then whatever this boot has logged so far. */
void syslog_ready(void) {
    static char old[SYSLOG_SIZE], now[SYSLOG_SIZE];
    int64_t got = ycfs_read_file(SYSLOG_PATH, old, SYSLOG_SIZE);
    int n_now = slog_len;
    for (int i = 0; i < n_now; i++) now[i] = slog_buf[i];
    slog_len = 0; slog_buf[0] = 0;

    /* keep only whole, non-empty, printable lines: a write cut short by a power loss may have left anything */
    int start = 0, bad = 0;
    for (int i = 0; i < (int)got; i++) {
        char c = old[i];
        if (c == '\n') {
            if (!bad && i > start) sl_append(old + start, i - start + 1);
            start = i + 1; bad = 0;
        } else if (c < 32 || c >= 127) bad = 1;
    }

    char mark[SLOG_LINE_MAX];
    rtc_time_t t;
    int p = sl_put(mark, 0, "=== boot ");
    if (rtc_read(&t) == 0) {
        p = sl_num(mark, p, t.year, 4);  p = sl_put(mark, p, "-"); p = sl_num(mark, p, t.month, 2);  p = sl_put(mark, p, "-");
        p = sl_num(mark, p, t.day, 2);   p = sl_put(mark, p, " "); p = sl_num(mark, p, t.hour, 2);   p = sl_put(mark, p, ":");
        p = sl_num(mark, p, t.minute, 2); p = sl_put(mark, p, ":"); p = sl_num(mark, p, t.second, 2); p = sl_put(mark, p, " UTC ");
    }
    p = sl_put(mark, p, "===");
    mark[p++] = '\n';
    sl_append(mark, p);
    sl_append(now, n_now);

    slog_disk = 1;
    syslog_flush();
}

/* The newest whole lines that fit in size-1 bytes. */
int syslog_read(void* buf, uint32_t size) {
    char* out = (char*)buf;
    if (!out || size == 0) return 0;
    uint64_t f = slog_irq_save();
    int from = 0;
    if ((uint32_t)slog_len > size - 1) {
        from = slog_len - (int)(size - 1);
        while (from < slog_len && slog_buf[from - 1] != '\n') from++;
    }
    int n = slog_len - from;
    for (int i = 0; i < n; i++) out[i] = slog_buf[from + i];
    out[n] = 0;
    slog_irq_restore(f);
    return n;
}
