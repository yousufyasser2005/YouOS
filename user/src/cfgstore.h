/*
 * cfgstore.h -- versioned key/value settings store (pure logic, no libc, no syscalls).
 *
 * File: /ycfs/yos.conf, plain text, one "key=value" per line:
 *
 *     # YouOS settings ...
 *     version=1
 *     accent=58A6FF
 *     icon0.x=60
 *     wallpaper=/ycfs/pictures/lake.jpg
 *     #end
 *
 * Why not the old fixed binary blob (CfgBlob in desktop.c): adding a field changed
 * sizeof(), and every existing settings file then failed to load. Here
 *   - a key that a build does not know is KEPT and written back (older and newer builds
 *     never wipe each other's settings),
 *   - a missing key simply means "use the default",
 *   - the reader is tolerant (CRLF, blank lines, comments, junk lines, duplicates: the last
 *     one wins) and counts what it skipped instead of failing,
 *   - "#end" is the last line; a file without it was probably cut short (the caller can log it).
 *
 * Keys: 1..CS_KEY_MAX chars of [a-z0-9_.]. Values: 0..CS_VAL_MAX chars, no newline, no
 * leading/trailing blanks. Entries keep their insertion order, so saving is stable.
 *
 * cs_import_v0() reads the old yos.cfg blob (magic 0xC0DE5E17) and produces the same keys,
 * so an existing machine migrates once and keeps its accent, clock and icon layout.
 */
#ifndef CFGSTORE_H
#define CFGSTORE_H
#pragma GCC optimize ("no-tree-loop-distribute-patterns")

#define CS_VERSION   1
#define CS_MAX_KEYS  160
#define CS_KEY_MAX   31
#define CS_VAL_MAX   255
#define CS_V0_MAGIC  0xC0DE5E17U

typedef struct {
    char k[CS_KEY_MAX + 1];
    char v[CS_VAL_MAX + 1];
} CsEntry;

typedef struct {
    CsEntry e[CS_MAX_KEYS];
    int  n;
    int  dirty;       /* something changed since the last cs_clean() */
    int  complete;    /* the parsed text ended with "#end" */
    int  bad_lines;   /* lines the parser skipped (no '=', bad key, value too long) */
    int  dropped;     /* valid lines that did not fit (table full) */
    int  file_version;/* "version" found in the parsed text (0 if none) */
} CfgStore;

/* ---- tiny string helpers ---- */
static int cs__eq(const char *a, const char *b) {
    int i = 0; while (a[i] && a[i] == b[i]) i++; return a[i] == b[i];
}
static int cs__key_ok(const char *k) {
    int n = 0;
    for (; k[n]; n++) {
        char c = k[n];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.')) return 0;
        if (n >= CS_KEY_MAX) return 0;
    }
    return n >= 1;
}
static int cs__val_ok(const char *v) {
    int n = 0;
    for (; v[n]; n++) {
        if (v[n] == '\n' || v[n] == '\r' || n >= CS_VAL_MAX) return 0;
    }
    if (n > 0 && (v[0] == ' ' || v[0] == '\t' || v[n - 1] == ' ' || v[n - 1] == '\t')) return 0;
    return 1;
}

static void cs_init(CfgStore *s) {
    s->n = 0; s->dirty = 0; s->complete = 0; s->bad_lines = 0; s->dropped = 0; s->file_version = 0;
}
static void cs_clean(CfgStore *s) { s->dirty = 0; }

static int cs__find(const CfgStore *s, const char *key) {
    for (int i = 0; i < s->n; i++) if (cs__eq(s->e[i].k, key)) return i;
    return -1;
}

static const char *cs_get(const CfgStore *s, const char *key) {
    int i = cs__find(s, key);
    return i < 0 ? (const char *)0 : s->e[i].v;
}

/* 0 = stored (or already equal), -1 = rejected (bad key/value) or table full. */
static int cs_set(CfgStore *s, const char *key, const char *val) {
    if (!cs__key_ok(key) || !cs__val_ok(val)) return -1;
    int i = cs__find(s, key);
    if (i < 0) {
        if (s->n >= CS_MAX_KEYS) return -1;
        i = s->n;
        int a = 0; while (key[a]) { s->e[i].k[a] = key[a]; a++; } s->e[i].k[a] = 0;
        s->e[i].v[0] = 0;
        s->n++;
        s->dirty = 1;
    }
    if (!cs__eq(s->e[i].v, val)) {
        int b = 0; while (val[b]) { s->e[i].v[b] = val[b]; b++; } s->e[i].v[b] = 0;
        s->dirty = 1;
    }
    return 0;
}

