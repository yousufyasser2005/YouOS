/* Host test for user/src/media/flac.h and mp3.h. Usage: audio_test <tests/host/media/data> */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64;
#include "user/src/media/flac.h"
#include "user/src/media/mp3.h"

static int fails = 0;
static void ck(int c, const char* m) { printf("  %s  %s\n", c ? "ok  " : "FAIL", m); if (!c) fails++; }
static const char* dir;
static u8* load(const char* name, const char* ext, long* n) {
    char path[512]; snprintf(path, sizeof path, "%s/%s%s", dir, name, ext);
    FILE* f = fopen(path, "rb"); if (!f) { perror(path); exit(1); }
    fseek(f, 0, SEEK_END); *n = ftell(f); rewind(f);
    u8* p = malloc(*n ? *n : 1); if (fread(p, 1, *n, f) != (size_t)*n) exit(1);
    fclose(f); return p;
}
typedef struct { const u8* p; long n, at; u32 step; int fail_at; } src_t;
static long src_read(void* c, u8* buf, u32 cap) {
    src_t* s = c;
    if (s->fail_at && s->at >= s->fail_at) return -1;
    long n = s->n - s->at;
    if (n > (long)cap) n = cap;
    if (n > (long)s->step) n = s->step;
    memcpy(buf, s->p + s->at, n); s->at += n; return n;
}

#define CAP 200000
static short out[CAP];
/* returns samples written; *err holds the final flac_read result */
static long run_flac(const u8* d, long n, u32 step, u32 piece, long* err) {
    static flac_t f; src_t s = { d, n, 0, step, 0 };
    int e = flac_open(&f, src_read, &s);
    if (e) { *err = -e; return 0; }
    long total = 0, got;
    short* b = malloc((size_t)piece * f.channels * 2);
    while ((got = flac_read(&f, b, piece)) > 0 && total + got * (long)f.channels <= CAP) {
        memcpy(out + total, b, (size_t)got * f.channels * 2); total += got * f.channels;
    }
    free(b);
    *err = got;
    return total;
}
static mp3_frame_t last;
static long run_mp3(const u8* d, long n, u32 step, long* err) {
    static mp3_t m; static short pcm[MP3_PCM_SAMPLES]; src_t s = { d, n, 0, step, 0 };
    mp3_open(&m, src_read, &s);
    long total = 0; int got; mp3_frame_t f;
    while ((got = mp3_next(&m, pcm, &f)) > 0 && total + got * f.channels <= CAP) {
        memcpy(out + total, pcm, (size_t)got * f.channels * 2); total += got * f.channels; last = f;
    }
    *err = got;
    return total;
}

/* Mean square difference at the alignment that fits best (decoders differ in how
 * much of the encoder's lead-in they cut). */
static double mp3_error(const short* a, long an, const short* b, long bn, int ch) {
    double best = 1e18;
    long win = bn / ch;
    for (long off = 0; off < 4000 && off < an / ch; off++) {
        long n = an / ch - off < win ? an / ch - off : win;
        if (n < win * 3 / 4) break;
        double sum = 0;
        for (long i = 0; i < n * ch; i++) { double e = a[off * ch + i] - b[i]; sum += e * e; }
        if (sum / (n * ch) < best) best = sum / (n * ch);
    }
    return best;
}

/* A hand-built file for what the encoders never write: a tag in front and an
 * escape-coded (uncompressed) residual partition. 16 samples, -8 .. 7. */
static u8 hb[256]; static u32 hbits;
static void put(u32 v, u32 n) { while (n--) { if (v >> n & 1) hb[hbits / 8] |= (u8)(0x80 >> (hbits % 8)); hbits++; } }
static u32 crc(u32 from, u32 to, u32 poly, int width) {
    u32 c = 0;
    for (u32 i = from; i < to; i++) { c ^= (u32)hb[i] << (width - 8);
        for (int k = 0; k < 8; k++) c = (c << 1) ^ (c >> (width - 1) & 1 ? poly : 0); }
    return c & ((1u << width) - 1);
}
/* bs = samples in the frame (stream maximum: 16), order = fixed predictor,
 * spoil = xor into the header checksum (the frame checksum stays right) */
