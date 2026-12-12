/* Host test for user/src/textwrap.h (word wrap for notifications). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "user/src/textwrap.h"
static int fails = 0, checks = 0;
static void ck(int c, const char *m) { checks++; if (c) printf("  ok    %s\n", m); else { printf("  FAIL  %s\n", m); fails++; } }
static TwOut O;
static int is(int i, const char *s) { return i < O.n && !strcmp(O.line[i], s); }
static void nospace(const char *s, char *out, int stop_at_dots) { int k = 0; for (; *s; s++) if (*s != ' ' && *s != '\t' && *s != '\n' && *s != '\r') out[k++] = *s; out[k] = 0; (void)stop_at_dots; }

int main(void) {
    tw_wrap(&O, "", 30, 2); ck(O.n == 1 && is(0, "") && !O.truncated, "empty text: one empty line");
    tw_wrap(&O, "   \t\n ", 30, 2); ck(O.n == 1 && is(0, "") && !O.truncated, "only blanks: one empty line");
    tw_wrap(&O, "Wallpaper changed", 30, 2); ck(O.n == 1 && is(0, "Wallpaper changed") && !O.truncated, "short text stays on one line");
    tw_wrap(&O, "  a   b \n c  ", 30, 2); ck(O.n == 1 && is(0, "a b c"), "blanks collapse to one space, edges trimmed (tab, newline too)");

    /* the two real messages that ran off the card (34 columns) and off the toast (30 columns) */
    tw_wrap(&O, "unsupported JPEG type (need baseline sequential)", 34, 2);
    ck(O.n == 2 && is(0, "unsupported JPEG type (need") && is(1, "baseline sequential)") && !O.truncated, "JPEG message on a 34-column card: 2 lines, split at a space");
    tw_wrap(&O, "picture is larger than 1920 x 1080 pixels", 34, 2);
    ck(O.n == 2 && is(0, "picture is larger than 1920 x 1080") && is(1, "pixels"), "size message on a 34-column card: the first line is exactly 34 characters, then 'pixels'");
    tw_wrap(&O, "picture is larger than 1920 x 1080 pixels", 30, 2);
    ck(O.n == 2 && is(0, "picture is larger than 1920 x") && is(1, "1080 pixels"), "same message on a 30-column toast");

    /* exact fits */
    tw_wrap(&O, "aaaaaaaaaa", 10, 2); ck(O.n == 1 && is(0, "aaaaaaaaaa"), "a word of exactly `cols` characters fits one line");
    tw_wrap(&O, "aaaaaaaaaab", 10, 2); ck(O.n == 2 && is(0, "aaaaaaaaaa") && is(1, "b"), "one character more breaks the word");
    tw_wrap(&O, "aaaa bbbbb", 10, 2); ck(O.n == 1 && is(0, "aaaa bbbbb"), "two words filling the line exactly stay together");
    tw_wrap(&O, "aaaa bbbbbc", 10, 2); ck(O.n == 2 && is(0, "aaaa") && is(1, "bbbbbc"), "one more character moves the second word down");
    tw_wrap(&O, "aaaa bbbbbbbbbbbbbbbbbbbb", 10, 3); ck(O.n == 3 && is(0, "aaaa") && is(1, "bbbbbbbbbb") && is(2, "bbbbbbbbbb"), "a long word is not started on a used line; it is broken at `cols` on its own lines");

    /* truncation */
    tw_wrap(&O, "one two three four five six", 10, 2); ck(O.n == 2 && O.truncated && is(0, "one two") && is(1, "three f..."), "too long for max_lines: the last line ends with '...' within `cols`");
    tw_wrap(&O, "one two three four", 10, 2); ck(O.n == 2 && !O.truncated && is(1, "three four"), "text that exactly fills max_lines is NOT marked truncated");
    tw_wrap(&O, "one two three fourx", 10, 2); ck(O.truncated && O.n == 2 && is(0, "one two") && is(1, "three..."), "...but one more character is: the word that no longer fits is dropped whole, then '...'");
    tw_wrap(&O, "aaaaaaaaaa bbbbbbbbbb cccccccccc", 10, 2); ck(O.truncated && is(0, "aaaaaaaaaa") && is(1, "bbbbbbb..."), "a full last line is shortened to make room for the three dots");
    tw_wrap(&O, "abcdefghijklmnop", 4, 1); ck(O.n == 1 && O.truncated && is(0, "a..."), "smallest width (4) with one line");
    tw_wrap(&O, "abcd", 3, 2); ck(O.n == 1 && is(0, "abcd"), "width below 4 is raised to 4 (a 4-letter word then fits)");
    tw_wrap(&O, "x y z w v u t s r q p o n m l k j i h g f e d c b a", 4, 9); ck(O.n <= TW_MAX_LINES, "max_lines above TW_MAX_LINES is limited");
    tw_wrap(&O, "a b", 30, 0); ck(O.n == 1, "max_lines below 1 is raised to 1");
    { char longs[300]; memset(longs, 'z', 299); longs[299] = 0; tw_wrap(&O, longs, 500, 2); ck(O.n == 2 && strlen(O.line[0]) == TW_LINE_MAX - 1 && O.truncated, "cols above the line buffer is limited to TW_LINE_MAX-1, no overflow"); }

    /* properties over random texts: lines never longer than cols; no character lost or invented */
    { unsigned seed = 7; int good = 1, trunc_seen = 0;
      for (int round = 0; round < 4000 && good; round++) {
          char t[200]; int l = (int)(seed % 120); seed = seed * 1103515245u + 12345u;
          for (int i = 0; i < l; i++) { seed = seed * 1103515245u + 12345u; unsigned c = (seed >> 16) % 8; t[i] = c < 2 ? ' ' : c == 2 ? '\n' : (char)('a' + (seed >> 20) % 26); } t[l] = 0;
          int cols = 4 + (int)((seed >> 8) % 40), ml = 1 + (int)((seed >> 12) % 4); tw_wrap(&O, t, cols, ml);
          if (O.n < 1 || O.n > ml) good = 0;
          for (int i = 0; i < O.n; i++) { int ll = (int)strlen(O.line[i]); if (ll > cols) good = 0; if (i + 1 < O.n && ll == 0) good = 0; if (ll && (O.line[i][0] == ' ' || O.line[i][ll - 1] == ' ')) good = 0; if (strstr(O.line[i], "  ")) good = 0; }
          char all[600], in[300], got[600]; all[0] = 0; for (int i = 0; i < O.n; i++) strcat(all, O.line[i]);
          nospace(t, in, 0); nospace(all, got, 0);
          if (O.truncated) { trunc_seen++; int gl = (int)strlen(got); if (gl < 3 || strcmp(got + gl - 3, "...")) good = 0; else { got[gl - 3] = 0; if (strncmp(in, got, strlen(got)) != 0) good = 0; if (strlen(in) <= strlen(got)) good = 0; } }
          else if (strcmp(in, got)) good = 0;
      }
      ck(good, "4000 random texts: every line fits, none starts/ends with a blank or is empty before the last, nothing lost or invented, truncation only when needed");
      ck(trunc_seen > 100, "(the random texts did exercise truncation)"); }
    printf("%d checks\n", checks);
    return fails != 0;
}