static int cs_unset(CfgStore *s, const char *key) {
    int i = cs__find(s, key);
    if (i < 0) return 0;
    for (int j = i; j + 1 < s->n; j++) s->e[j] = s->e[j + 1];
    s->n--; s->dirty = 1;
    return 1;
}

/* ---- numbers ---- */
static int cs__dec(const char *v, int *out) {      /* strict decimal, optional '-' */
    int i = 0, neg = 0; long long acc = 0;
    if (v[0] == '-') { neg = 1; i = 1; }
    if (!v[i]) return 0;
    for (; v[i]; i++) {
        if (v[i] < '0' || v[i] > '9') return 0;
        acc = acc * 10 + (v[i] - '0');
        if (acc > 2147483648LL) return 0;
    }
    if (neg) acc = -acc;
    if (acc > 2147483647LL || acc < -2147483648LL) return 0;
    *out = (int)acc; return 1;
}
/* Value as an int inside [lo, hi]; anything else gives `def`. */
static int cs_get_int(const CfgStore *s, const char *key, int def, int lo, int hi) {
    const char *v = cs_get(s, key); int x;
    if (!v || !cs__dec(v, &x) || x < lo || x > hi) return def;
    return x;
}
/* The "units" key: "dec" (decimal sizes, KB = 1000) or "bin" (binary, KiB = 1024), any letter case.
 * Returns 1 for bin, 0 for dec, and def for a missing (NULL) or unreadable value, so a hand-edited file never breaks anything. */
