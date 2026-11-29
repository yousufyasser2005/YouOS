/* Host test for user/src/fmsort.h (listing order) and user/src/fmsearch.h (the search box). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "include/kernel/fsent.h"
#include "user/src/fmsort.h"
#include "user/src/fmsearch.h"
static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)

static FsEnt E[5000]; static unsigned short ord[5000], tmp[5000];
static void ent(int i, const char* name, unsigned long long size, unsigned long long mt, unsigned long long ct, int dir) {
    memset(&E[i], 0, sizeof E[i]); strncpy(E[i].name, name, 31); E[i].size = size; E[i].mtime = mt; E[i].ctime = ct; E[i].is_dir = (unsigned char)dir;
}
static void keyfn(const void* base, int idx, FmKey* o) {
    const FsEnt* e = (const FsEnt*)base; o->name = e[idx].name; o->size = e[idx].size; o->mtime = e[idx].mtime; o->ctime = e[idx].ctime; o->is_dir = e[idx].is_dir;
}
static void sortit(int n, int key, int desc, int dirs_first) {
    FmSort s = { key, desc, dirs_first };
    for (int i = 0; i < n; i++) ord[i] = (unsigned short)i;
    fm_sort(E, keyfn, ord, n, s, tmp);
}
static int names_are(int n, const char* const* want) { for (int i = 0; i < n; i++) if (strcmp(E[ord[i]].name, want[i])) return 0; return 1; }

/* reference: plain insertion sort over the same comparison (stable by construction) */
static void ref_sort(int n, FmSort s, unsigned short* o) {
    for (int i = 0; i < n; i++) o[i] = (unsigned short)i;
    for (int i = 1; i < n; i++) {
        unsigned short v = o[i]; int j = i - 1; FmKey kv; keyfn(E, v, &kv);
        while (j >= 0) { FmKey kj; keyfn(E, o[j], &kj); if (fms_compare(&kv, &kj, &s) < 0) { o[j + 1] = o[j]; j--; } else break; }
        o[j + 1] = v;
    }
}

