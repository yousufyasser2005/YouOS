/* Host test for user/src/media/audio_src.h. Usage: audiosrc_test <tests/host/media/data> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64;
#include "user/src/media/audio_src.h"

static int fails = 0;
static void ck(int c, const char* m) { printf("  %s  %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }
typedef struct { const u8* p; long n, at; } mem_t;
static long mem_read(void* c, u8* b, u32 cap) {
    mem_t* m = c; long n = m->n - m->at; if (n > (long)cap) n = cap; if (n > 1000) n = 1000;
    memcpy(b, m->p + m->at, n); m->at += n; return n;
}
static audio_src_t a;
static void mem_pos(void* c, u32 off) { mem_t* m = c; m->at = (long)off < m->n ? (long)off : m->n; }
#define CAP 700000
static short out[CAP];
static const char* open_mem(mem_t* m, const u8* p, long n) { m->p = p; m->n = n; m->at = 0; return audio_src_open(&a, mem_read, m, (u32)n); }
static long drain(u32 piece) {
    long total = 0, got;
    while (total + (long)piece <= CAP && (got = audio_src_read(&a, out + total, piece)) > 0) total += got;
    return total;
}
static void le(u8* p, u32 v, int n) { for (int i = 0; i < n; i++) p[i] = (u8)(v >> (8 * i)); }
/* a WAV whose sample i of channel c is f(i, c) */
static u8* wav(u32 rate, u32 ch, u32 bits, u32 frames, int (*f)(u32, u32), long* len) {
    u32 bytes = frames * ch * bits / 8, n = 44 + bytes;
    u8* p = calloc(n, 1);
    memcpy(p, "RIFF", 4); le(p + 4, n - 8, 4); memcpy(p + 8, "WAVEfmt ", 8); le(p + 16, 16, 4);
    le(p + 20, 1, 2); le(p + 22, ch, 2); le(p + 24, rate, 4); le(p + 28, rate * ch * bits / 8, 4);
    le(p + 32, ch * bits / 8, 2); le(p + 34, bits, 2); memcpy(p + 36, "data", 4); le(p + 40, bytes, 4);
    u8* q = p + 44;
    for (u32 i = 0; i < frames; i++) for (u32 c = 0; c < ch; c++, q += bits / 8) {
        int v = f(i, c);
        if (bits == 8) q[0] = (u8)((v >> 8) + 128); else if (bits == 16) le(q, (u32)v, 2); else le(q, (u32)v << 8, 3);
    }
    *len = n; return p;
}
static int ramp(u32 i, u32 c) { return (int)(i % 3000) * 8 - 12000 + (int)c * 100; }
static int flat(u32 i, u32 c) { (void)i; return c ? -5120 : 2560; }

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    mem_t m; long n; u8* w = wav(48000, 2, 16, 20000, ramp, &n);
    int ok = !open_mem(&m, w, n) && a.kind == AUDIO_WAV && a.length_ms == 416;
    long got = drain(777 * 2);
    for (long i = 0; ok && i < got; i++) ok = out[i] == ramp((u32)(i / 2), (u32)(i % 2));
    ck(ok && got == 40000, "48 kHz stereo WAV passes through unchanged");
    free(w);
    for (int k = 0; k < 4; k++) {
        static const u32 rate[4] = { 44100, 22050, 8000, 96000 };
        w = wav(rate[k], 2, 16, rate[k] / 2, flat, &n);                    /* half a second */
        ok = !open_mem(&m, w, n); got = drain(4096);
        long want = 48000;                                                 /* values */
        ok = ok && labs(got - want) <= 16;
        for (long i = 0; ok && i < got; i++) ok = out[i] == flat(0, (u32)(i % 2));
        char msg[80]; snprintf(msg, sizeof msg, "%u Hz becomes 48000 Hz with the same duration", rate[k]);
        ck(ok, msg);
        free(w);
    }
    w = wav(24000, 1, 16, 100, ramp, &n);
    ok = !open_mem(&m, w, n) && drain(4096) >= 396;
    ok = ok && out[0] == -12000 && out[1] == -12000 && out[2] == -11996 && out[4] == -11992;
    ck(ok, "mono goes to both sides, in-between samples are interpolated");
    free(w);
    for (u32 bits = 8; bits <= 24; bits += 16) {
        w = wav(48000, 2, bits, 1000, flat, &n);
        ok = !open_mem(&m, w, n) && drain(4096) == 2000 && out[0] == 2560 && out[1] == -5120;
        ck(ok, bits == 8 ? "8-bit WAV" : "24-bit WAV");
        free(w);
    }
    w = wav(48000, 2, 16, 3000, ramp, &n);
    ok = !open_mem(&m, w, n - 4001) && drain(4096) == (12000 - 4001) / 4 * 2;
    ck(ok, "a cut-off WAV plays what is there");
    le(w + 20, 3, 2);
    { const char* why = open_mem(&m, w, n); ck(why && !strcmp(why, "only PCM WAV files are supported"), "a float WAV is refused"); }
    free(w);

    char path[512];
    static const char* files[3] = { "fmix.flac", "m441.mp3", "mtag.mp3" };
    static const u32 frames[3] = { 5000, 6615, 6615 }, rates[3] = { 44100, 44100, 44100 };
    for (int k = 0; k < 3; k++) {
        snprintf(path, sizeof path, "%s/%s", argv[1], files[k]);
        FILE* f = fopen(path, "rb"); if (!f) return 1;
        static u8 buf[200000]; long len = (long)fread(buf, 1, sizeof buf, f); fclose(f);
        const char* why = open_mem(&m, buf, len); got = why ? 0 : drain(4096);
        long values = (long)((u64)frames[k] * 48000 / rates[k]) * 2;
        ok = !why && got >= values - 8 && got < values + 8000 &&        /* MP3 adds padding */
             a.length_ms >= 100 && a.length_ms < 250;
        char msg[96]; snprintf(msg, sizeof msg, "%s: opens, converts, and knows its length", files[k]);
        if (!ok) printf("        %s got %ld want %ld len %u\n", why ? why : "", got, values, a.length_ms);
        ck(ok, msg);
        u32 seed = 7;
        static u8 t[200000];
        for (int i = 0; i < 300; i++) {
            memcpy(t, buf, len);
            for (int b = 0; b < 4; b++) { seed = seed * 1103515245u + 12345u; t[(seed >> 4) % (i & 1 ? 64 : len)] ^= (u8)(seed >> 24); }
            if (!open_mem(&m, t, i % 5 ? len : (long)(seed % len))) drain(4096);
        }
    }
    { const char* why = open_mem(&m, (const u8*)"hello there, not music", 22); ck(why != 0, "text is not a sound file"); }
    { u32 seed = 3; w = wav(44100, 2, 16, 200, ramp, &n); u8* t = malloc(n);
      for (int i = 0; i < 3000; i++) {
          memcpy(t, w, n); for (int b = 0; b < 3; b++) { seed = seed * 1103515245u + 12345u; t[(seed >> 4) % 44] ^= (u8)(seed >> 24); }
          if (!open_mem(&m, t, n)) drain(4096);
      }
      free(t); free(w); ck(1, "damaged headers stay in bounds"); }
    /* seeking */
    w = wav(8000, 2, 16, 8000 * 4, ramp, &n);
    ok = !open_mem(&m, w, n) && audio_src_seek(&a, mem_pos, 2500, (u32)n) == 2500;
    got = drain(4096);
    ok = ok && got > 144000 - 16 && got <= 144000 && out[0] == ramp(20000, 0) && out[1] == ramp(20000, 1) && out[12] == ramp(20001, 0);
    if (!ok) printf("        wav got %ld out %d\n", got, out[0]);
    ck(ok, "WAV: a jump lands on the exact sample");
    ok = audio_src_seek(&a, mem_pos, 999999, (u32)n) == 4000 && drain(4096) == 0
         && audio_src_seek(&a, mem_pos, 0, (u32)n) == 0 && (got = drain(4096)) > 384000 - 16 && got <= 384000;
    ck(ok, "WAV: past the end is the end, and back to the start works");
    free(w);
    for (int k = 0; k < 2; k++) {
        snprintf(path, sizeof path, "%s/%s", argv[1], k ? "seek.mp3" : "seek.flac");
        FILE* f = fopen(path, "rb"); if (!f) return 1;
        static u8 buf[200000]; long len = (long)fread(buf, 1, sizeof buf, f); fclose(f);
        static short ref[CAP * 2]; long all = 0;
        ok = !open_mem(&m, buf, len);
        while ((got = audio_src_read(&a, ref + all, 4096)) > 0) all += got;
        static const u32 to[7] = { 3000, 250, 4750, 0, 5900, 2999, 1 };
        for (int i = 0; i < 7; i++) {
            u32 at = audio_src_seek(&a, mem_pos, to[i], (u32)len);
            got = drain(4096);
            long from = (long)at * 96;
            int good = at == to[i] && (k ? got <= all - from + 9000 && got >= all - from - 24000 : got == all - from);
            if (!k && good) good = !memcmp(out, ref + from, (size_t)got * 2);
            if (!good) printf("        to %u at %u got %ld want %ld\n", to[i], at, got, all - from);
            ok = ok && good;
        }
        ck(ok, k ? "MP3: jumps back and forth leave the right amount to play"
                 : "FLAC: jumps back and forth give exactly the samples of that time");
        u32 seed = 11;
        static u8 t[200000];
        for (int i = 0; i < 400; i++) {
            memcpy(t, buf, len);
            for (int b = 0; b < 40; b++) { seed = seed * 1103515245u + 12345u; t[(seed >> 4) % len] ^= (u8)(seed >> 24); }
            long cut = i % 3 ? len : (long)(seed % len);
            if (!open_mem(&m, t, cut)) { audio_src_seek(&a, mem_pos, seed % 7000, (u32)len); drain(4096); }
        }
        ck(1, k ? "MP3: jumps in damaged files stay in bounds" : "FLAC: jumps in damaged files stay in bounds");
    }
    printf(fails ? "audiosrc_test: %d FAILED\n" : "audiosrc_test: all passed\n", fails);
    return fails != 0;
}
