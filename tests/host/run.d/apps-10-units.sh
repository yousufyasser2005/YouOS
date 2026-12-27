# app modules: editor, file list, decoders, view models
cd "$ROOT"
gcc -g -O0 -fsanitize=address,undefined -I include -o "$W/txarena_test" tests/host/txarena_test.c || { echo "arena test build failed"; exit 1; }
"$W/txarena_test" > "$W/txa.out" 2>&1; rc=$?; grep -c '^  ok' "$W/txa.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "editor memory arena" || { cat "$W/txa.out"; bad "editor memory arena"; }
gcc -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -I include -o "$W/textedit_test" tests/host/textedit_test.c || { echo "textedit test build failed"; exit 1; }
"$W/textedit_test" > "$W/te.out" 2>&1; rc=$?; grep -c '^  ok' "$W/te.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "text engine" || { cat "$W/te.out"; bad "text engine"; }
gcc -g -O0 -fsanitize=address,undefined -I include -o "$W/lineedit_test" tests/host/lineedit_test.c || { echo "lineedit test build failed"; exit 1; }
"$W/lineedit_test" > "$W/le.out" 2>&1; rc=$?; grep -c '^  ok' "$W/le.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "single-line field + password rule" || { cat "$W/le.out"; bad "single-line field + password rule"; }
gcc -g -O0 -fsanitize=address,undefined -I include -o "$W/npcore_test" tests/host/npcore_test.c || { echo "npcore test build failed"; exit 1; }
"$W/npcore_test" > "$W/npc.out" 2>&1; rc=$?; grep -c '^  ok' "$W/npc.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "Notepad helpers (paths, names, sorting, tabs, scrollbar)" || { cat "$W/npc.out"; bad "Notepad helpers"; }
timeout 200 gcc -g -O0 -fsanitize=address,undefined -fno-sanitize-recover=undefined -I include -o "$W/notepad_test" tests/host/notepad_test.c || { echo "notepad test build failed"; exit 1; }
timeout 120 "$W/notepad_test" > "$W/np.out" 2>&1; rc=$?; grep -c '^  ok' "$W/np.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "Notepad window (tabs, dialogs, save/replace/close flows, wrap, clipboard) on the real code" || { grep -E "FAIL|ERROR|runtime" "$W/np.out" | head; bad "Notepad window"; }
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -I include -o "$W/fmtsize_test" tests/host/fmtsize_test.c || { echo "fmtsize test build failed"; exit 1; }
"$W/fmtsize_test" > "$W/fz.out" 2>&1; rc=$?; grep -c '^  ok' "$W/fz.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "file sizes and dates as text (20 MB reads 20.0 MB; 175,000 days of calendar arithmetic)" || { grep -E "FAIL|ERROR|runtime" "$W/fz.out" | head; bad "file sizes and dates as text"; }
gcc -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/imgdec_test" tests/host/imgdec_test.c -lm || { echo "imgdec test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/imgdec_test" "$ROOT/tests/host/data" > "$W/imgdec.out" 2>&1; rc=$?; grep -c '^  ok' "$W/imgdec.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "image decoders with caller limits (PNG all filters, JPEG 4:2:0/4:2:2/4:4:4 at 1920x1080, caps, scratch bounds)" || { grep -E "FAIL|ERROR|runtime" "$W/imgdec.out" | head; bad "image decoders with caller limits"; }
gcc -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/setview_test" tests/host/setview_test.c || { echo "setview test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/setview_test" > "$W/setview.out" 2>&1; rc=$?; grep -c '^  ok' "$W/setview.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "settings window view model (layout, page search, hit-testing, scrolling, keys, 20000 random steps)" || { grep -E "FAIL|ERROR|runtime" "$W/setview.out" | head; bad "settings window view model"; }
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/chooser_test" tests/host/chooser_test.c || { echo "chooser test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/chooser_test" > "$W/chooser.out" 2>&1; rc=$?; grep -c '^  ok' "$W/chooser.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "picture chooser view model (footer layout, image filter, pick rules, label fitting, keys, start folder)" || { grep -E "FAIL|ERROR|runtime" "$W/chooser.out" | head; bad "picture chooser view model"; }
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -I include -o "$W/libclass_test" tests/host/libclass_test.c || { echo "libclass test build failed"; exit 1; }
"$W/libclass_test" > "$W/lc.out" 2>&1; rc=$?; grep -c '^  ok' "$W/lc.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "library classification (every extension of Pictures, Music, Videos, Documents, Archives, Code)" || { grep -E "FAIL|ERROR|runtime|missing|not in spec" "$W/lc.out" | head; bad "library classification"; }
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -I include -o "$W/fmsort_test" tests/host/fmsort_test.c || { echo "fmsort test build failed"; exit 1; }
"$W/fmsort_test" > "$W/fs.out" 2>&1; rc=$?; grep -c '^  ok' "$W/fs.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "listing sort (natural names, five keys, stable) and the search box (terms, wildcards)" || { grep -E "FAIL|ERROR|runtime" "$W/fs.out" | head; bad "listing sort and search"; }
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -I include -o "$W/libindex_test" tests/host/libindex_test.c || { echo "libindex test build failed"; exit 1; }
"$W/libindex_test" > "$W/li.out" 2>&1; rc=$?; grep -c '^  ok' "$W/li.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "library index (incremental walk, paging, caps, queries, when to rescan)" || { grep -E "FAIL|ERROR|runtime" "$W/li.out" | head; bad "library index"; }
cat > "$W/memcheck.c" <<'MEMEOF'
#include "user/src/textedit.h"
typedef struct { char name[32]; unsigned int size; unsigned char is_dir; } Dirent;
#include "user/src/npcore.h"
#define LE_CLIP_SET(b, n) ((void)0)
#define LE_CLIP_GET(b, m) 0
#include "user/src/lineedit.h"
#include "user/src/termsel.h"
#include "user/src/ctxmenu.h"
#include "user/src/notiflist.h"
#include "user/src/cliphist.h"
int use_cbh(ClipHist* h, const char* t, int n, char* o, int cap) {
    int r = cbh_add(h, t, n); cbh_remove(h, 0); cbh_clear(h); cbh_init(h);
    r += cbh_should_read(h, 1, 2, 1) + cbh_count(h) + cbh_len(h, 0) + (cbh_text(h, 0) != 0) + cbh_preview(t, n, o, cap, 40) + cbh_label(t, n, o, cap);
    CbpState st = { 0, 0 }; r += cbp_key(&st, 3, 1002); cbp_fix(&st, 3); cbp_wheel(&st, 12, 2);
    int x, y; cbp_place(1920, 1000, 5, &x, &y);
    return r + x + y + cbp_row_at(x, y, 5, 0, 10, 10) + cbp_del_at(x, y, 5, 0, 10, 10) + cbp_clear_at(x, y, 10, 10) + cbp_inside(x, y, 5, 10, 10);
}
int use_nl(const char* t, const char* m, char* o, int cap) {
    return nl_format_one(t, m, o, cap) + nl_format_all(t, 32, m, 64, 1, o, cap) + nl_row_at(0, 0, 380, 64, 5, 8, 1, 50, 100) + nl_clamp_scroll(8, 2, 5);
}
int use_ctx(CtxMenu* m, int x, int y) {
    cm_build(m, CMK_EDITOR, 1, 1, 1, 1, 1, 1); cm_build_notif(m, 0, 3); cm_place(m, x, y, 1920, 1000); cm_close(m);
    return cm_item_at(m, x, y) + cm_height(m) + cm_inside(m, x, y) + (int)cm_label(CM_COPY)[0] + (int)cm_hint(CM_COPY, 1)[0];
}
int use_term(TermSel* s, const TermView* v, TermPaste* p, char* b, int n) {
    ts_init(s); ts_mouse_down(s, v, 9, 40, 5); ts_mouse_drag(s, v, 60, 70); ts_mouse_up(s); ts_scrolled(s, 1); ts_clear(s);
    tp_load(p, 0, 1, b, n, 1); tp_cancel(p); int c; int k = ts_classify_ctrl(n, 1, &c);
    return ts_extract(s, v, b, n) + ts_len(v, 0) + k + c;
}
int use_other(Dirent* e, int n, char* b, LineEdit* le) {
    np_sort_entries(e, n); np_join(b, 64, "/ycfs", "x"); np_parent(b, 64, "/ycfs/a"); np_check_name(b); np_default_ext(b, 64);
    np_tab_label(b, 64, "n", 1, 9); int ty, th; np_thumb(9, 3, 1, 90, 12, &ty, &th); np_untitled(b, 64, 3);
    le_init(le, b, 64, 1); le_set(le, "x"); le_key(le, 'a', 0, 1); le_key(le, 'v', 0, 1); le_key(le, 'c', 0, 1); le_key(le, 'x', 0, 1); le_key(le, 65, 0, 0);
    return ty + th + np_find_entry(e, n, "q") + np_scroll_to_show(0, 3, 9, 20) + np_click_count(1, 0, 0, 0, 1, 0, 0, 5);
}
int use_all(TxDoc* d, const char* s, int n) {
    tx_init(d); tx_load(d, s, n); tx_insert(d, s, n, 0); tx_type_char(d, 'a'); tx_backspace(d); tx_delete_fwd(d);
    tx_undo(d); tx_redo(d); tx_layout(d, 40); tx_select_all(d); tx_select_word_at(d, 1); tx_select_line_at(d, 1);
    tx_move_left(d,1); tx_move_right(d,1); tx_move_rows(d,1,0); tx_move_home(d,0); tx_move_end(d,0);
    tx_move_word_left(d,0); tx_move_word_right(d,0); tx_click(d,1,1,0); tx_normalize((char*)s,s,n);
    int a,b; tx_logical_pos(d,3,&a,&b); char o[8]; tx_get_sel(d,o,8); tx_mark_saved(d); tx_release(d);
    return tx_modified(d) + tx_rows(d) + tx_row_of(d,0) + tx_col_of(d,0,0) + tx_off_at(d,0,0,0) + a + b;
}
MEMEOF
leaked=""
for o in -O2 -O3 -Os; do
    gcc -I . -ffreestanding -fno-stack-protector -mno-red-zone -mno-mmx -mno-sse -mno-sse2 $o -fno-pic -mcmodel=large -c "$W/memcheck.c" -o "$W/memcheck.o" 2>/dev/null
    leaked="$leaked$(nm -u "$W/memcheck.o" | grep -E 'mem(cpy|set|move|cmp)' | tr '\n' ' ')"