static int cs_units_parse(const char *v, int def) {
    if (!v || !v[0] || !v[1] || !v[2] || v[3]) return def;
    char a = v[0], b = v[1], c = v[2];
    if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
    if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
    if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
    if (a == 'b' && b == 'i' && c == 'n') return 1;
    if (a == 'd' && b == 'e' && c == 'c') return 0;
    return def;
}
static int cs_set_int(CfgStore *s, const char *key, int x) {
    char t[16]; int n = 0; long long a = x; char r[16]; int rn = 0;
    if (a < 0) { t[n++] = '-'; a = -a; }
    if (a == 0) r[rn++] = '0';
    while (a > 0) { r[rn++] = (char)('0' + a % 10); a /= 10; }
    while (rn > 0) t[n++] = r[--rn];
    t[n] = 0;
    return cs_set(s, key, t);
}
/* Hex value (1..8 digits, either case) in [0, 0xFFFFFFFF]; else `def`. */
static unsigned cs_get_hex(const CfgStore *s, const char *key, unsigned def) {
    const char *v = cs_get(s, key); unsigned acc = 0; int n = 0;
    if (!v) return def;
    for (; v[n]; n++) {
        char c = v[n]; unsigned d;
        if (c >= '0' && c <= '9') d = (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') d = (unsigned)(c - 'A' + 10);
        else return def;
        if (n >= 8) return def;
        acc = (acc << 4) | d;
    }
    return n ? acc : def;
}
static int cs_set_hex(CfgStore *s, const char *key, unsigned x, int digits) {
    char t[12]; static const char H[] = "0123456789ABCDEF";
    if (digits < 1) digits = 1;
    if (digits > 8) digits = 8;
    for (int i = 0; i < digits; i++) t[i] = H[(x >> (4 * (digits - 1 - i))) & 15];
    t[digits] = 0;
    return cs_set(s, key, t);
}

/* ---- text <-> store ---- */

/* Parses text into the store (merging: later lines win, existing keys are updated).
 * Never fails; see bad_lines / dropped / complete. Returns the number of accepted lines. */
static int cs_parse(CfgStore *s, const char *buf, unsigned len) {
    int accepted = 0; unsigned p = 0;
    while (p < len) {
        unsigned ls = p, le;
        while (p < len && buf[p] != '\n') p++;
        le = p; if (p < len) p++;                      /* skip the '\n' */
        while (le > ls && (buf[le - 1] == '\r' || buf[le - 1] == ' ' || buf[le - 1] == '\t')) le--;
        while (ls < le && (buf[ls] == ' ' || buf[ls] == '\t')) ls++;
        if (ls == le) continue;
        if (buf[ls] == '#') {
            if (le - ls == 4 && buf[ls + 1] == 'e' && buf[ls + 2] == 'n' && buf[ls + 3] == 'd') s->complete = 1;
            continue;
        }
        unsigned eq = ls; while (eq < le && buf[eq] != '=') eq++;
        if (eq == le || eq == ls) { s->bad_lines++; continue; }
        unsigned ke = eq; while (ke > ls && (buf[ke - 1] == ' ' || buf[ke - 1] == '\t')) ke--;
        unsigned vs = eq + 1; while (vs < le && (buf[vs] == ' ' || buf[vs] == '\t')) vs++;
        if (ke - ls > CS_KEY_MAX || le - vs > CS_VAL_MAX) { s->bad_lines++; continue; }
        char k[CS_KEY_MAX + 1], v[CS_VAL_MAX + 1];
        for (unsigned i = 0; i < ke - ls; i++) k[i] = buf[ls + i];
        k[ke - ls] = 0;
        for (unsigned i = 0; i < le - vs; i++) v[i] = buf[vs + i];
        v[le - vs] = 0;
        int ok = cs__key_ok(k) && cs__val_ok(v);
        if (!ok) { s->bad_lines++; continue; }
        if (cs_set(s, k, v) < 0) { s->dropped++; continue; }
        accepted++;
        if (cs__eq(k, "version")) { int x; if (cs__dec(v, &x) && x > 0) s->file_version = x; }
    }
    return accepted;
}

/* Writes the store as text. Returns the length, or -1 if `cap` is too small (then NOTHING
 * past cap is written; the buffer content is unspecified). A NUL is added when there is room.
 * "version" is always written first, as max(file version, CS_VERSION): a newer build's
 * version is never lowered. Every other key follows in insertion order, "#end" last. */
static int cs_serialize(const CfgStore *s, char *out, unsigned cap) {
    unsigned n = 0; int ok = 1;
#define CS__PUT(ch) do { if (n < cap) out[n] = (ch); else ok = 0; n++; } while (0)
#define CS__STR(str) do { const char *_p = (str); while (*_p) { CS__PUT(*_p); _p++; } } while (0)
    int ver = s->file_version > CS_VERSION ? s->file_version : CS_VERSION;
    CS__STR("# YouOS settings. Editing by hand is fine; keys this build does not know are kept.\n");
    CS__STR("version=");
    {
        char t[16]; int tn = 0, r[12], rn = 0, a = ver;
        if (a == 0) r[rn++] = 0;
        while (a > 0) { r[rn++] = a % 10; a /= 10; }
        while (rn > 0) t[tn++] = (char)('0' + r[--rn]);
        t[tn] = 0;
        CS__STR(t);
    }
    CS__PUT('\n');
    for (int i = 0; i < s->n; i++) {
        if (cs__eq(s->e[i].k, "version")) continue;
        CS__STR(s->e[i].k); CS__PUT('='); CS__STR(s->e[i].v); CS__PUT('\n');
    }
    CS__STR("#end\n");
    if (!ok) return -1;
    if (n < cap) out[n] = 0;
    return (int)n;
#undef CS__PUT
#undef CS__STR
}

/* Upper bound of cs_serialize's output for this store (so callers can size a buffer). */
#define CS_TEXT_MAX (200 + CS_MAX_KEYS * (CS_KEY_MAX + CS_VAL_MAX + 3))

/* ---- migration from the old binary yos.cfg ---- */

static unsigned cs__le32(const unsigned char *p) {
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}
/* Old blob: u32 magic, accent, h24, secs; int icon_x[n]; int icon_y[n]; u32 wallpaper_on.
 * Returns 1 and fills the store if `buf` is exactly that (magic and length checked), else 0
 * and the store is untouched. The old wallpaper lived in /ycfs/wall.bmp. */
static int cs_import_v0(CfgStore *s, const unsigned char *buf, unsigned len, int n_icons) {
    if (n_icons < 0 || n_icons > 99) return 0;
    unsigned want = 4u * (4u + 2u * (unsigned)n_icons + 1u);
    if (len != want || cs__le32(buf) != CS_V0_MAGIC) return 0;
    cs_set_hex(s, "accent", cs__le32(buf + 4) & 0xFFFFFFu, 6);
    cs_set_int(s, "clock24", cs__le32(buf + 8) ? 1 : 0);
    cs_set_int(s, "clock_secs", cs__le32(buf + 12) ? 1 : 0);
    for (int i = 0; i < n_icons; i++) {
        char k[16]; int q = 0; k[q++] = 'i'; k[q++] = 'c'; k[q++] = 'o'; k[q++] = 'n';
        char d[4]; int dn = 0, a = i; if (a == 0) d[dn++] = '0';
        while (a > 0) { d[dn++] = (char)('0' + a % 10); a /= 10; }
        while (dn > 0) k[q++] = d[--dn];
        k[q++] = '.'; k[q++] = 'x'; k[q] = 0;
        cs_set_int(s, k, (int)cs__le32(buf + 16 + 4 * (unsigned)i));
        k[q - 1] = 'y';
        cs_set_int(s, k, (int)cs__le32(buf + 16 + 4 * (unsigned)(n_icons + i)));
    }
    cs_set(s, "wallpaper", cs__le32(buf + 16 + 8 * (unsigned)n_icons) ? "/ycfs/wall.bmp" : "");
    return 1;
}

#endif /* CFGSTORE_H */
