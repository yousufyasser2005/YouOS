/* Host test for user/src/cfgstore.h: the versioned key/value settings store. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "user/src/cfgstore.h"

static int fails = 0, checks = 0;
static void ck(int c, const char *m) { checks++; if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); fails++; } }
static CfgStore A, B;
static char txt[CS_TEXT_MAX + 64];
static int streq(const char *a, const char *b) { return a && b && strcmp(a, b) == 0; }
static void P(CfgStore *s, const char *t) { cs_parse(s, t, (unsigned)strlen(t)); }

static void le32(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

int main(void) {
    /* ---- set / get / unset ---- */
    cs_init(&A);
    ck(cs_get(&A, "x") == 0, "missing key reads as NULL");
    ck(cs_set(&A, "accent", "58A6FF") == 0 && streq(cs_get(&A, "accent"), "58A6FF"), "set then get");
    ck(A.dirty == 1, "a new key marks the store dirty");
    cs_clean(&A);
    cs_set(&A, "accent", "58A6FF");
    ck(A.dirty == 0, "setting the same value again does not mark it dirty");
    cs_set(&A, "accent", "3FB950");
    ck(A.dirty == 1 && streq(cs_get(&A, "accent"), "3FB950") && A.n == 1, "changing a value updates in place");
    ck(cs_set(&A, "", "v") < 0, "empty key rejected");
    ck(cs_set(&A, "Bad", "v") < 0 && cs_set(&A, "a b", "v") < 0 && cs_set(&A, "a=b", "v") < 0 && cs_set(&A, "a/b", "v") < 0, "keys limited to a-z 0-9 _ .");
    { char k[40]; memset(k, 'a', 31); k[31] = 0; ck(cs_set(&A, k, "v") == 0, "31-char key accepted"); memset(k, 'a', 32); k[32] = 0; ck(cs_set(&A, k, "v") < 0, "32-char key rejected"); }
    { char v[300]; memset(v, 'x', 255); v[255] = 0; ck(cs_set(&A, "long", v) == 0 && strlen(cs_get(&A, "long")) == 255, "255-char value accepted");
      memset(v, 'x', 256); v[256] = 0; ck(cs_set(&A, "long2", v) < 0 && cs_get(&A, "long2") == 0, "256-char value rejected, key not created"); }
    ck(cs_set(&A, "nl", "a\nb") < 0 && cs_set(&A, "cr", "a\rb") < 0, "newline and CR in a value rejected");
    ck(cs_set(&A, "sp", " a") < 0 && cs_set(&A, "sp", "a ") < 0, "leading or trailing blank in a value rejected");
    ck(cs_set(&A, "empty", "") == 0 && streq(cs_get(&A, "empty"), ""), "empty value allowed");
    { cs_init(&B); cs_set(&B, "a", "1"); cs_set(&B, "b", "2"); cs_set(&B, "c", "3"); cs_set(&B, "d", "4"); cs_clean(&B);
      cs_unset(&B, "b"); ck(B.dirty == 1, "unset marks the store dirty");
      cs_serialize(&B, txt, sizeof txt); ck(strstr(txt, "\na=1\nc=3\nd=4\n#end") != 0 && B.n == 3, "unset keeps the remaining keys in their order");
      cs_unset(&B, "zz"); cs_clean(&B); cs_unset(&B, "zz"); ck(B.dirty == 0, "unset of a missing key leaves the store clean"); }
    { int n = A.n; ck(cs_unset(&A, "accent") == 1 && cs_get(&A, "accent") == 0 && A.n == n - 1, "unset removes the key");
      ck(cs_unset(&A, "accent") == 0, "unset of a missing key reports 0"); }

    /* ---- table full ---- */
    cs_init(&A);
    for (int i = 0; i < CS_MAX_KEYS; i++) { char k[16]; snprintf(k, sizeof k, "k%d", i); if (cs_set(&A, k, "1") < 0) { ck(0, "fill"); } }
    ck(A.n == CS_MAX_KEYS, "table fills to CS_MAX_KEYS");
    ck(cs_set(&A, "overflow", "1") < 0 && A.n == CS_MAX_KEYS && cs_get(&A, "overflow") == 0, "one key too many is rejected");
    ck(cs_set(&A, "k0", "2") == 0 && streq(cs_get(&A, "k0"), "2"), "existing keys still update when the table is full");

    /* ---- numbers ---- */
    cs_init(&A);
    cs_set_int(&A, "a", 0); cs_set_int(&A, "b", -42); cs_set_int(&A, "c", 2147483647); cs_set_int(&A, "d", -2147483647 - 1);
    ck(streq(cs_get(&A, "a"), "0") && streq(cs_get(&A, "b"), "-42") && streq(cs_get(&A, "c"), "2147483647") && streq(cs_get(&A, "d"), "-2147483648"), "set_int formats 0, negative, INT_MAX, INT_MIN");
    ck(cs_get_int(&A, "b", 7, -100, 100) == -42 && cs_get_int(&A, "d", 7, -2147483647 - 1, 0) == -2147483647 - 1, "get_int round trip incl. INT_MIN");
    ck(cs_get_int(&A, "b", 7, 0, 100) == 7, "get_int outside [lo,hi] gives the default");
    ck(cs_get_int(&A, "b", 7, -42, -42) == -42, "get_int bounds are inclusive");
    ck(cs_get_int(&A, "zz", 9, 0, 1) == 9, "get_int of a missing key gives the default");
    cs_set(&A, "t", "12x"); cs_set(&A, "u", ""); cs_set(&A, "v", "-"); cs_set(&A, "w", "2147483648"); cs_set(&A, "x", "99999999999999999999"); cs_set(&A, "y", "+5");
    ck(cs_get_int(&A, "t", 5, -9, 99) == 5 && cs_get_int(&A, "u", 5, -9, 99) == 5 && cs_get_int(&A, "v", 5, -9, 99) == 5, "get_int rejects 12x, empty and a lone '-'");
    ck(cs_get_int(&A, "w", 5, -2147483647 - 1, 2147483647) == 5 && cs_get_int(&A, "x", 5, -2147483647 - 1, 2147483647) == 5, "get_int rejects overflow");
    ck(cs_get_int(&A, "y", 5, -9, 99) == 5, "get_int rejects a leading '+'");
    cs_set_hex(&A, "h", 0x58A6FF, 6); cs_set_hex(&A, "h2", 0xAB, 6); cs_set_hex(&A, "h3", 0xDEADBEEF, 8);
    ck(streq(cs_get(&A, "h"), "58A6FF") && streq(cs_get(&A, "h2"), "0000AB") && streq(cs_get(&A, "h3"), "DEADBEEF"), "set_hex pads and uppercases");
    ck(cs_get_hex(&A, "h", 1) == 0x58A6FF && cs_get_hex(&A, "h3", 1) == 0xDEADBEEFu, "get_hex round trip");
    cs_set(&A, "lo", "ff"); cs_set(&A, "g", "12G"); cs_set(&A, "nine", "123456789"); cs_set(&A, "z", "");
    ck(cs_get_hex(&A, "lo", 1) == 0xFF, "get_hex accepts lower case");
    ck(cs_get_hex(&A, "g", 3) == 3 && cs_get_hex(&A, "nine", 3) == 3 && cs_get_hex(&A, "z", 3) == 3 && cs_get_hex(&A, "none", 3) == 3, "get_hex rejects bad digit, 9 digits, empty, missing");

    /* ---- parser tolerance ---- */
    cs_init(&A);
    P(&A, "# comment\r\n\r\n  accent = 3FB950  \r\nclock24=1\n\tclock_secs=0\njunk line\n=novalue\nBadKey=1\nk=a b c\n#end\r\n");
    ck(streq(cs_get(&A, "accent"), "3FB950"), "CRLF, spaces around '=' and trailing blanks are handled");
    ck(streq(cs_get(&A, "clock24"), "1") && streq(cs_get(&A, "clock_secs"), "0"), "leading tab and LF lines parse");
    ck(streq(cs_get(&A, "k"), "a b c"), "spaces inside a value are kept");
    ck(A.bad_lines == 3, "three junk lines counted (no '=', empty key, bad key chars)");
    ck(A.complete == 1, "'#end' marks the file complete, even with CRLF");
    cs_init(&A); P(&A, "a=1\nb=2"); ck(streq(cs_get(&A, "b"), "2") && A.complete == 0, "last line without newline is read; no #end = incomplete");
    cs_init(&A); P(&A, "a=1\na=2\na=3\n"); ck(A.n == 1 && streq(cs_get(&A, "a"), "3"), "duplicate keys: the last one wins");
    cs_init(&A); P(&A, "a=x=y\n"); ck(streq(cs_get(&A, "a"), "x=y"), "only the first '=' splits");
    cs_init(&A); P(&A, "#end"); ck(A.complete == 1 && A.n == 0, "'#end' without a newline");
    cs_init(&A); P(&A, "#ending\n#endx\n# end\n"); ck(A.complete == 0, "only exactly '#end' counts");
    { char big[400]; cs_init(&A);
      snprintf(big, sizeof big, "%0*d=1\n", 32, 7); P(&A, big);
      char v[300]; memset(v, 'y', 256); v[256] = 0; snprintf(big, sizeof big, "k=%s\n", v); P(&A, big);
      ck(A.n == 0 && A.bad_lines == 2, "over-long key and over-long value lines are skipped, not truncated"); }
    cs_init(&A); { char t[8] = {'a', '=', 0, 'b', '\n', 'c', '=', '1'}; cs_parse(&A, t, 8); ck(A.n <= 2, "an embedded NUL byte does not crash the parser"); }
    cs_init(&A);
    for (int i = 0; i < CS_MAX_KEYS + 5; i++) { char l[24]; snprintf(l, sizeof l, "k%d=1\n", i); P(&A, l); }
    ck(A.n == CS_MAX_KEYS && A.dropped == 5, "lines beyond the table are counted as dropped");
    cs_init(&A); P(&A, "version=1\n"); ck(A.file_version == 1, "version is read");
    cs_init(&A); P(&A, "version=abc\n"); ck(A.file_version == 0, "a garbage version is ignored");

    /* ---- serialize ---- */
    cs_init(&A); cs_set(&A, "accent", "58A6FF"); cs_set(&A, "icon0.x", "60"); cs_set(&A, "wallpaper", "/ycfs/p/lake.jpg");
    int n = cs_serialize(&A, txt, sizeof txt);
    ck(n > 0 && n == (int)strlen(txt), "serialize returns the length and NUL-terminates");
    ck(strstr(txt, "\nversion=1\n") != 0, "version=1 written");
    ck(strstr(txt, "\naccent=58A6FF\nicon0.x=60\nwallpaper=/ycfs/p/lake.jpg\n#end\n") != 0, "keys in insertion order, #end last");
    cs_init(&B); P(&B, txt);
    ck(B.n == 4 && B.complete == 1 && B.bad_lines == 0 && streq(cs_get(&B, "wallpaper"), "/ycfs/p/lake.jpg") && B.file_version == 1, "serialize -> parse round trip (4 keys: version + 3)");
    { char small[512]; int need = cs_serialize(&A, small, sizeof small); int ok = 1;
      for (int cap = 0; cap < need; cap += 1) { memset(small, 0x5A, sizeof small); int r = cs_serialize(&A, small, (unsigned)cap); if (r != -1) ok = 0; for (int q = cap; q < (int)sizeof small; q++) if ((unsigned char)small[q] != 0x5A) ok = 0; }
      ck(ok, "every too-small capacity returns -1 and writes nothing past cap");
      memset(small, 0x5A, sizeof small); ck(cs_serialize(&A, small, (unsigned)need) == need && small[need - 1] == '\n' && (unsigned char)small[need] == 0x5A, "exact capacity works (no NUL needed)"); }
    cs_init(&A); cs_set(&A, "version", "99"); cs_set(&A, "a", "1"); P(&A, "version=7\n"); 
    n = cs_serialize(&A, txt, sizeof txt); ck(strstr(txt, "version=7\n") != 0 && strstr(txt, "version=1\n") == 0, "a version stored in the file is the one written when newer than this build's");
    cs_init(&A); P(&A, "version=1\na=1\n"); n = cs_serialize(&A, txt, sizeof txt);
    { int cnt = 0; for (const char *q = txt; (q = strstr(q, "version=")) != 0; q++) cnt++; ck(cnt == 1, "a parsed version is written exactly once"); }
    cs_init(&A); P(&A, "version=5\nfuture=1\n"); n = cs_serialize(&A, txt, sizeof txt);
    ck(strstr(txt, "version=5\n") != 0 && strstr(txt, "future=1\n") != 0, "a NEWER file version is never lowered, unknown keys kept");
    cs_init(&A); P(&A, "version=0\n"); cs_serialize(&A, txt, sizeof txt); ck(strstr(txt, "version=1\n") != 0, "version=0 in a file is raised to this build's");
    { CfgStore *F = malloc(sizeof *F); cs_init(F);
      for (int i = 0; i < CS_MAX_KEYS; i++) { char k[40]; snprintf(k, sizeof k, "%031d", i); char v[256]; memset(v, 'v', 255); v[255] = 0; cs_set(F, k, v); }
      char *big = malloc(CS_TEXT_MAX + 16); int r = cs_serialize(F, big, CS_TEXT_MAX); ck(r > 0 && r <= CS_TEXT_MAX, "CS_TEXT_MAX is enough for a FULL store of 31-char keys and 255-char values");
      CfgStore *G = malloc(sizeof *G); cs_init(G); cs_parse(G, big, (unsigned)r); ck(G->n == CS_MAX_KEYS && G->bad_lines == 0, "a full store survives a round trip");
      free(F); free(G); free(big); }

    /* ---- the point of the redesign: unknown keys survive, old files keep loading ---- */
    cs_init(&A); P(&A, "version=3\naccent=BC8CFF\nfuture.feature=on\nicon0.x=10\n#end\n");
    cs_set(&A, "accent", "F78166"); cs_serialize(&A, txt, sizeof txt);
    cs_init(&B); P(&B, txt);
    ck(streq(cs_get(&B, "future.feature"), "on") && streq(cs_get(&B, "accent"), "F78166") && streq(cs_get(&B, "icon0.x"), "10") && B.file_version == 3, "load, change one key, save: unknown keys and the version survive");
    cs_init(&A); P(&A, "accent=BC8CFF\n");
    ck(cs_get_int(&A, "clock24", 1, 0, 1) == 1 && cs_get_hex(&A, "accent", 0) == 0xBC8CFF, "a file missing newer keys still loads; the defaults apply");
    cs_init(&A); P(&A, "version=1\naccent=3FB950\n");     /* truncated by a power cut: no #end */
    ck(A.complete == 0 && cs_get_hex(&A, "accent", 0) == 0x3FB950, "a cut-short file is flagged incomplete but its keys are usable");
    { CfgStore *R = malloc(sizeof *R); int good = 1; unsigned seed = 1;
      for (int round = 0; round < 300; round++) {
          char buf[600]; int l = (int)(seed % 590); for (int i = 0; i < l; i++) { seed = seed * 1103515245u + 12345u; unsigned c = (seed >> 16) & 31; buf[i] = c < 6 ? '\n' : c < 9 ? '=' : c < 12 ? ' ' : c < 14 ? '#' : (char)('a' + c); }
          cs_init(R); cs_parse(R, buf, (unsigned)l); n = cs_serialize(R, txt, sizeof txt);
          CfgStore *R2 = malloc(sizeof *R2); cs_init(R2);
          if (n < 0) { good = 0; } else { cs_parse(R2, txt, (unsigned)n); if (R2->bad_lines != 0 || R2->dropped != 0) good = 0;
              for (int i = 0; i < R->n; i++) { const char *v = cs_get(R2, R->e[i].k); if (!v || strcmp(v, R->e[i].v) != 0) good = 0; } }
          free(R2); }
      free(R); ck(good, "300 random texts: parse -> serialize -> parse gives the same keys, no junk lines"); }

    /* ---- migration from the old blob ---- */
    { unsigned char b[4 * (4 + 2 * 5 + 1)]; const int NI = 5; memset(b, 0, sizeof b);
      le32(b, CS_V0_MAGIC); le32(b + 4, 0xFF58A6FFu); le32(b + 8, 1); le32(b + 12, 7);
      for (int i = 0; i < NI; i++) { le32(b + 16 + 4 * i, 60 + i); le32(b + 16 + 4 * (NI + i), (unsigned)(-80 - i)); }
      le32(b + 16 + 8 * NI, 1);
      cs_init(&A); ck(cs_import_v0(&A, b, sizeof b, NI) == 1, "old blob recognised");
      ck(cs_get_hex(&A, "accent", 0) == 0x58A6FF, "migrated accent (top byte dropped)");
      ck(cs_get_int(&A, "clock24", 0, 0, 1) == 1 && cs_get_int(&A, "clock_secs", 0, 0, 1) == 1, "migrated clock flags (any non-zero = 1)");
      ck(cs_get_int(&A, "icon0.x", 0, -9999, 9999) == 60 && cs_get_int(&A, "icon4.x", 0, -9999, 9999) == 64, "migrated icon x");
      ck(cs_get_int(&A, "icon0.y", 0, -9999, 9999) == -80 && cs_get_int(&A, "icon4.y", 0, -9999, 9999) == -84, "migrated icon y (negative values)");
      ck(streq(cs_get(&A, "wallpaper"), "/ycfs/wall.bmp"), "wallpaper_on=1 becomes the old wall.bmp path");
      le32(b + 16 + 8 * NI, 0); cs_init(&A); cs_import_v0(&A, b, sizeof b, NI); ck(streq(cs_get(&A, "wallpaper"), ""), "wallpaper_on=0 becomes an empty path");
      { int combos[4][2] = {{0, 0}, {5, 0}, {0, 9}, {1, 1}}; int good = 1;
        for (int c = 0; c < 4; c++) { le32(b + 8, (unsigned)combos[c][0]); le32(b + 12, (unsigned)combos[c][1]); cs_init(&A); cs_import_v0(&A, b, sizeof b, NI);
            if (!streq(cs_get(&A, "clock24"), combos[c][0] ? "1" : "0") || !streq(cs_get(&A, "clock_secs"), combos[c][1] ? "1" : "0")) good = 0; }
        ck(good, "clock24 and clock_secs are read from their own words and normalised to 0/1");
        le32(b + 8, 1); le32(b + 12, 7); }
      { unsigned char z[12]; memset(z, 0, sizeof z); le32(z, CS_V0_MAGIC); cs_init(&A); ck(cs_import_v0(&A, z, sizeof z, -1) == 0 && A.n == 0, "a negative icon count is refused even when the length wraps to match"); }
      { unsigned char *z = calloc(1, 4 * (4 + 200 + 1)); le32(z, CS_V0_MAGIC); cs_init(&A); ck(cs_import_v0(&A, z, 4 * (4 + 200 + 1), 100) == 0 && A.n == 0, "an icon count of 100 is refused even with a matching length"); free(z); }
      cs_init(&A); ck(cs_import_v0(&A, b, sizeof b - 4, NI) == 0 && A.n == 0, "a blob one word too short is refused");
      ck(cs_import_v0(&A, b, sizeof b, NI + 1) == 0 && A.n == 0, "a blob read with the wrong icon count is refused");
      b[0] ^= 1; ck(cs_import_v0(&A, b, sizeof b, NI) == 0 && A.n == 0, "a wrong magic is refused");
      b[0] ^= 1; unsigned char big[sizeof b + 4]; memcpy(big, b, sizeof b); ck(cs_import_v0(&A, big, sizeof big, NI) == 0, "a blob one word too long is refused");
      cs_init(&A); cs_import_v0(&A, b, sizeof b, NI); n = cs_serialize(&A, txt, sizeof txt); cs_init(&B); P(&B, txt);
      ck(B.n == A.n + 1 && B.bad_lines == 0, "a migrated store serialises and reloads cleanly"); }
    /* ---- the units key ---- */
    ck(cs_units_parse("bin", 0) == 1 && cs_units_parse("dec", 1) == 0, "units: bin is binary (1), dec is decimal (0), whatever the default");
    ck(cs_units_parse("BIN", 0) == 1 && cs_units_parse("Dec", 1) == 0 && cs_units_parse("bIn", 0) == 1 && cs_units_parse("dEC", 1) == 0, "units: any letter case");
    ck(cs_units_parse(0, 1) == 1 && cs_units_parse(0, 0) == 0, "units: a missing key keeps the default");
    { static const char *bad[] = { "", "b", "bi", "bina", "binary", "decimal", "de", "dex", "bix", "xin", "0", "1", "true", " bin", "bin ", "b1n", "d3c", "ben", "dac" };
      int ok = 1; for (unsigned i = 0; i < sizeof bad / sizeof *bad; i++) if (cs_units_parse(bad[i], 0) != 0 || cs_units_parse(bad[i], 1) != 1) ok = 0;
      ck(ok, "units: anything else (empty, short, long, near misses, digits) keeps the default - never guesses"); }
    { cs_init(&A); cs_set(&A, "units", "bin"); n = cs_serialize(&A, txt, sizeof txt); cs_init(&B); P(&B, txt); ck(cs_units_parse(cs_get(&B, "units"), 0) == 1, "units=bin survives a save and a reload"); }
    printf("%d checks\n", checks);
    return fails != 0;
}