done
[ -z "$leaked" ] && ok "text engine compiles with no memcpy/memset/memmove calls (userspace has no libc)" || bad "engine needs libc helpers: $leaked"

cat > "$W/memcheck2.c" <<'MEMEOF2'
#include "user/src/fmtsize.h"
#include "user/src/libclass.h"
#include "user/src/fmsort.h"
#include "user/src/fmsearch.h"
#include "user/src/libindex.h"
#include "user/src/fmview.h"
static LibIndex g;
static int lister(const char* p, FsEnt* o, int m, int skip, void* c) { (void)p; (void)c; o[0].name[0] = 'a'; o[0].is_dir = 0; o[0].size = 1; return m > skip ? 1 : 0; }
int use_fm(char* out, unsigned long long v, unsigned short* ord, unsigned short* tmp, int n) {
    fmz_size(v, out); fmz_entry_size(v, 1, out); fmz_size_exact(v, out); fmz_date(v, out); fmz_date_full(v, out);
    int r = (int)fmz_created_or_modified(v, v) + (int)lib_classify(out) + lib_extension(out, out) + lib_ext_listed(0, out) + (lib_name(0)[0]);
    FmSort s = { 0, 1, 1 }; fm_sort(&g, li_key, ord, n, s, tmp);
    r += fm_match(out, out) + fm_query_active(out) + fms_name_cmp(out, out) + (fms_ext(out)[0]);
    li_init(&g); li_poll(&g, v, v, 0); li_run(&g, lister, 0, 10); r += li_query(&g, 0, out, ord, n); r += li_file_path(&g, 0, out, 64);
    li_start(&g, v, v); r += li_step(&g, lister, 0) + li_member(&g, 0, 1);
    FmLayout L; FmCol cols[8]; FmCrumb cr[FMV_CRUMB_MAX]; FmHist h; FmPlace pl; FmMenuItem mi[FMV_MENU_MAX]; FmRect rc; int ox, oy;
    fmv_layout(&L, (int)v, (int)v, FMV_LIST, 1); r += fmv_columns(L.body.w, 1, cols) + fmv_side_at(&L, 1, 2) + fmv_head_at(&L, cols, 3, 1, 2) + fmv_item_at(&L, n, 0, 3, 4) + fmv_nav(&L, n, 0, FMK_DOWN) + fmv_reveal(&L, n, 0, 1) + fmv_wheel(&L, n, 0, 1);
    r += fmv_item_rect(&L, n, 0, 0, &rc) + fmv_sb_scroll_at(100, n, 3, 5) + fmv_crumbs(out, 100, cr, FMV_CRUMB_MAX) + fmv_crumb_at(cr, 2, 3);
    fmh_init(&h); fmv_place_set(&pl, FMV_FOLDER, 0, out); fmh_push(&h, &pl); r += fmh_can_back(&h) + (fmh_back(&h) != 0) + fmh_can_fwd(&h) + (fmh_fwd(&h) != 0) + fmv_parent(out, out, 64) + fmv_icon_kind(out, 0);
    fmv_rel(out, out, 64); fmv_kind_label(out, 0, out, 64); fmv_status(out, 64, n, 1, 5, 1, 2); r += fmv_menu_build(mi, 1, 1, 1) + fmv_menu_at(mi, 3, 1, 2, 3, 4); fmv_menu_place(1, 2, 3, 4, 5, 6, 7, 8, &ox, &oy); r += ox + oy;
    return r;
}
MEMEOF2
leaked2=""; built2=1
for o in -O2 -O3 -Os; do
    gcc -I . -Wall -Wextra -ffreestanding -fno-stack-protector -mno-red-zone -mno-mmx -mno-sse -mno-sse2 $o -fno-pic -mcmodel=large -c "$W/memcheck2.c" -o "$W/memcheck2.o" 2> "$W/memcheck2.err" || built2=0
    leaked2="$leaked2$(nm -u "$W/memcheck2.o" 2>/dev/null | tr '\n' ' ')"
done
[ $built2 -eq 1 ] && [ ! -s "$W/memcheck2.err" ] && [ -z "$leaked2" ] && ok "file manager modules (sizes, libraries, sort, search, index) compile warning-free with the user flags and need NO libc symbol" || { cat "$W/memcheck2.err" | head -5; bad "file manager modules need libc helpers or do not compile: $leaked2"; }
