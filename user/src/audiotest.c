/* audiotest -- the sound stream (audio_write and friends). In a terminal window: "run audiotest".
 * Plays about 6 s: a steadily rising tone (any click or stutter is easy to hear), one second of silence from a
 * pause in the middle, and the rest of the tone from where it stopped. Then prints OK or FAIL. */
#include "../lib/syscall.h"

#define CHUNK 2048                      /* int16 values: 1024 stereo frames */
#define TOTAL (96000u * 5)              /* five seconds */

static uint64_t ulen(const char* s) { uint64_t n = 0; while (s[n]) n++; return n; }
static void say(const char* s) { sys_write(1, s, ulen(s)); sys_dbglog(s, ulen(s)); }

static short buf[CHUNK];
static uint32_t phase;

/* a triangle wave that rises from 220 Hz to 880 Hz over the five seconds */
static void make(uint32_t at) {
    for (uint32_t i = 0; i < CHUNK; i += 2) {
        uint32_t hz = 220 + (uint32_t)((uint64_t)(at + i) * 660 / TOTAL);
        phase += (uint32_t)(((uint64_t)hz << 32) / 48000);
        int t = (int)(phase >> 16);                       /* 0..65535 */
        int v = (t < 32768 ? t : 65535 - t) - 16384;
        buf[i] = buf[i + 1] = (short)(v / 2);
    }
}

int main(void) {
    if (audio_stop() != 0) { say("audiotest: FAIL, no sound card or another program is playing\n"); return 1; }
    say("audiotest: rising tone, a one second pause in the middle\n");
    uint32_t written = 0, have = 0, used = 0, last = 0;
    int paused_once = 0, back = 0, moved_while_paused = 0;
    uint64_t t0 = sys_ticks();
    while (sys_ticks() - t0 < 1500) {
        while (written < TOTAL) {
            if (used == have) { make(written); have = CHUNK; used = 0; }
            uint32_t len = have - used;
            if (len > TOTAL - written) len = TOTAL - written;
            int n = audio_write(buf + used, len);
            if (n <= 0) break;
            used += (uint32_t)n; written += (uint32_t)n;
        }
        uint32_t p = audio_played();
        if (p < last) back = 1;
        last = p;
        if (!paused_once && p >= TOTAL / 2) {
            audio_pause(1);
            uint32_t at = audio_played();
            uint64_t s = sys_ticks();
            while (sys_ticks() - s < 100) sys_yield();
            if (audio_played() != at) moved_while_paused = 1;
            audio_pause(0);
            paused_once = 1;
        }
        if (written == TOTAL && p == TOTAL) break;
        sys_yield();
    }
    uint64_t took = sys_ticks() - t0;                     /* 100 per second */
    audio_stop();
    {   /* the numbers behind the verdict */
        char line[96]; int k = 0;
        uint32_t v[3] = { written, last, (uint32_t)took };
        const char* name[3] = { "audiotest: written ", " heard ", " ticks " };
        for (int i = 0; i < 3; i++) {
            for (const char* c = name[i]; *c; c++) line[k++] = *c;
            char d[12]; int n = 0; uint32_t x = v[i];
            do { d[n++] = (char)('0' + x % 10); x /= 10; } while (x);
            while (n) line[k++] = d[--n];
        }
        line[k++] = '\n'; line[k] = 0; say(line);
    }
    if (last != TOTAL) say("audiotest: FAIL, the position did not reach the end\n");
    else if (back) say("audiotest: FAIL, the position went back\n");
    else if (moved_while_paused) say("audiotest: FAIL, it kept playing while paused\n");
    else if (took < 560 || took > 700) say("audiotest: FAIL, five seconds and a pause did not take about six seconds\n");
    else say("audiotest: OK\n");
    return 0;
}
