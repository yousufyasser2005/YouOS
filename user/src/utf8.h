/* utf8.h -- characters in UTF-8 text (pure logic, no libc, no syscalls; docs/utf8.md).
 *
 * A "character" is one code point and takes one 8 px cell. A byte that is not part of a valid sequence (overlong,
 * surrogate, above U+10FFFF, cut short) is a character of its own, one byte long: it is shown as a box, can be stepped
 * over and deleted, and is never rewritten. Positions are byte offsets; a "boundary" is where a character starts.
 *
 * The functions that take `len` never read s[len] or beyond. The ones for NUL-terminated text stop at the NUL. */
#ifndef UTF8_H
#define UTF8_H

#define U8_BAD 0xFFFDu

/* bytes in the character starting at i (1..4), 0 at or past the end */
static int u8_size(const char* s, int len, int i) {
    if (i >= len) return 0;
    unsigned char c = (unsigned char)s[i];
    int n; unsigned char lo = 0x80, hi = 0xBF;                  /* allowed range of the second byte */
    if (c < 0xC2 || c > 0xF4) return 1;
    if (c < 0xE0) n = 2;
    else if (c < 0xF0) { n = 3; if (c == 0xE0) lo = 0xA0; if (c == 0xED) hi = 0x9F; }
    else { n = 4; if (c == 0xF0) lo = 0x90; if (c == 0xF4) hi = 0x8F; }
    for (int k = 1; k < n; k++) {
        if (i + k >= len) return 1;
        unsigned char d = (unsigned char)s[i + k];
        if (k == 1 ? (d < lo || d > hi) : (d < 0x80 || d > 0xBF)) return 1;
    }
    return n;
}
static unsigned u8_decode(const char* s, int len, int i) {
    int n = u8_size(s, len, i);
    if (n == 0) return 0;
    unsigned char c = (unsigned char)s[i];
    if (n == 1) return c < 0x80 ? c : U8_BAD;
    unsigned v = c & (0x7Fu >> n);
    for (int k = 1; k < n; k++) v = (v << 6) | ((unsigned char)s[i + k] & 0x3F);
    return v;
}
static int u8_next(const char* s, int len, int i) { return i >= len ? len : i + u8_size(s, len, i); }
static int u8_prev(const char* s, int len, int i) {
    if (i <= 0) return 0;
    for (int k = 1; k <= 4 && i - k >= 0; k++) {
        if (((unsigned char)s[i - k] & 0xC0) != 0x80) return u8_size(s, len, i - k) == k ? i - k : i - 1;
    }
    return i - 1;
}
/* the boundary at or before i */
static int u8_snap(const char* s, int len, int i) {
    if (i <= 0) return 0;
    if (i >= len) return len;
    for (int k = 1; k <= 3 && i - k >= 0; k++) {
        if (((unsigned char)s[i - k] & 0xC0) != 0x80) return u8_size(s, len, i - k) > k ? i - k : i;
    }
    return i;
}
/* characters between the boundaries a and b */
static int u8_count(const char* s, int len, int a, int b) { int n = 0; while (a < b && a < len) { a = u8_next(s, len, a); n++; } return n; }
/* the boundary `chars` characters after i */
static int u8_skip(const char* s, int len, int i, int chars) { while (chars > 0 && i < len) { i = u8_next(s, len, i); chars--; } return i; }

/* ---- NUL-terminated text ---- */
static int u8_zsize(const char* s) { return *s ? u8_size(s, 4, 0) : 0; }     /* a NUL is never a continuation byte */
static unsigned u8_step(const char** p) {                                    /* the next character; moves *p past it */
    unsigned cp = u8_decode(*p, 4, 0);
    *p += u8_zsize(*p);
    return cp;
}
static int u8_chars(const char* s) { int n = 0; while (*s) { s += u8_zsize(s); n++; } return n; }
/* bytes of the longest prefix that is at most maxbytes long and ends on a boundary */
static int u8_fit(const char* s, int maxbytes) {
    int k = 0;
    while (s[k]) { int n = u8_zsize(s + k); if (k + n > maxbytes) break; k += n; }
    return k;
}
/* copy at most maxchars whole characters that fit into cap bytes (NUL included); returns the bytes copied */
static int u8_copy(char* d, int cap, const char* s, int maxchars) {
    int k = 0;
    if (cap <= 0) return 0;
    while (s[k] && maxchars > 0) {
        int n = u8_zsize(s + k);
        if (k + n > cap - 1) break;
        for (int j = 0; j < n; j++) d[k + j] = s[k + j];
        k += n; maxchars--;
    }
    d[k] = 0;
    return k;
}

#endif /* UTF8_H */
