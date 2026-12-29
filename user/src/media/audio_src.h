/*
 * A sound file as a stream of what audio_write() takes: signed 16-bit, 48000 Hz,
 * stereo. WAV (8/16/24-bit PCM), FLAC and MP3, mono or stereo, any usual rate.
 * Integer only here; MP3 needs mp3_fp.c linked. The includer typedefs
 * u8/u16/u32/u64/s64.
 *
 *   audio_src_t* a = malloc(sizeof *a);       about 200 KB
 *   const char* why = audio_src_open(a, read, ctx, file_size);
 *   while ((n = audio_src_read(a, out, values)) > 0) ...    n is even
 *   n == 0: end.  n < 0: the file is damaged from here on.
 * To start again, rewind the source and open once more. To jump elsewhere:
 * audio_src_seek(), below.
 */
#ifndef YOUOS_AUDIO_SRC_H
#define YOUOS_AUDIO_SRC_H

#include "flac.h"
#include "mp3.h"

#define AUDIO_OUT_RATE 48000u

/* Up to cap bytes into buf: 0 = end of file, < 0 = failed. */
typedef long (*audio_read_fn)(void* ctx, u8* buf, u32 cap);

enum { AUDIO_WAV = 1, AUDIO_FLAC, AUDIO_MP3 };

typedef struct {
    audio_read_fn read;
    void* ctx;
    u8 head[4096];                 /* the first bytes, kept for the decoder to read again */
    u32 head_len, head_at;
    int kind;
    u32 rate, channels;
    u32 length_ms;                 /* 0 = unknown; an estimate for some MP3s */
    u32 wav_bytes, wav_left;       /* WAV: bytes of one sample, data still unread */
    u32 taken;                     /* MP3: bytes handed to its decoder */
    /* decoded, not yet converted */
    short pcm[4096];
    u32 have, used;                /* frames */
    int ended, failed;
    short prev[2], cur[2];
    u32 frac;
    int primed;
    u32 got;                       /* bytes taken from the source */
    u32 data_at, data_len;         /* where the sound starts; its length (WAV) */
    flac_t flac;
    mp3_t mp3;
} audio_src_t;

static long audio__read(void* ctx, u8* buf, u32 cap) {
    audio_src_t* a = (audio_src_t*)ctx;
    if (a->head_at < a->head_len) {
        u32 n = a->head_len - a->head_at;
        if (n > cap) n = cap;
        for (u32 i = 0; i < n; i++) buf[i] = a->head[a->head_at + i];
        a->head_at += n;
        return (long)n;
    }
    long n = a->read(a->ctx, buf, cap);
    if (n > 0) a->got += (u32)n;
    return n;
}
static long audio__mp3_read(void* ctx, u8* buf, unsigned int cap) {
    long n = audio__read(ctx, buf, cap);
    if (n > 0) ((audio_src_t*)ctx)->taken += (u32)n;
    return n;
}

/* Exactly n bytes, or 0. */
static int audio__take(audio_src_t* a, u8* buf, u32 n) {
    while (n) {
        long got = audio__read(a, buf, n);
        if (got <= 0) return 0;
        buf += got;
        n -= (u32)got;
    }
    return 1;
}

static int audio__skip(audio_src_t* a, u32 n) {
    u8 junk[256];
    while (n) {
        u32 k = n < sizeof junk ? n : (u32)sizeof junk;
        if (!audio__take(a, junk, k)) return 0;
        n -= k;
    }
    return 1;
}

static u32 audio__le16(const u8* p) { return (u32)p[0] | ((u32)p[1] << 8); }
static u32 audio__le32(const u8* p) { return audio__le16(p) | (audio__le16(p + 2) << 16); }

static const char* audio__wav(audio_src_t* a) {
    u8 h[40];
    if (!audio__take(a, h, 12)) return "damaged WAV file";
    int have_fmt = 0;
    for (;;) {
        if (!audio__take(a, h, 8)) return "damaged WAV file";
        u32 n = audio__le32(h + 4);
        int fmt = h[0] == 'f' && h[1] == 'm' && h[2] == 't' && h[3] == ' ';
        if (h[0] == 'd' && h[1] == 'a' && h[2] == 't' && h[3] == 'a') {
            if (!have_fmt) return "damaged WAV file";
            u32 frame = a->wav_bytes * a->channels;
            a->wav_left = n - n % frame;
            a->length_ms = (u32)((u64)(n / frame) * 1000 / a->rate);
            return 0;
        }
        if (fmt) {
            u32 k = n < 40 ? n : 40;
            if (n < 16 || !audio__take(a, h, k) || !audio__skip(a, n - k + (n & 1))) return "damaged WAV file";
            u32 code = audio__le16(h), bits = audio__le16(h + 14);
            if (code == 0xFFFE && k >= 26) code = audio__le16(h + 24);      /* extensible */
            a->channels = audio__le16(h + 2);
            a->rate = audio__le32(h + 4);
            a->wav_bytes = bits / 8;
            if (code != 1 || (bits != 8 && bits != 16 && bits != 24)) return "only PCM WAV files are supported";
            have_fmt = 1;
        } else if (!audio__skip(a, n + (n & 1))) {
            return "damaged WAV file";
        }
    }
}

