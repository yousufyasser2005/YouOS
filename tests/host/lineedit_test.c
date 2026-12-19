#include <stdio.h>
#include <string.h>
static char fake_clip[1024]; static int fake_len = 0, clip_writes = 0;
#define LE_CLIP_SET(b, n) do { memcpy(fake_clip, (b), (n)); fake_len = (n); clip_writes++; } while (0)
#define LE_CLIP_GET(b, m) ((fake_len > (m) ? memcpy((b), fake_clip, (m)) : memcpy((b), fake_clip, fake_len)), (fake_len > (m) ? (m) : fake_len))
#include "../../user/src/lineedit.h"
static int failures = 0, checks = 0;
#define expect(c, msg) do { checks++; if (c) printf("  ok    %s\n", msg); else { printf("  FAIL  %s\n", msg); failures++; } } while (0)
static int oct(char c) { return c >= '0' && c <= '7'; }
static int is(LineEdit* e, const char* s) { return e->len == (int)strlen(s) && !strcmp(e->buf, s) && e->buf[e->len] == 0; }
int main(void) {
    char b[16]; LineEdit e; le_init(&e, b, sizeof b, 0);
    printf("== single-line field (lineedit.h)\n");
    for (const char* p = "hello"; *p; p++) le_type(&e, *p);
    expect(is(&e, "hello") && e.cursor == 5, "typing");
    le_left(&e, 0); le_left(&e, 0); le_type(&e, 'X'); expect(is(&e, "helXlo") && e.cursor == 4, "insert in the middle");
    le_backspace(&e); expect(is(&e, "hello") && e.cursor == 3, "backspace"); le_delete(&e); expect(is(&e, "helo"), "delete");
    le_home(&e, 0); le_backspace(&e); expect(is(&e, "helo") && e.cursor == 0, "backspace at the start does nothing");
    le_end(&e, 0); le_delete(&e); expect(is(&e, "helo"), "delete at the end does nothing");
    le_select_all(&e); le_type(&e, 'Z'); expect(is(&e, "Z"), "typing over a selection replaces it");
    le_set(&e, "0123456789ABCDE"); expect(e.len == 15, "fills the buffer exactly (cap-1)");
    expect(le_type(&e, 'x') == 0 && is(&e, "0123456789ABCDE"), "a full field accepts nothing more");
    le_set(&e, "abc"); le_select_all(&e); expect(le_insert(&e, "0123456789ABCDEFGHI", 19) == 15 && e.len == 15, "a paste larger than the field is cut to fit");
    le_set(&e, "a\tb\n\x01z\x7f\xff" "c"); le_set(&e, ""); le_insert(&e, "a\tb\n\x01z\x7f\xff" "c", 9); expect(is(&e, "abzc"), "control characters, newline and non-ASCII bytes are skipped on insert");
    le_set(&e, "foo bar.baz"); le_home(&e, 0); le_word_right(&e, 0); expect(e.cursor == 4, "Ctrl+Right: next word"); le_word_right(&e, 0); expect(e.cursor == 7, "...");
    le_word_left(&e, 0); expect(e.cursor == 4, "Ctrl+Left"); le_end(&e, 1); { int a, bb; le_sel(&e, &a, &bb); expect(a == 4 && bb == 11, "Shift+End selects to the end"); }
    printf("== clipboard\n");
    le_set(&e, "copy me"); le_home(&e, 0); le_word_right(&e, 1);
    expect(le_key(&e, 'c', 0, 1) == 1 && fake_len == 5 && !memcmp(fake_clip, "copy ", 5) && is(&e, "copy me"), "Ctrl+C copies the selection and leaves the text");
    le_end(&e, 0); le_key(&e, 'v', 0, 1); expect(is(&e, "copy mecopy "), "Ctrl+V pastes at the cursor");
    le_set(&e, "cut this"); le_home(&e, 0); le_word_right(&e, 1); le_key(&e, 'x', 0, 1); expect(is(&e, "this") && !memcmp(fake_clip, "cut ", 4), "Ctrl+X copies and deletes");
    le_key(&e, 'a', 0, 1); expect(le_has_sel(&e) && e.cursor == 4 && e.anchor == 0, "Ctrl+A selects all");
    printf("== password fields\n");
    char pb[16]; LineEdit pw; le_init(&pw, pb, sizeof pb, 1);
    for (const char* p = "s3cret"; *p; p++) le_key(&pw, *p, 0, 0);
    expect(is(&pw, "s3cret") && le_display_char(&pw, 2) == '*', "typing works; the display shows bullets, never the text");
    int w0 = clip_writes; strcpy(fake_clip, "OLD"); fake_len = 3;
    le_select_all(&pw);
    expect(le_key(&pw, 'c', 0, 1) == 1 && clip_writes == w0 && !memcmp(fake_clip, "OLD", 3), "Ctrl+C in a password field copies NOTHING (the clipboard keeps what it had)");
    le_select_all(&pw);
    expect(le_key(&pw, 'x', 0, 1) == 1 && clip_writes == w0 && is(&pw, "s3cret"), "Ctrl+X in a password field copies nothing AND deletes nothing");
    le_select_all(&pw); le_key(&pw, 'v', 0, 1); expect(is(&pw, "OLD"), "pasting INTO a password field works (replacing the selection)");
    le_set(&pw, "abc"); le_select_all(&pw); expect(le_copy(&pw) == 0 && clip_writes == w0, "le_copy on a password field returns 0");
    printf("== character filter (octal field) and the shared view numbers (v43)\n");
    { char ob[4]; LineEdit o; le_init(&o, ob, sizeof ob, 0);
      expect(le_key_f(&o, '9', 0, 0, oct) == 1 && is(&o, ""), "a refused character is still a used key but changes nothing");
      le_key_f(&o, '7', 0, 0, oct); le_key_f(&o, '5', 0, 0, oct); le_key_f(&o, 'x', 0, 0, oct); expect(is(&o, "75"), "digits 0-7 are accepted, others not");
      le_select_all(&o); le_key_f(&o, 'z', 0, 0, oct); expect(is(&o, "75") && le_has_sel(&o), "a refused character does not delete the selection");
      le_key_f(&o, '1', 0, 0, oct); expect(is(&o, "1"), "an accepted one replaces it");
      memcpy(fake_clip, "2938", 4); fake_len = 4; le_key_f(&o, 'v', 0, 1, oct); expect(is(&o, "123"), "paste keeps only octal digits and stops at the capacity (3)");
      le_select_all(&o); memcpy(fake_clip, "89", 2); fake_len = 2; expect(le_paste_f(&o, oct) == 0 && is(&o, "123") && le_has_sel(&o), "pasting nothing acceptable leaves text and selection alone");
      le_select_all(&o); expect(le_insert_f(&o, "", 0, oct) == 0 && is(&o, ""), "inserting 0 characters still deletes the selection (Cut relies on it)");
      le_select_all(&o); le_key(&o, 'a', 0, 0); expect(is(&o, "a"), "without a filter any printable character is accepted (le_key unchanged)"); }
    { char vb[64]; LineEdit v; le_init(&v, vb, sizeof vb, 0); le_set(&v, "hello world");
      expect(le_first(&v, 37) == 0, "the view starts at 0 while the cursor fits");
      le_set(&v, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijkl");
      expect(le_first(&v, 37) == 2 && v.cursor - le_first(&v, 37) == 36, "at the end of 38 characters the cursor is in the last (37th) column");
      le_goto(&v, 36, 0); expect(le_first(&v, 37) == 0, "with the cursor at 36 the view is back at 0");
      le_goto(&v, 37, 0); expect(le_first(&v, 37) == 1, "37 -> 1");
      le_set(&v, "hello world");
      expect(le_col_at(&v, 40, 37) == 5 && le_col_at(&v, 43, 37) == 5 && le_col_at(&v, 44, 37) == 6, "a click maps to the nearest boundary: 40 -> 5, 43 -> 5, 44 -> 6");
      expect(le_col_at(&v, -20, 37) == 0 && le_col_at(&v, 5000, 37) == 11, "left of the text -> 0, far right -> the end");
      le_set(&v, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijkl");
      expect(le_col_at(&v, 32, 37) == 6 && le_col_at(&v, 5000, 37) == 38, "in scrolled text the hidden characters are added (4 + 2 = 6); far right is the end");
      le_set(&v, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmn"); le_goto(&v, 38, 0);
      expect(le_first(&v, 37) == 2 && le_col_at(&v, 5000, 37) == 39, "scrolled with text to the right of the cursor: far right is one past the cursor column, not the end");
      expect(le_first(&v, 0) == 0 && le_col_at(&v, 100, 0) == 0, "a zero-width view is harmless"); }
    printf("\n%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