static long build(u32 bs, u32 order, u32 spoil, long* err) {
    memset(hb, 0, sizeof hb); hbits = 0;
    put('I', 8); put('D', 8); put('3', 8); put(3, 8); put(0, 16); put(5, 32); put(0, 32); put(0, 8);   /* 5 bytes of tag */
    put('f', 8); put('L', 8); put('a', 8); put('C', 8);
    put(0x80, 8); put(34, 24); put(16, 16); put(16, 16); put(0, 24); put(0, 24);
    put(8000, 20); put(0, 3); put(15, 5); put(0, 4); put(16, 32);
    for (int i = 0; i < 4; i++) put(0, 32);
    u32 frame = hbits / 8;
    put(0x7FFC, 15); put(0, 1); put(6, 4); put(4, 4); put(0, 4); put(4, 3); put(0, 1); put(0, 8); put(bs - 1, 8);
    put(crc(frame, hbits / 8, 0x07, 8) ^ spoil, 8);
    put(0, 1); put(8 + order, 6); put(0, 1);             /* fixed predictor */
    for (u32 i = 0; i < order; i++) put(0, 16);
    put(0, 2); put(0, 4); put(15, 4); put(6, 5);         /* one partition, escaped, 6 bits each */
    for (int i = -8; i < (int)bs - 8; i++) put((u32)i & 63, 6);
    hbits = (hbits + 7) / 8 * 8;
    put(crc(frame, hbits / 8, 0x8005, 16), 16);
    return run_flac(hb, hbits / 8, 4096, 64, err);
}
static void hand_built(void) {
    long err, got = build(16, 0, 0, &err);
    int ok = got == 16 && err == 0;
    for (int i = 0; ok && i < 16; i++) ok = out[i] == i - 8;
    ck(ok, "tag in front and an escape-coded partition");
    ck(build(16, 0, 1, &err) == 0 && err == -FLAC_ERR_CORRUPT, "a wrong header checksum is refused");
    ck(build(17, 0, 0, &err) == 0 && err == -FLAC_ERR_CORRUPT, "a block larger than the file declared is refused");
    ck(build(2, 4, 0, &err) == 0 && err == -FLAC_ERR_CORRUPT, "a predictor longer than its block is refused");
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    dir = argv[1];
    static const struct { const char* n; u32 rate, ch; } fl[8] = {
        {"fmix",44100,2}, {"ffixed",48000,2}, {"flpc",44100,2}, {"fmono",8000,1},
        {"fnoise",44100,2}, {"fsilent",44100,2}, {"fwasted",22050,1}, {"f24",96000,2} };
    for (int k = 0; k < 8; k++) {
        long n, pn, err; u8* d = load(fl[k].n, ".flac", &n); u8* want = load(fl[k].n, ".pcm", &pn);
        long got = run_flac(d, n, 4096, 4096, &err);
        int ok = err == 0 && got == pn / 2 && !memcmp(out, want, pn);
        got = run_flac(d, n, 1, 7, &err);                       /* a byte at a time, small pieces */
        ok = ok && err == 0 && got == pn / 2 && !memcmp(out, want, pn);
        static flac_t f; src_t s = { d, n, 0, 4096, 0 };
        ok = ok && flac_open(&f, src_read, &s) == FLAC_OK && f.rate == fl[k].rate && f.channels == fl[k].ch &&
             f.total == (u64)(pn / 2 / fl[k].ch);
        char msg[96]; snprintf(msg, sizeof msg, "%s.flac: exactly the source samples", fl[k].n);
        ck(ok, msg);
        free(d); free(want);
    }
    static const struct { const char* n; int rate, ch; } mp[5] = {
        {"m441",44100,2}, {"mmono",22050,1}, {"mlow",8000,1}, {"mvbr",48000,2}, {"mtag",44100,2} };
    for (int k = 0; k < 5; k++) {
        long n, pn, err; u8* d = load(mp[k].n, ".mp3", &n); short* want = (short*)load(mp[k].n, ".pcm", &pn);
        long got = run_mp3(d, n, 100000, &err);
        double e = mp3_error(out, got, want, pn / 2, mp[k].ch);
        int ok = err == 0 && last.rate == mp[k].rate && last.channels == mp[k].ch && got >= pn / 2 && e < 4.0;
        long again = run_mp3(d, n, 13, &err);
        ok = ok && err == 0 && again == got;
        char msg[96]; snprintf(msg, sizeof msg, "%s.mp3: agrees with ffmpeg's decoder", mp[k].n);
        if (!ok) printf("        got %ld want %ld, mean square %.1f\n", got, pn / 2, e);
        ck(ok, msg);
        free(d); free(want);
    }

    long n, err; u8* d = load("fmix", ".flac", &n);
    run_flac(d, n - 5, 4096, 4096, &err);
    ck(err == -FLAC_ERR_CORRUPT, "a cut-off FLAC file is reported");
    d[n - 100] ^= 4;
    { long got = run_flac(d, n, 4096, 4096, &err);
      ck(err == -FLAC_ERR_CORRUPT && got > 0 && got < 10000, "a flipped bit: the frames before it play, the bad one is not returned"); }
    d[n - 100] ^= 4;
    { static flac_t f; src_t s = { d, n, 0, 512, 2000 }; int e = flac_open(&f, src_read, &s); long r = e; static short b[20000];
      while (!e && (r = flac_read(&f, b, 4096)) > 0) {}
      ck(r == -FLAC_ERR_IO || e == FLAC_ERR_IO, "a failed read is reported as one"); }
    run_flac((const u8*)"RIFF....WAVEfmt nothing here", 28, 4096, 64, &err);
    ck(err == -FLAC_ERR_NOT_FLAC, "another file is not a FLAC file");
    run_mp3((const u8*)"just some text, no audio in it at all", 37, 4096, &err);
    ck(err == -1, "a file without MP3 frames is an error");
    free(d);

    hand_built();

    u32 seed = 1;
    static const char* some[5][2] = { {"fmix",".flac"}, {"flpc",".flac"}, {"m441",".mp3"}, {"mmono",".mp3"}, {"mtag",".mp3"} };
    for (int k = 0; k < 5; k++) {
        d = load(some[k][0], some[k][1], &n);
        int flac = some[k][1][1] == 'f';
        u8* t = malloc(n);
        for (long cut = 0; cut < n; cut += cut < 120 ? 1 : 311) {
            u8* c = malloc(cut ? cut : 1); memcpy(c, d, cut);
            if (flac) run_flac(c, cut, 4096, 4096, &err); else run_mp3(c, cut, 4096, &err);
            free(c);
        }
        for (int i = 0; i < 600; i++) {
            memcpy(t, d, n);
            for (int b = 0; b < 4; b++) {
                seed = seed * 1103515245u + 12345u;
                t[(seed >> 4) % (i & 1 ? 120 : n)] ^= (u8)(seed >> 24);
            }
            if (flac) run_flac(t, n, 4096, 4096, &err); else run_mp3(t, n, 4096, &err);
        }
        free(t); free(d);
    }
    ck(1, "cut-off and damaged files stay in bounds");
    printf(fails ? "audio_test: %d FAILED\n" : "audio_test: all passed\n", fails);
    return fails != 0;
}