/* MP3 length from the first frame the decoder found (so tags of any size are
 * behind us): the frame count of a Xing / Info header, or else the rest of the
 * file at that frame's bit rate. h starts at or just before the frame; rest is
 * the file size from h on. */
static u32 audio__mp3_ms(const u8* h, u32 n, u32 rest) {
    static const u16 v1[15] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 };
    static const u16 v2[15] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 };
    static const u32 hz[3] = { 44100, 48000, 32000 };
    for (u32 at = 0; at + 4 <= n; at++) {
        u32 ver = (h[at + 1] >> 3) & 3, br = h[at + 2] >> 4, sr = (h[at + 2] >> 2) & 3;
        if (h[at] != 0xFF || (h[at + 1] & 0xE6) != 0xE2 || ver == 1 || br == 0 || br == 15 || sr == 3) continue;
        u32 rate = hz[sr] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
        u32 spf = ver == 3 ? 1152 : 576;
        u32 mono = (h[at + 3] >> 6) == 3;
        u32 x = at + 4 + (ver == 3 ? (mono ? 17 : 32) : (mono ? 9 : 17));
        if (x + 12 <= n && ((h[x] == 'X' && h[x + 1] == 'i') || (h[x] == 'I' && h[x + 1] == 'n')) && (h[x + 7] & 1)) {
            u32 frames = ((u32)h[x + 8] << 24) | ((u32)h[x + 9] << 16) | ((u32)h[x + 10] << 8) | h[x + 11];
            return (u32)((u64)frames * spf * 1000 / rate);
        }
        u32 kbps = ver == 3 ? v1[br] : v2[br];
        return rest > at ? (u32)((u64)(rest - at) * 8 / kbps) : 0;
    }
    return 0;
}

/* Decode the next piece into pcm. 0 when there is no more. */
static int audio__decode(audio_src_t* a) {
    a->used = a->have = 0;
    if (a->ended) return 0;
    long n = 0;
    if (a->kind == AUDIO_FLAC) {
        n = flac_read(&a->flac, a->pcm, 4096 / a->channels);
    } else if (a->kind == AUDIO_MP3) {
        mp3_frame_t f;
        n = mp3_next(&a->mp3, a->pcm, &f);
        if (n > 0 && ((u32)f.channels != a->channels || (u32)f.rate != a->rate)) n = -1;
    } else {
        u8 raw[6144];
        u32 frame = a->wav_bytes * a->channels;
        u32 want = 1024 * frame;
        if (want > a->wav_left) want = a->wav_left;
        u32 got = 0;
        while (got < want) {
            long k = audio__read(a, raw + got, want - got);
            if (k < 0) { n = -1; break; }
            if (!k) { a->wav_left = got; break; }            /* a cut-off file just ends */
            got += (u32)k;
        }
        if (n >= 0) {
            u32 frames = got / frame;
            a->wav_left -= got < a->wav_left ? got : a->wav_left;
            for (u32 i = 0; i < frames * a->channels; i++) {
                const u8* p = raw + i * a->wav_bytes;
                a->pcm[i] = a->wav_bytes == 1 ? (short)((p[0] - 128) * 256)
                          : (short)audio__le16(p + a->wav_bytes - 2);
            }
            n = (long)frames;
        }
    }
    if (n <= 0) { a->ended = 1; a->failed = n < 0; return 0; }
    a->have = (u32)n;
    return 1;
}

/* One source frame as stereo. */
static int audio__frame(audio_src_t* a, short* lr) {
    if (a->used == a->have && !audio__decode(a)) return 0;
    const short* p = a->pcm + a->used++ * a->channels;
    lr[0] = p[0];
    lr[1] = a->channels == 2 ? p[1] : p[0];
    return 1;
}

