/*
 * MP3 as a stream. Integers only; the floating point is all in mp3_fp.c, which
 * the program must link. The includer typedefs u8/u32.
 *
 *   static mp3_t m;                          about 40 KB, not on the stack
 *   mp3_open(&m, read, ctx);
 *   while ((n = mp3_next(&m, pcm, &f)) > 0)  n frames; f.rate, f.channels
 *   n == 0: end of file.  n < 0: the read failed, or no MP3 audio at all.
 *
 * pcm needs MP3_PCM_SAMPLES entries. Tags and junk are skipped.
 */
#ifndef YOUOS_MP3_H
#define YOUOS_MP3_H

#define MP3_PCM_SAMPLES 2304
#define MP3_BUF 32768

typedef struct { unsigned long long opaque[1024]; } mp3_state_t;
typedef struct { int bytes, channels, rate; } mp3_frame_t;

/* Weak: a build without mp3_fp.c (some desktop tests) still links, and audio_src.h
 * then says MP3 is not included. The OS build links mp3_fp.o. */
void mp3_reset(mp3_state_t* s) __attribute__((weak));
int  mp3_frame(mp3_state_t* s, const unsigned char* in, int len, short* pcm, mp3_frame_t* out) __attribute__((weak));

/* Up to cap bytes into buf: 0 = end of file, < 0 = failed. */
typedef long (*mp3_read_fn)(void* ctx, unsigned char* buf, unsigned int cap);

typedef struct {
    mp3_read_fn read;
    void* ctx;
    unsigned int at, len, skip;
    int eof, failed, started;
    unsigned long long decoded;    /* frames produced so far */
    mp3_state_t state;
    unsigned char buf[MP3_BUF];
} mp3_t;

static void mp3_open(mp3_t* m, mp3_read_fn read, void* ctx) {
    m->read = read; m->ctx = ctx;
    m->at = m->len = m->skip = 0;
    m->eof = m->failed = m->started = 0;
    m->decoded = 0;
    mp3_reset(&m->state);
}

static void mp3_fill(mp3_t* m) {
    if (m->at) {
        for (unsigned int i = m->at; i < m->len; i++) m->buf[i - m->at] = m->buf[i];
        m->len -= m->at;
        m->at = 0;
    }
    while (!m->eof && m->len < MP3_BUF) {
        long n = m->read(m->ctx, m->buf + m->len, MP3_BUF - m->len);
        if (n <= 0) { m->eof = 1; if (n < 0) m->failed = 1; break; }
        m->len += (unsigned int)n;
    }
}

static int mp3_next(mp3_t* m, short* pcm, mp3_frame_t* f) {
    for (;;) {
        /* minimp3 wants several frames ahead to be sure of where one starts */
        if (m->len - m->at < MP3_BUF / 2 && !m->eof) mp3_fill(m);
        if (m->failed) return -1;
        const unsigned char* p = m->buf + m->at;
        unsigned int have = m->len - m->at;
        if (m->skip) {
            unsigned int n = m->skip < have ? m->skip : have;
            m->at += n; m->skip -= n;
            if (!n) return m->started ? 0 : -1;
            continue;
        }
        /* an ID3v2 tag (cover pictures can look like audio): step over it */
        if (have >= 10 && p[0] == 'I' && p[1] == 'D' && p[2] == '3' && !((p[6] | p[7] | p[8] | p[9]) & 128)) {
            m->skip = 10 + (((unsigned int)p[6] << 21) | ((unsigned int)p[7] << 14) | ((unsigned int)p[8] << 7) | p[9])
                      + ((p[5] & 16) ? 10 : 0);
            continue;
        }
        if (!have) return m->started ? 0 : -1;
        int n = mp3_frame(&m->state, p, (int)have, pcm, f);
        if (f->bytes <= 0) {                     /* nothing usable in what is left */
            if (m->eof) return m->started ? 0 : -1;
            unsigned int before = have;
            mp3_fill(m);
            if (m->len - m->at == before) m->at = m->len;     /* a full buffer of junk */
            continue;
        }
        m->at += (unsigned int)f->bytes;
        if (n > 0) { m->started = 1; m->decoded += (unsigned int)n; return n; }
    }
}

#endif /* YOUOS_MP3_H */