int main(void) {
    setbuf(stdout, 0);
    printf("== natural name order\n");
    expect(fms_name_cmp("a", "b") < 0 && fms_name_cmp("b", "a") > 0 && fms_name_cmp("a", "a") == 0, "plain letters");
    expect(fms_name_cmp("file2", "file10") < 0, "file2 comes before file10 (digits count as numbers)");
    expect(fms_name_cmp("file10", "file9") > 0 && fms_name_cmp("img99", "img100") < 0, "9 < 10 and 99 < 100");
    expect(fms_name_cmp("Apple", "banana") < 0 && fms_name_cmp("apple", "Banana") < 0, "case is ignored for the order");
    expect(fms_name_cmp("a", "A") != 0, "'a' and 'A' are still different strings: never equal");
    expect(fms_name_cmp("a", "A") > 0 && fms_name_cmp("A", "a") < 0, "...and ties between them follow byte order (upper case first)");
    expect(fms_name_cmp("abc", "abcd") < 0 && fms_name_cmp("abcd", "abc") > 0, "a prefix comes first");
    expect(fms_name_cmp("", "a") < 0 && fms_name_cmp("a", "") > 0 && fms_name_cmp("", "") == 0, "the empty name");
    expect(fms_name_cmp("file007", "file7") != 0, "leading zeros: different strings never compare equal");
    expect(fms_name_cmp("file007", "file8") < 0 && fms_name_cmp("file08", "file7") > 0, "leading zeros do not change the number");
    expect(fms_name_cmp("v1.2", "v1.10") < 0, "1.2 before 1.10, as numbers");
    expect(fms_name_cmp("a1b", "a1c") < 0 && fms_name_cmp("a1b2", "a1b10") < 0, "letters between numbers");
    expect(fms_name_cmp("12345678901234567890", "12345678901234567891") < 0, "numbers longer than any integer type still compare right");
    expect(fms_name_cmp("x9", "xa") < 0, "digits sort before letters (ASCII), as in 9 < a");
    expect(!strcmp(fms_ext("a.tar.gz"), "gz") && !strcmp(fms_ext(".bashrc"), "") && !strcmp(fms_ext("x."), "") && !strcmp(fms_ext("noext"), ""), "fms_ext: last extension; none for .bashrc, x. and no dot");

    printf("== sorting a listing\n");
    ent(0, "zeta.txt", 10, 300, 100, 0); ent(1, "Alpha", 0, 100, 100, 1); ent(2, "beta.png", 5000000, 200, 50, 0);
    ent(3, "docs", 0, 400, 400, 1); ent(4, "file10.c", 10, 300, 0, 0); ent(5, "file2.c", 700, 300, 120, 0);
    { const char* w[] = { "Alpha", "beta.png", "docs", "file2.c", "file10.c", "zeta.txt" }; sortit(6, FMS_NAME, 0, 0);
      expect(names_are(6, w), "by name, folders mixed in, natural order"); }
    { const char* w[] = { "zeta.txt", "file10.c", "file2.c", "docs", "beta.png", "Alpha" }; sortit(6, FMS_NAME, 1, 0);
      expect(names_are(6, w), "by name, descending is the exact reverse"); }
    { const char* w[] = { "Alpha", "docs", "beta.png", "file2.c", "file10.c", "zeta.txt" }; sortit(6, FMS_NAME, 0, 1);
      expect(names_are(6, w), "folders first, then files, each by name"); }
    { const char* w[] = { "docs", "Alpha", "zeta.txt", "file10.c", "file2.c", "beta.png" }; sortit(6, FMS_NAME, 1, 1);
      expect(names_are(6, w), "descending still keeps folders before files"); }
    { const char* w[] = { "Alpha", "docs", "file10.c", "zeta.txt", "file2.c", "beta.png" }; sortit(6, FMS_SIZE, 0, 0);
      expect(names_are(6, w), "by size ascending: equal sizes fall back to name"); }
    { const char* w[] = { "beta.png", "file2.c", "file10.c", "zeta.txt", "Alpha", "docs" }; sortit(6, FMS_SIZE, 1, 0);
      expect(names_are(6, w), "by size descending: the biggest first, ties still by name ascending"); }
    { const char* w[] = { "Alpha", "beta.png", "file2.c", "file10.c", "zeta.txt", "docs" }; sortit(6, FMS_MODIFIED, 0, 0);
      expect(names_are(6, w), "by modified time: oldest first; the three at 300 tie and go by natural name"); }
    { const char* w[] = { "docs", "file2.c", "file10.c", "zeta.txt", "beta.png", "Alpha" }; sortit(6, FMS_MODIFIED, 1, 0);
      expect(names_are(6, w), "by modified time descending: newest first (the Recent library's order); ties keep ascending name"); }
    { const char* w[] = { "beta.png", "Alpha", "zeta.txt", "file2.c", "file10.c", "docs" }; sortit(6, FMS_CREATED, 0, 0);
      expect(names_are(6, w), "by created time; a file with no created time uses its modified time (file10.c: 300)"); }
    { const char* w[] = { "Alpha", "docs", "file2.c", "file10.c", "beta.png", "zeta.txt" }; sortit(6, FMS_TYPE, 0, 0);
      expect(names_are(6, w), "by type: no extension first, then c, png, txt; same type by name"); }

    printf("== stability, edges, and a model check\n");
    for (int i = 0; i < 40; i++) { char nm[32]; snprintf(nm, sizeof nm, "same"); ent(i, nm, 7, 9, 9, 0); }
    sortit(40, FMS_SIZE, 0, 1); { int ok = 1; for (int i = 0; i < 40; i++) if (ord[i] != i) ok = 0; expect(ok, "entries that compare completely equal keep their listing order (stable)"); }
    sortit(0, FMS_NAME, 0, 0); expect(1, "sorting 0 entries does nothing");
    ent(0, "only", 1, 1, 1, 0); sortit(1, FMS_SIZE, 1, 1); expect(ord[0] == 0, "sorting 1 entry keeps it");
    ent(0, "b", 1, 1, 1, 0); ent(1, "a", 1, 1, 1, 0); sortit(2, FMS_NAME, 0, 0); expect(ord[0] == 1 && ord[1] == 0, "two entries swap when needed");
    {   unsigned long long seed = 1234567ULL; int bad = 0, runs = 0;
        for (int round = 0; round < 300; round++) {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; int n = (int)((seed >> 33) % 220);
            for (int i = 0; i < n; i++) {
                seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; char nm[32]; int L = 1 + (int)((seed >> 40) % 6); int k;
                for (k = 0; k < L; k++) { seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; int r = (int)((seed >> 44) % 6); nm[k] = r < 2 ? (char)('0' + (int)((seed >> 50) % 4)) : r < 4 ? (char)('a' + (int)((seed >> 50) % 3)) : r == 4 ? (char)('A' + (int)((seed >> 50) % 3)) : '.'; }
                nm[k] = 0; seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
                ent(i, nm, (seed >> 20) % 6, (seed >> 30) % 5, (seed >> 36) % 4, (int)((seed >> 60) % 3 == 0));
            }
            FmSort s = { (int)(round % 5), (round / 5) % 2, (round / 10) % 2 }; unsigned short refo[5000];
            for (int i = 0; i < n; i++) ord[i] = (unsigned short)i;
            fm_sort(E, keyfn, ord, n, s, tmp); ref_sort(n, s, refo); runs++;
            for (int i = 0; i < n; i++) if (ord[i] != refo[i]) { bad++; break; }
        }
        expect(bad == 0 && runs == 300, "300 random listings, all five keys, both directions: merge sort equals a plain insertion sort");
    }
    {   for (int i = 0; i < 4096; i++) { char nm[32]; snprintf(nm, sizeof nm, "f%04d", (i * 7919) % 4096); ent(i, nm, (unsigned)((i * 31) % 977), 0, 0, 0); }
        sortit(4096, FMS_NAME, 0, 0); int ok = 1; char seen[4096]; memset(seen, 0, sizeof seen);
        for (int i = 0; i < 4096; i++) { if (seen[ord[i]]) ok = 0; seen[ord[i]] = 1; if (i && fms_name_cmp(E[ord[i-1]].name, E[ord[i]].name) > 0) ok = 0; }
        expect(ok, "4096 entries: sorted, and every index used exactly once"); }

    printf("== the search box\n");
    expect(fm_match("", "anything") && fm_match("   ", "x"), "an empty box matches everything");
    expect(!fm_query_active("") && !fm_query_active("   ") && fm_query_active(" a") && fm_query_active("*"), "empty / blanks-only is not an active search");
    expect(fm_match("rep", "Report_2026.pdf") && fm_match("REPORT", "report.txt") && fm_match("2026", "Report_2026.pdf"), "a plain term matches anywhere, ignoring case");
    expect(!fm_match("xyz", "Report_2026.pdf") && !fm_match("reports", "report"), "a term that is not there does not match");
    expect(fm_match("report 2026", "Report_2026.pdf") && fm_match("2026 report", "Report_2026.pdf"), "several terms: all must match, in any order");
    expect(!fm_match("report 2027", "Report_2026.pdf"), "...and one missing term rejects the name");
    expect(fm_match("  report   2026  ", "Report_2026.pdf"), "extra blanks around terms are ignored");
    expect(fm_match("*.png", "a.png") && fm_match("*.PNG", "a.png") && !fm_match("*.png", "a.png.txt"), "*.png matches the whole name, so a.png.txt does not");
    expect(fm_match("*.png", ".png") && fm_match("a*", "a") && fm_match("*", "x") && fm_match("*", ""), "* can match nothing");
    expect(fm_match("img_??.jpg", "img_01.jpg") && !fm_match("img_??.jpg", "img_1.jpg") && !fm_match("img_??.jpg", "img_001.jpg"), "? is exactly one character");
    expect(fm_match("a*b*c", "aXXbYYc") && !fm_match("a*b*c", "aXXbYY") && fm_match("a*b*c", "abc"), "several stars, with backtracking");
    expect(fm_match("*a*a*a*b", "aaaaaaaaaaaaaaaaaaaaaaaaaaab") && !fm_match("*a*a*a*b", "aaaaaaaaaaaaaaaaaaaaaaaaaaaa"), "a pattern built to be slow still answers at once");
    expect(fm_match("?b a*", "ab") && !fm_match("?b a*", "xb") && fm_match("?b a", "ab") && !fm_match("?b q", "ab"), "a wildcard term (whole name) and a plain term (anywhere) together");
    expect(!fm_match("?", "") && fm_match("??", "ab") && !fm_match("??", "abc"), "? on short names");
    {   char big[300]; memset(big, 'a', 299); big[299] = 0; char name[400]; memset(name, 'a', 399); name[399] = 0;
        expect(fm_match(big, name), "a 299-character term matches a name that really contains it");
        name[100] = 0; expect(!fm_match(big, name), "...and does NOT match a name that has only 100 of those characters (a long term is never cut short)"); }
    {   /* model check against a naive recursive matcher on a tiny alphabet */
        unsigned long long seed = 99ULL; int bad = 0, runs = 0;
        #define NAIVE_LOWER(c) ((c) >= 'A' && (c) <= 'Z' ? (c) + 32 : (c))
        for (int r = 0; r < 20000; r++) {
            char p[12], s[9]; int pl, sl, i;
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; pl = (int)((seed >> 40) % 8); seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; sl = (int)((seed >> 40) % 8);
            for (i = 0; i < pl; i++) { seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; int c = (int)((seed >> 44) % 5); p[i] = c == 0 ? '*' : c == 1 ? '?' : c == 2 ? 'a' : c == 3 ? 'B' : 'b'; }
            for (i = 0; i < sl; i++) { seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; int c = (int)((seed >> 44) % 3); s[i] = c == 0 ? 'a' : c == 1 ? 'b' : 'B'; }
            p[pl] = 0; s[sl] = 0; if (!pl) continue;
            int haswild = 0; for (i = 0; i < pl; i++) if (p[i] == '*' || p[i] == '?') haswild = 1;
            char mp[12]; int ml = pl;                                     /* the model's pattern: a plain term is a substring, i.e. *term* */
            if (haswild) memcpy(mp, p, (size_t)pl); else { mp[0] = '*'; memcpy(mp + 1, p, (size_t)pl); mp[pl + 1] = '*'; ml = pl + 2; }
            /* naive: dp over (i,j) */
            char dp[12][10]; memset(dp, 0, sizeof dp); dp[0][0] = 1;
            for (i = 0; i <= ml; i++) for (int j = 0; j <= sl; j++) {
                if (i == 0 && j == 0) continue;
                int v = 0;
                if (i > 0 && mp[i-1] == '*') v = dp[i-1][j] || (j > 0 && dp[i][j-1]);
                else if (i > 0 && j > 0) v = dp[i-1][j-1] && (mp[i-1] == '?' || NAIVE_LOWER(mp[i-1]) == NAIVE_LOWER(s[j-1]));
                dp[i][j] = (char)v;
            }
            int want = dp[ml][sl]; int got = fm_match(p, s); runs++;
            if (want != got) { if (bad++ < 3) printf("    pattern %s name %s want %d got %d\n", p, s, want, got); }
        }
        expect(bad == 0 && runs > 15000, "20000 random patterns and names agree with a dynamic-programming matcher");
    }
    printf("\n%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