static const char* audio_src_open(audio_src_t* a, audio_read_fn read, void* ctx, u32 file_size) {
    a->read = read; a->ctx = ctx;
    a->head_len = a->head_at = 0;
    a->kind = 0; a->rate = a->channels = a->length_ms = 0;
    a->wav_bytes = a->wav_left = 0;
    a->have = a->used = a->frac = 0;
    a->ended = a->failed = a->primed = 0;
    while (a->head_len < sizeof a->head) {
        long n = read(ctx, a->head + a->head_len, (u32)sizeof a->head - a->head_len);
        if (n < 0) return "could not read the file";
        if (!n) break;
        a->head_len += (u32)n;
    }
    const u8* h = a->head;
    u32 n = a->head_len;
    a->got = n;
    a->data_at = a->data_len = 0;
    int flac = n >= 4 && h[0] == 'f' && h[1] == 'L' && h[2] == 'a' && h[3] == 'C';
    if (n >= 12 && h[0] == 'R' && h[1] == 'I' && h[2] == 'F' && h[3] == 'F' && h[8] == 'W' && h[9] == 'A') {
        a->kind = AUDIO_WAV;
        const char* why = audio__wav(a);
        if (why) return why;
        a->data_at = a->got - (a->head_len - a->head_at);
        a->data_len = a->wav_left;
    } else if (flac) {
        a->kind = AUDIO_FLAC;
        int e = flac_open(&a->flac, audio__read, a);
        if (e) return flac_error_str(e);
        a->rate = a->flac.rate;
        a->channels = a->flac.channels;
        a->length_ms = (u32)(a->flac.total * 1000 / a->rate);
        a->data_at = a->got - (a->head_len - a->head_at) - (a->flac.len - a->flac.pos);
    } else {
        a->kind = AUDIO_MP3;
        if (!mp3_frame || !mp3_reset) return "MP3 support is not built in";
        a->taken = 0;
        mp3_open(&a->mp3, audio__mp3_read, a);
        mp3_frame_t f;
        int got = mp3_next(&a->mp3, a->pcm, &f);
        if (got <= 0) return "not a WAV, FLAC or MP3 file";
        a->rate = (u32)f.rate;
        a->channels = (u32)f.channels;
        a->have = (u32)got;
        u32 start = a->mp3.at - (u32)f.bytes, held = a->mp3.len - start;
        u32 offset = a->taken - held;                        /* where buf[start] sits in the file */
        a->data_at = offset;
        a->length_ms = audio__mp3_ms(a->mp3.buf + start, held, file_size > offset ? file_size - offset : 0);
    }
    if (a->channels < 1 || a->channels > 2) return "only mono and stereo are supported";
    if (a->rate < 8000 || a->rate > 192000) return "unsupported sample rate";
    return 0;
}

/* Linear interpolation between neighbouring source frames. frac counts in
 * 1/48000 of a source frame, so there is no drift. */
static long audio_src_read(audio_src_t* a, short* out, u32 values) {
    u32 n = 0;
    if (!a->primed) {
        if (!audio__frame(a, a->cur)) return a->failed ? -1 : 0;
        a->prev[0] = a->cur[0]; a->prev[1] = a->cur[1];
        a->frac = AUDIO_OUT_RATE;                  /* the first output is the first frame */
        a->primed = 1;
    }
    while (n + 2 <= values) {
        while (a->frac > AUDIO_OUT_RATE) {
            a->prev[0] = a->cur[0]; a->prev[1] = a->cur[1];
            if (!audio__frame(a, a->cur)) return n ? (long)n : a->failed ? -1 : 0;
            a->frac -= AUDIO_OUT_RATE;
        }
        for (int c = 0; c < 2; c++)
            out[n++] = (short)(a->prev[c] + (int)(((s64)a->cur[c] - a->prev[c]) * a->frac / AUDIO_OUT_RATE));
        a->frac += a->rate;
    }
    return (long)n;
}

/* ---- seeking ---- */

/* Move the source so that the next read starts at this byte of the file. */
typedef void (*audio_pos_fn)(void* ctx, u32 offset);

/* About which byte of the file holds this time: a caller that loads the file as
 * it goes can fetch that far before it seeks. */
static u32 audio_src_seek_offset(const audio_src_t* a, u32 ms, u32 file_size) {
    if (!a->length_ms || file_size <= a->data_at) return a->data_at;
    if (ms > a->length_ms) ms = a->length_ms;
    u32 bytes = a->kind == AUDIO_WAV ? a->data_len : file_size - a->data_at;
    return a->data_at + (u32)((u64)bytes * ms / a->length_ms);
}

/* The first whole frame at or after `from`; a frame's two checksums tell a real
 * one from bytes that only look like its start. 1 = decoded, *at = its byte. */
