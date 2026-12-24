/* bidi.h against reference answers (tools/gen_bidi_cases.py) and by hand. usage: bidi_test CASES */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../user/src/bidi.h"
#include "../../user/src/arfont.h"
static int checks, fails;
#define expect(c, m) do { checks++; if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); fails++; } } while (0)
static int put(char* d, unsigned c) {
    if (c < 0x80) { d[0] = (char)c; return 1; }
    if (c < 0x800) { d[0] = (char)(0xC0 | c >> 6); d[1] = (char)(0x80 | (c & 63)); return 2; }
    d[0] = (char)(0xE0 | c >> 12); d[1] = (char)(0x80 | (c >> 6 & 63)); d[2] = (char)(0x80 | (c & 63)); return 3;
}
static int parse(const char* h, char* d) { int n = 0; char* e; for (;;) { unsigned c = (unsigned)strtoul(h, &e, 16); if (e == h) break; n += put(d + n, c); h = e; } d[n] = 0; return n; }
static BdCell C[BD_MAX];
static char R[4096];
static const char* shown(const char* s, int base) {           /* the cells as hex, left to right */
    int n = bd_line(s, (int)strlen(s), base, 0, C, BD_MAX), k = 0; R[0] = 0;
    for (int i = 0; i < n; i++) k += sprintf(R + k, "%s%X", i ? " " : "", C[i].cp);
    return R;
}
int main(int argc, char** argv) {
    FILE* f = fopen(argv[1], "r"); if (!f) return 2;
    static char line[2048], in[512], got[4096]; int no = 0, ns = 0, bo = 0, bs = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\n")] = 0;
        char* a = strchr(line, '|'); char* b = strchr(a + 1, '|'); *b++ = 0;
        int len = parse(a + 1, in), k = 0; got[0] = 0;
        if (line[0] == 'O') {
            int n = bd_line(in, len, line[1] == 'R', 0, C, BD_MAX);
            for (int i = 0; i < n; i++) { unsigned c = u8_decode(in, len, C[i].off); k += sprintf(got + k, "%s%X", i ? " " : "", c); }
            no++; if (strcmp(got, b)) { if (bo++ < 4) printf("    order %s base %c: got %s want %s\n", a + 1, line[1], got, b); }
        } else {
            int n = bd_line(in, len, 1, 0, C, BD_MAX);
            for (int i = n - 1; i >= 0; i--) k += sprintf(got + k, "%s%X", i == n - 1 ? "" : " ", C[i].cp);
            ns++; if (strcmp(got, b)) { if (bs++ < 4) printf("    shape %s: got %s want %s\n", a + 1, got, b); }
            if (bd_cells(in) != n) { if (bs++ < 4) printf("    cells %s: %d, line has %d\n", a + 1, bd_cells(in), n); }
        }
    }
    fclose(f);
    char m[120];
    sprintf(m, "screen order agrees with python-bidi (%d lines, %d differ)", no, bo); expect(no > 2000 && !bo, m);
    sprintf(m, "joined forms agree with arabic_reshaper (%d words, %d differ)", ns, bs); expect(ns > 1000 && !bs, m);

    expect(!bd_needed("hello, w\xC3\xB6rld 12", 40) && bd_needed("a \xD8\xA8", 4) && bd_needed("e\xCC\x81", 3), "only right-to-left text and marks take the layout path");
    expect(!strcmp(shown("\xD8\xA8 (\xD8\xA8)", 1), "28 FE8F 29 20 FE8F") && !strcmp(shown("(a)", 0), "28 61 29"), "brackets are mirrored in right-to-left text only");
    expect(bd_first_rtl("12 (\xD8\xA8) abc", 20) == 1 && bd_first_rtl("abc \xD8\xA8", 20) == 0 && bd_first_rtl("12.", 3) == 0, "a line's direction follows its first letter");
    /* beh + fatha + beh: one mark on the right-hand (first) letter */
    int n = bd_line("\xD8\xA8\xD9\x8E\xD8\xA8", 6, 1, 0, C, BD_MAX);
    expect(n == 2 && C[1].cp == 0xFE91 && C[1].mark[0] == 0x64E && C[1].off == 0 && C[1].len == 4 && C[0].cp == 0xFE90 && !C[0].mark[0] && C[0].off == 4 && C[0].rtl, "a mark rides on its letter and does not break the joining");
    n = bd_line("\xD9\x84\xD9\x91\xD8\xA7", 6, 1, 0, C, BD_MAX);
    expect(n == 1 && C[0].cp == 0xFEFB && C[0].mark[0] == 0x651 && C[0].len == 6 && bd_cells("\xD9\x84\xD9\x91\xD8\xA7") == 1, "lam + mark + alef: one ligature cell carrying the mark");
    n = bd_line("a\tb", 3, 0, 4, C, BD_MAX); expect(n == 5 && C[3].off == 1 && C[4].off == 2, "tab stops");
    n = bd_line("\xD9\x8E", 2, 0, 0, C, BD_MAX); expect(n == 0 && bd_line("", 0, 1, 0, C, BD_MAX) == 0, "a lone mark or an empty line has no cells");
    expect(!strcmp(shown("\xD8\xA8~\xE2\x80\x8F", 0), "7E FE8F"), "with a right-to-left mark after it, the cut sign goes on the left of an Arabic name");
    static char big[3000]; for (int i = 0; i < 2998; i += 2) memcpy(big + i, "\xD8\xA8", 2);
    expect(bd_line(big, 2998, 1, 0, C, BD_MAX) == BD_MAX && bd_line(big, 2998, 1, 8, C, 10) == 10, "a very long line stops at the limit");
    int missing = 0;
    for (unsigned i = 0; i < sizeof ar_forms / sizeof ar_forms[0]; i++) for (int k = 1; k < 5; k++) if (ar_forms[i][k] && !arf_find(ar_forms[i][k])) missing++;
    for (unsigned i = 0; i < sizeof ar_lamalef / sizeof ar_lamalef[0]; i++) missing += !arf_find(ar_lamalef[i][1]) + !arf_find(ar_lamalef[i][2]);
    for (unsigned c = 0x64B; c <= 0x655; c++) missing += !arf_find(c);
    for (unsigned c = 0x660; c <= 0x669; c++) missing += !arf_find(c);
    expect(!missing && arf_find(0xE9) && !arf_find(0x4E00) && !arf_find(0x41), "the font has every joined form, mark and digit");
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
