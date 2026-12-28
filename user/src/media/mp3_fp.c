/*
 * MP3 frame decoder: minimp3 (public domain, see docs/licenses/minimp3.txt)
 * behind an interface of integers and pointers, as *_fp.c files need. This is
 * the only file that includes it, and it is built with SSE2.
 */
#include <stddef.h>
#include <stdint.h>
#include "mp3.h"

/* The compiler must not turn these loops back into calls to themselves. */
#define NO_CALLS __attribute__((optimize("no-tree-loop-distribute-patterns")))
static NO_CALLS void* mp3_memmove(void* d, const void* s, size_t n) {
    unsigned char* a = d; const unsigned char* b = s;
    if (a < b) for (size_t i = 0; i < n; i++) a[i] = b[i];
    else while (n--) a[n] = b[n];
    return d;
}
static NO_CALLS void* mp3_memset(void* d, int c, size_t n) {
    unsigned char* a = d;
    for (size_t i = 0; i < n; i++) a[i] = (unsigned char)c;
    return d;
}
static NO_CALLS int mp3_memcmp(const void* x, const void* y, size_t n) {
    const unsigned char* a = x; const unsigned char* b = y;
    for (size_t i = 0; i < n; i++) if (a[i] != b[i]) return a[i] - b[i];
    return 0;
}
#define memcmp  mp3_memcmp
#define memcpy  mp3_memmove
#define memmove mp3_memmove
#define memset  mp3_memset

#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD          /* the SIMD headers pull in libc */
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

_Static_assert(sizeof(mp3dec_t) <= sizeof(mp3_state_t), "mp3_state_t is too small");

void mp3_reset(mp3_state_t* s) { mp3dec_init((mp3dec_t*)s); }

/* Uses about 16 KB of stack. */
int mp3_frame(mp3_state_t* s, const unsigned char* in, int len, short* pcm, mp3_frame_t* out) {
    mp3dec_frame_info_t info;
    int n = mp3dec_decode_frame((mp3dec_t*)s, in, len, pcm, &info);
    out->bytes = info.frame_bytes;
    out->channels = info.channels;
    out->rate = info.hz;
    return n;
}