static int audio__flac_find(audio_src_t* a, audio_pos_fn pos, u32 from, u32 end, u32* at) {
    u32 stop = end - from > 512u * 1024 ? from + 512u * 1024 : end;
    while (from + 1 < stop) {
        pos(a->ctx, from);
        long n = a->read(a->ctx, a->head, (u32)sizeof a->head);
        if (n < 2) return 0;
        long i = 0;
        while (i + 1 < n && !(a->head[i] == 0xFF && (a->head[i + 1] & 0xFE) == 0xF8)) i++;
        if (i + 1 >= n) { from += (u32)n - 1; continue; }     /* the last byte may begin one */
        u32 c = from + (u32)i;
        pos(a->ctx, c);
        flac_restart(&a->flac);
        if (flac_frame(&a->flac) == 1) { *at = c; return 1; }
        from = c + 1;
    }
    return 0;
}

/* FLAC has no index we can rely on: guess a byte, see what time the frame there
 * says it is, and narrow down. Then drop the samples before the target. */
static u32 audio__flac_seek(audio_src_t* a, audio_pos_fn pos, u32 ms, u32 file_size) {
    flac_t* f = &a->flac;
    u64 total = f->total, want = (u64)ms * a->rate / 1000;
    if (want >= total) want = total - 1;
    u32 lo = a->data_at, hi = file_size, best = a->data_at, at;
    u64 lo_s = 0, hi_s = total;
    u32 margin = (u32)((u64)(file_size - a->data_at) * f->max_block / total) + 64;
    for (int i = 0; i < 24 && hi > lo && hi_s > lo_s && want >= lo_s; i++) {
        u32 guess = lo + (u32)((u64)(hi - lo) * (want - lo_s) / (hi_s - lo_s));
        guess = guess > lo + margin ? guess - margin : lo;
        if (i >= 12) guess = lo + (hi - lo) / 2;              /* very uneven file: just halve */
        if (!audio__flac_find(a, pos, guess, file_size, &at) || f->at > want) {
            if (guess == lo) break;
            hi = guess;
            if (f->have && f->at > want) hi_s = f->at;
            f->have = 0;
            continue;
        }
        best = at;
        if (want - f->at < a->rate) break;                    /* within a second */
        lo = at + 1;
        lo_s = f->at + f->have;
    }
    pos(a->ctx, best);
    flac_restart(f);
    u64 s = 0;
    for (;;) {
        if (flac_frame(f) != 1) { a->ended = 1; f->have = f->used = 0; return (u32)(want * 1000 / a->rate); }
        s = f->at;
        if (s + f->have > want) break;
    }
    f->used = want > s ? (u32)(want - s) : 0;
    return (u32)((s + f->used) * 1000 / a->rate);
}

/* Carry on from about `ms`. Returns the time it really is at: exact for WAV and
 * FLAC, an estimate for MP3 (a variable bit rate can be some seconds off).
 * Does nothing and returns 0 if the length is unknown. */
static u32 audio_src_seek(audio_src_t* a, audio_pos_fn pos, u32 ms, u32 file_size) {
    if (!a->length_ms) return 0;
    if (ms > a->length_ms) ms = a->length_ms;
    a->head_len = a->head_at = 0;                 /* from here on reads come from the source */
    a->have = a->used = a->frac = 0;
    a->ended = a->failed = a->primed = 0;
    if (a->kind == AUDIO_WAV) {
        u32 frame = a->wav_bytes * a->channels;
        u64 n = (u64)ms * a->rate / 1000;
        if (n > a->data_len / frame) n = a->data_len / frame;
        pos(a->ctx, a->data_at + (u32)n * frame);
        a->wav_left = a->data_len - (u32)n * frame;
        return (u32)(n * 1000 / a->rate);
    }
    if (a->kind == AUDIO_FLAC) return audio__flac_seek(a, pos, ms, file_size);
    pos(a->ctx, audio_src_seek_offset(a, ms, file_size));
    mp3_open(&a->mp3, audio__mp3_read, a);
    a->ended = 1;
    for (int i = 0; i < 64; i++) {                /* skip what only looked like a frame */
        mp3_frame_t f;
        int n = mp3_next(&a->mp3, a->pcm, &f);
        if (n <= 0) break;
        if ((u32)f.channels == a->channels && (u32)f.rate == a->rate) {
            a->have = (u32)n;
            a->ended = 0;
            break;
        }
    }
    return ms;
}

#endif /* YOUOS_AUDIO_SRC_H */
