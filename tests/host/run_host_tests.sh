#!/usr/bin/env bash
# Host-side regression tests for the storage stack (no QEMU needed).
#   - tools/ycfs.py        (format / put / get / rm / fsck / migrate)
#   - kernel/fs/ycfs.c     (the REAL kernel source, compiled for the host with a file-backed fake disk)
#   - kernel/drivers/ata.c (the REAL driver against a spec-modelled mock IDE controller; LBA28 vs LBA48)
# Run from the repository root:   bash tests/host/run_host_tests.sh
# Needs: gcc (host compiler), python3.  Uses ~200MB of temp space, mostly sparse.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd); cd "$ROOT"
W=$(mktemp -d /tmp/youos_hosttest.XXXXXX); trap 'rm -rf "$W"' EXIT
Y="python3 $ROOT/tools/ycfs.py"; fails=0
ok()   { echo "  ok    $1"; }
bad()  { echo "  FAIL  $1"; fails=$((fails+1)); }
check(){ if eval "$2" >/dev/null 2>&1; then ok "$1"; else bad "$1"; fi; }

echo "== build host harnesses"
gcc -g -w -fsanitize=address,undefined -I include -o "$W/kh" tests/host/ycfs_kernel_harness.c kernel/fs/ycfs.c || { echo "harness build failed"; exit 1; }
python3 "$ROOT/tests/host/gen_ata_mock.py" "$ROOT" "$W" || { echo "ata mock generation failed"; exit 1; }
cp tests/host/ata_mock_test.c tests/host/vga_stub.c "$W/"
gcc -g -w -I include -I "$W" -o "$W/ata_test" "$W/ata_mock_test.c" "$W/vga_stub.c" || { echo "ata test build failed"; exit 1; }

echo "== ATA driver: LBA28 below 2^28 sectors, LBA48 above (mock controller)"
"$W/ata_test" > "$W/ata.out" 2>&1; rc=$?; grep -c '^ok' "$W/ata.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "ATA driver" || { cat "$W/ata.out"; bad "ATA driver"; }

echo "== kernel mutex: mutual exclusion, recursion, owner death, deferred kill (real sync.c, simulated scheduler)"
gcc -g -O0 -fsanitize=undefined -DSYNC_HOST_TEST -I include -o "$W/sync_test" tests/host/sync_test.c kernel/proc/sync.c || { echo "sync test build failed"; exit 1; }
"$W/sync_test" > "$W/sync.out" 2>&1; rc=$?; grep -c '^  ok' "$W/sync.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "kernel mutex" || { cat "$W/sync.out"; bad "kernel mutex"; }

echo "== clipboard, key events, editor memory and the text engine (kernel/clipboard.c, keyev.h, txarena.h, textedit.h)"
gcc -g -O0 -fsanitize=address,undefined -I include -o "$W/clip_test" tests/host/clip_test.c kernel/clipboard.c || { echo "clip test build failed"; exit 1; }
"$W/clip_test" > "$W/clip.out" 2>&1; rc=$?; grep -c '^  ok' "$W/clip.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "system clipboard + key events" || { cat "$W/clip.out"; bad "system clipboard + key events"; }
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
gcc -g -O0 -fsanitize=address,undefined -fno-sanitize-recover=undefined -I include -o "$W/termsel_test" tests/host/termsel_test.c || { echo "termsel test build failed"; exit 1; }
"$W/termsel_test" > "$W/ts.out" 2>&1; rc=$?; grep -c '^  ok' "$W/ts.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "terminal clipboard core (selection, copy text, paste sanitising + pacing, Ctrl keys)" || { grep -E "FAIL|ERROR|runtime" "$W/ts.out" | head; bad "terminal clipboard core"; }
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -o "$W/ctxmenu_test" tests/host/ctxmenu_test.c || { echo "ctxmenu test build failed"; exit 1; }
"$W/ctxmenu_test" > "$W/cm.out" 2>&1; rc=$?; grep -c '^  ok' "$W/cm.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "right-click menu logic (entries, enabling, placement, hit testing)" || { grep -E "FAIL|ERROR|runtime" "$W/cm.out" | head; bad "right-click menu logic"; }
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -o "$W/notiflist_test" tests/host/notiflist_test.c || { echo "notiflist test build failed"; exit 1; }
"$W/notiflist_test" > "$W/nl.out" 2>&1; rc=$?; grep -c '^  ok' "$W/nl.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "notification list logic (which card is under the pointer, Copy / Copy All text)" || { grep -E "FAIL|ERROR|runtime" "$W/nl.out" | head; bad "notification list logic"; }
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -o "$W/cliphist_test" tests/host/cliphist_test.c || { echo "cliphist test build failed"; exit 1; }
"$W/cliphist_test" > "$W/chh.out" 2>&1; rc=$?; grep -c '^  ok' "$W/chh.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "clipboard history (store, dedupe, previews, panel keys and geometry, random-operation model)" || { grep -E "FAIL|ERROR|runtime" "$W/chh.out" | head; bad "clipboard history"; }
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I include -o "$W/ttyfg_test" tests/host/ttyfg_test.c || { echo "ttyfg test build failed"; exit 1; }
"$W/ttyfg_test" > "$W/tf.out" 2>&1; rc=$?; grep -c '^  ok' "$W/tf.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "terminal foreground job selection (which process Ctrl+C stops, per terminal)" || { grep -E "FAIL|ERROR|runtime" "$W/tf.out" | head; bad "terminal foreground job selection"; }
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -I include -o "$W/fmtsize_test" tests/host/fmtsize_test.c || { echo "fmtsize test build failed"; exit 1; }
"$W/fmtsize_test" > "$W/fz.out" 2>&1; rc=$?; grep -c '^  ok' "$W/fz.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "file sizes and dates as text (20 MB reads 20.0 MB; 175,000 days of calendar arithmetic)" || { grep -E "FAIL|ERROR|runtime" "$W/fz.out" | head; bad "file sizes and dates as text"; }
gcc -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/imgdec_test" tests/host/imgdec_test.c -lm || { echo "imgdec test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/imgdec_test" "$ROOT/tests/host/data" > "$W/imgdec.out" 2>&1; rc=$?; grep -c '^  ok' "$W/imgdec.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "image decoders with caller limits (PNG all filters, JPEG 4:2:0/4:2:2/4:4:4 at 1920x1080, caps, scratch bounds)" || { grep -E "FAIL|ERROR|runtime" "$W/imgdec.out" | head; bad "image decoders with caller limits"; }
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/cfgstore_test" tests/host/cfgstore_test.c || { echo "cfgstore test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/cfgstore_test" > "$W/cfgstore.out" 2>&1; rc=$?; grep -c '^  ok' "$W/cfgstore.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "versioned settings store (key=value text, unknown keys kept, tolerant reader, migration from the old yos.cfg blob)" || { grep -E "FAIL|ERROR|runtime" "$W/cfgstore.out" | head; bad "versioned settings store"; }
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/textwrap_test" tests/host/textwrap_test.c || { echo "textwrap test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/textwrap_test" > "$W/textwrap.out" 2>&1; rc=$?; grep -c '^  ok' "$W/textwrap.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "notification word wrap (examples, exact fits, truncation, 4000 random texts)" || { grep -E "FAIL|ERROR|runtime" "$W/textwrap.out" | head; bad "notification word wrap"; }
gcc -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/setview_test" tests/host/setview_test.c || { echo "setview test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/setview_test" > "$W/setview.out" 2>&1; rc=$?; grep -c '^  ok' "$W/setview.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "settings window view model (layout, page search, hit-testing, scrolling, keys, 20000 random steps)" || { grep -E "FAIL|ERROR|runtime" "$W/setview.out" | head; bad "settings window view model"; }
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/chooser_test" tests/host/chooser_test.c || { echo "chooser test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/chooser_test" > "$W/chooser.out" 2>&1; rc=$?; grep -c '^  ok' "$W/chooser.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "picture chooser view model (footer layout, image filter, pick rules, label fitting, keys, start folder)" || { grep -E "FAIL|ERROR|runtime" "$W/chooser.out" | head; bad "picture chooser view model"; }
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/fsstat_test" tests/host/fsstat_test.c || { echo "fsstat test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/fsstat_test" > "$W/fsstat.out" 2>&1; rc=$?; grep -c '^  ok' "$W/fsstat.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "disk usage numbers (FsStat layout, validity, percent, bar width, warning levels, text)" || { grep -E "FAIL|ERROR|runtime" "$W/fsstat.out" | head; bad "disk usage numbers"; }
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/tzone_test" tests/host/tzone_test.c || { echo "tzone test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/tzone_test" > "$W/tzone.out" 2>&1; rc=$?; grep -c '^  ok' "$W/tzone.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "time zones (offset list, stepping, labels, clamping, UTC -> local with date roll-over, 40000-case property test)" || { grep -E "FAIL|ERROR|runtime" "$W/tzone.out" | head; bad "time zones"; }
ASAN_OPTIONS=detect_leaks=0 "$W/tzone_test" dump | grep '^DUMP' | python3 -c "
import sys,datetime
n=0;bad=0
for l in sys.stdin:
    _,t,off,d,tm=l.split(); n+=1
    exp=(datetime.datetime(1970,1,1)+datetime.timedelta(seconds=int(t)+int(off)*60)).strftime('%Y-%m-%d %H:%M:%S')
    if exp!=d+' '+tm: bad+=1
sys.exit(0 if n==3000 and bad==0 else 1)" && ok "time zone conversion equals Python's datetime for 3000 random times and offsets" || bad "time zone conversion differs from Python's datetime"
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -I include -o "$W/libclass_test" tests/host/libclass_test.c || { echo "libclass test build failed"; exit 1; }
"$W/libclass_test" > "$W/lc.out" 2>&1; rc=$?; grep -c '^  ok' "$W/lc.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "library classification (every extension of Pictures, Music, Videos, Documents, Archives, Code)" || { grep -E "FAIL|ERROR|runtime|missing|not in spec" "$W/lc.out" | head; bad "library classification"; }
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -I include -o "$W/fmsort_test" tests/host/fmsort_test.c || { echo "fmsort test build failed"; exit 1; }
"$W/fmsort_test" > "$W/fs.out" 2>&1; rc=$?; grep -c '^  ok' "$W/fs.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "listing sort (natural names, five keys, stable) and the search box (terms, wildcards)" || { grep -E "FAIL|ERROR|runtime" "$W/fs.out" | head; bad "listing sort and search"; }
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -I include -o "$W/libindex_test" tests/host/libindex_test.c || { echo "libindex test build failed"; exit 1; }
"$W/libindex_test" > "$W/li.out" 2>&1; rc=$?; grep -c '^  ok' "$W/li.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "library index (incremental walk, paging, caps, queries, when to rescan)" || { grep -E "FAIL|ERROR|runtime" "$W/li.out" | head; bad "library index"; }
# the desktop cannot run on the host, so check that every terminal hook is still wired into it
D=user/src/desktop.c
check "desktop: Ctrl keys in a focused terminal go to term_ctrl_key" "grep -aq 'term_ctrl_key(focused' $D"
check "desktop: a click inside a terminal starts a selection (term_mouse_down)" "grep -aq 'term_mouse_down(hit)' $D"
check "desktop: a drag follows the pointer every frame (term_mouse_follow)" "grep -aq '^        term_mouse_follow();' $D"
check "desktop: a paste is fed every frame (term_paste_pump)" "grep -aq '^        term_paste_pump();' $D"
check "desktop: both terminals tell the selection when they scroll" "grep -aq 'ts_scrolled(&tsel,1)' $D && grep -aq 'ts_scrolled(&p->sel,1)' $D"
check "desktop: both terminals draw the selection highlight" "grep -aq 'term_draw_sel(&tv,&tsel' $D && grep -aq 'term_draw_sel(&tv,&p->sel' $D"
check "desktop: the output queue is drained 32 messages per frame (so pasted echo is never dropped)" "grep -aq 'for(int got=0;got<32;got++)' $D"
check "shell: Ctrl+C / Ctrl+U handled, other control codes never stored" "grep -q 'Ctrl+C: abandon' user/src/shell.c && grep -q 'Ctrl+U: erase' user/src/shell.c"
check "desktop: right-click on text opens the text menu before the desktop menu" "grep -aq 'tmenu_open_for(th)' $D"
check "desktop: a click on the text menu runs the entry (tmenu_do) and swallows the click" "grep -aq 'tmenu_do(cid)' $D && grep -aq 'if(btn_down&&tmenu.open){' $D"
check "desktop: the text menu is drawn after the toast and the notification centre, so it is never hidden by them" "grep -aq 'draw_notif_popup();draw_notif_center();draw_lang_menu();draw_tmenu();' $D"
check "desktop: the text menu is drawn, hovered and validated every frame" "grep -aq 'draw_tmenu();' $D && grep -aq 'tmenu.hov=tmenu.open?cm_item_at' $D && grep -aq '^        tmenu_validate();' $D"
check "desktop: any key closes the text menu and Esc is used up" "grep -aq 'if(tmenu.open&&ch!=0){cm_close(&tmenu);if(ch==27)ch=0;}' $D"
check "desktop: right-click on a notification opens the notification menu, never the desktop menu" "grep -aq 'if(tmenu_open_notif())goto click_done;' $D"
check "desktop: the notification menu finds cards with the centre's own numbers" "grep -aq 'nl_row_at(NC_X,NC_Y,NC_W,NC_ROW_H,NC_MAX_VISIBLE,notif_count,notif_scroll,mouse_x,mouse_y)' $D"
check "desktop: the centre still draws cards at y+90+row*NC_ROW_H, inset 12, gap 8 (the numbers notiflist.h assumes)" "grep -aq 'int ry=y+90+row\*NC_ROW_H;' $D && grep -aq 'in_box(mouse_x,mouse_y,x+12,ry,NC_W-24,NC_ROW_H-8)' $D"
check "desktop: Clear All in the menu does exactly what the Clear button does" "[ \$(grep -ac 'notif_count=0;notif_scroll=0;' $D) -ge 2 ]"
check "desktop: Dismiss in the menu does what the card's X button does" "grep -aq 'else if(id==CM_DISMISS){notif_remove(idx);if(notif_scroll>0)notif_scroll--;}' $D && grep -aq 'notif_remove(idx2);if(notif_scroll>0)notif_scroll--;' $D"
check "desktop: a notification menu closes if the list changed or the centre / toast went away" "grep -aq 'notif_count!=tmenu.aux' $D"
check "desktop: Ctrl+Shift+H and the open panel get the keys before any window" "grep -aq 'if(cbp_handle_key((int)ch,key_shift,key_ctrl,youdo_open||menu_open))ch=0;' $D"
check "desktop: the history panel is modal: its click is used up and not passed on" "grep -aq 'if(g_cbp_open&&(btn_down||rbtn_down)){if(btn_down)cbp_click();else g_cbp_open=0;btn_down=0;rbtn_down=0;}' $D"
check "desktop: every new copy is recorded (cbh_watch every frame)" "grep -aq '^        cbh_watch();' $D"
check "desktop: the panel follows the pointer and the wheel" "grep -aq 'if(g_cbp_open)cbp_hover();' $D && grep -aq 'if(g_cbp_open){cbp_wheel(' $D"
check "desktop: the panel is drawn last, above the text menu" "grep -aq 'draw_tmenu();draw_cbpanel();' $D"
check "desktop: logout wipes the history and the system clipboard" "grep -aq 'auth_do_logout();cbh_wipe();' $D && grep -aq 'static void cbh_wipe(void){cbh_clear(&g_cbh);g_cbp_open=0;sys_clip_set(0,0,0);}' $D"
check "desktop: the three right-click menus (Notepad, terminal, dialog fields) open the panel and dim the entry while it is empty" "[ \$(grep -ac 'cm_set_enabled(&tmenu,CM_HISTORY,cbh_count(&g_cbh)>0);' $D) -eq 3 ] && grep -aq 'if(id==CM_HISTORY){cbp_open_panel(wi);return;}' $D && grep -aq 'else if(id==CM_HISTORY)cbp_open_panel(wi);' $D"
check "desktop: a pick becomes the clipboard first, then is pasted into the window it came from" "grep -aq 'sys_clip_set(t,(uint64_t)n,1);' $D && grep -aq 'npx_ctx_do(wi,CM_PASTE);pasted=1;' $D"
UF="-ffreestanding -fno-stack-protector -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -O2 -nostdlib -fno-pic -mcmodel=large"
check "kernel: scheduler.c and syscall.c compile" "gcc -fsyntax-only -ffreestanding -I include kernel/proc/scheduler.c && gcc -fsyntax-only -ffreestanding -I include kernel/arch/x86_64/syscall.c"
check "kernel: the syscall table has exactly SYSCALL_COUNT entries; TTYFG, READDIR3, FSSEQ, FSSTAT, UNLINKV, RTCSET and MODS point at their handlers" "python3 - <<'PY'
import re,sys
s=open('kernel/arch/x86_64/syscall.c').read(); h=open('include/kernel/syscall.h').read()
i=s.index('static syscall_fn_t syscall_table[SYSCALL_COUNT] = {'); j=s.index('};',i)
e=[x.strip() for x in s[i:j].split('{',1)[1].split(',') if x.strip()]
c=int(re.search(r'#define SYSCALL_COUNT\\s+(\\d+)',h).group(1)); n=int(re.search(r'#define SYS_TTYFG\\s+(\\d+)',h).group(1))
w=int(re.search(r'#define SYS_WAIT_NONBLOCK\\s+(\\d+)',h).group(1))
r3=int(re.search(r'#define SYS_READDIR3\\s+(\\d+)',h).group(1)); fq=int(re.search(r'#define SYS_FSSEQ\\s+(\\d+)',h).group(1)); fs=int(re.search(r'#define SYS_FSSTAT\\s+(\\d+)',h).group(1)); uv=int(re.search(r'#define SYS_UNLINKV\\s+(\\d+)',h).group(1))
sys.exit(0 if len(e)==c and e[n]=='sys_ttyfg' and e[w]=='sys_wait_nonblock' and e[r3]=='sys_readdir3' and e[fq]=='sys_fsseq' and e[fs]=='sys_fsstat' and r3==n+1 and e[uv]=='sys_unlinkv' and fq==c-5 and fs==c-4 and uv==c-3 and e[c-2]=='sys_rtcset' and e[c-1]=='sys_mods' and c==68 else 1)
PY"
check "user library and kernel agree on the SYS_TTYFG number" "[ \"\$(grep -o '#define SYS_TTYFG *[0-9]*' include/kernel/syscall.h | grep -o '[0-9]*\$')\" = \"\$(grep -o '#define SYS_TTYFG *[0-9]*' user/lib/syscall.h | grep -o '[0-9]*\$')\" ]"
check "user library and kernel agree on the SYS_READDIR3, SYS_FSSEQ, SYS_FSSTAT and SYS_UNLINKV numbers" "[ \"\$(grep -o '#define SYS_FSSTAT *[0-9]*' include/kernel/syscall.h | grep -o '[0-9]*\$')\" = \"\$(grep -o '#define SYS_FSSTAT *[0-9]*' user/lib/syscall.h | grep -o '[0-9]*\$')\" ] && [ \"\$(grep -o '#define SYS_READDIR3 *[0-9]*' include/kernel/syscall.h | grep -o '[0-9]*\$')\" = \"\$(grep -o '#define SYS_READDIR3 *[0-9]*' user/lib/syscall.h | grep -o '[0-9]*\$')\" ] && [ \"\$(grep -o '#define SYS_FSSEQ *[0-9]*' include/kernel/syscall.h | grep -o '[0-9]*\$')\" = \"\$(grep -o '#define SYS_FSSEQ *[0-9]*' user/lib/syscall.h | grep -o '[0-9]*\$')\" ] && [ \"\$(grep -o '#define SYS_UNLINKV *[0-9]*' include/kernel/syscall.h | grep -o '[0-9]*\$')\" = \"\$(grep -o '#define SYS_UNLINKV *[0-9]*' user/lib/syscall.h | grep -o '[0-9]*\$')\" ]"
check "kernel: a full transaction fits the journal (TX_MAX + 2 <= the journal's blocks)" "[ \$((\$(awk '/define TX_MAX/{print \$3}' kernel/fs/ycfs.c) + 2)) -le \$(awk '/^JOURNAL_BLOCKS/{print \$3}' tools/ycfs.py) ]"
check "kernel: SYS_UNLINKV parses its list with unlinkv_split and hands each run of /ycfs paths to ycfs_unlink_many" "[ \$(grep -c 'unlinkv_split(' kernel/arch/x86_64/syscall.c) -eq 1 ] && [ \$(grep -c 'ycfs_unlink_many(&list\[i\],j-i)' kernel/arch/x86_64/syscall.c) -eq 1 ]"
check "kernel: READDIR3 only serves /ycfs, bounds max and skip, and passes skip on" "grep -q '!path_is_ycfs(p)) return' kernel/arch/x86_64/syscall.c && grep -q 'max > 4096' kernel/arch/x86_64/syscall.c && grep -q 'skip > 1000000' kernel/arch/x86_64/syscall.c && grep -q 'ycfs_list_dir3(p, (void\*)buf, (int)max, (int)skip)' kernel/arch/x86_64/syscall.c"
check "kernel: every change goes through write_inode, which moves the change counter" "grep -A2 'static int write_inode' kernel/fs/ycfs.c | grep -q 'fs_change_seq++'"
check "kernel: a new file gets created AND modified time, a write and a truncate set the modified time" "grep -q 'ni.ctime = fs_now();' kernel/fs/ycfs.c && grep -q 'ni.mtime = ni.ctime;' kernel/fs/ycfs.c && [ \$(grep -c 'inode.mtime = now' kernel/fs/ycfs.c) -eq 2 ]"
check "kernel: the extended listing entry is exactly 64 bytes and the inode stays 128" "grep -q 'sizeof(FsEnt) == 64' include/kernel/fsent.h && grep -q 'sizeof(ycfs_inode_t) == 128' include/kernel/ycfs.h"
check "tools/ycfs.py carries the created time in the inode (offset 94, after dindirect)" "grep -q 'INODE_FMT = \"<IQII12IIQIIHIQ\"' tools/ycfs.py && python3 -c \"import struct;assert struct.calcsize('<IQII12IIQIIHIQ')==102\""
check "desktop: the file list formats sizes with the tested formatter (20 MB no longer shows as a few KB)" "grep -aq 'fmz_entry_size(e->size,0,sz)' $D && grep -aq 'fm_fsz_column(full,sz' $D && ! grep -aq 'static void fmt_size' $D"
check "desktop: a click in a File Manager window goes to fm_click" "grep -aq 'if(w->id==WIN_FILES&&!w->minimized){fm_click(hit);goto click_done;}' $D"
check "desktop: right-click, keys, Ctrl keys and the wheel reach the File Manager" "grep -aq 'fm_rclick(fmi);' $D && grep -aq 'fm_key(focused,(int)ch,key_shift,1)' $D && grep -aq 'fm_key(focused,typed\[k\],key_shift,0)' $D && grep -aq 'fm_wheel(top,(int)wdelta)' $D"
check "desktop: every frame drives the library index and the pointer / drag state" "grep -aq 'fm_index_frame();' $D && grep -aq 'fm_frame_input();' $D"
check "desktop: file operations take their paths from fm_entry_full / fm_entry_sibling (so they work on library and search results)" "[ \$(grep -ac 'fm_entry_full(fm_selected' $D) -ge 4 ] && [ \$(grep -ac 'fm_entry_sibling(fm_selected,fm_dlg_buf,np,' $D) -eq 1 ] && ! grep -aq 'fm_build_path(op,sizeof(op),fm_path' $D && ! grep -aq 'fm_build_path(dpath,sizeof(dpath),fm_path,fm_entries' $D"
check "desktop: the File Manager window opens 900x580 with a 600x360 minimum and a fresh view state" "grep -aq 'open_files_ex(CH_F_NONE,\"File Manager\",900,580,0)' $D && grep -aq 'wm_new(WIN_FILES,ox,oy,ww,wh,title' $D && grep -aq 'wins\[i\].min_w=600;wins\[i\].min_h=360;' $D && grep -aq 'zero_bytes(&fmv_states\[i\]' $D"
check "desktop: the context menu is drawn from the tested menu model, over everything else in the window" "grep -aq 'fm_menu_build(mi,result,sel)' $D && grep -aq 'int n=fmv_menu_build_ex(mi,result,sel>=0,fm_has_clip,img)' $D && grep -aq 'fmv_menu_place(fm_ctx_x,fm_ctx_y,FMV_MENU_W' $D"
check "desktop: the diagnostic commands fsseq / lsl / lib run before the built-in command chain" "grep -aq 'if(tcmd_fs(cmd))return;' $D && grep -aq 'tc_word(cmd,\"lib\")' $D && grep -aq 'sys_readdir3(path,ents,64,0)' $D && grep -aq 'li_run(&g_li,li_sys_list,0,100000)' $D"
check "kernel: a program's stdout AND stdin use its terminal owner's queues" "[ \$(grep -c 'term_queue_name(tty_owner(process_current()->pid, process_current()->tty_pid)' kernel/arch/x86_64/syscall.c) -eq 2 ]"
check "kernel: spawn mode 2 attaches the child to the caller's terminal" "grep -q 'if (a3 == 2)' kernel/arch/x86_64/syscall.c && grep -q 'child->tty_pid = tty_owner(me->pid, me->tty_pid)' kernel/arch/x86_64/syscall.c"
check "kernel: killing a terminal's owner kills the programs attached to it (both kill paths)" "[ \$(grep -c 'kill_tty_attached(pid);' kernel/proc/scheduler.c) -eq 2 ]"
check "kernel: waiting for a crashed child returns 2 (read before the process is freed)" "grep -A3 'int was_crashed = p->crashed;' kernel/arch/x86_64/syscall.c | grep -q 'return was_crashed ? 2 : 0;'"
check "shell: the run command waits for the job and keeps exec as it was" "grep -q 'cmd_run(line + 4)' user/src/shell.c && grep -q 'sys_spawn_tty' user/src/shell.c && grep -q 'int64_t r = sys_exec(line + 5);' user/src/shell.c"
check "desktop: Ctrl+C in a process terminal stops the foreground job and sends no byte" "grep -aq 'int64_t fg=sys_tty_fg((int64_t)p->pid);' user/src/desktop.c && grep -aq 'if(fg>0){sys_kill(fg);pterm_append(wi,\"^C\\\\n\",3);return;}' user/src/desktop.c"
check "build: the Makefile and rebuild.sh list exactly the same programs (ticker included)" "[ \"\$(sed -n 's/^PROGS *= *//p' user/Makefile | tr ' ' '\\n' | grep . | sort | tr '\\n' ' ')\" = \"\$(sed -n 's/^PROGS=\"\\(.*\\)\"/\\1/p' rebuild.sh | tr ' ' '\\n' | grep . | sort | tr '\\n' ' ')\" ] && grep -q ticker user/Makefile"
check "userspace: shell and ticker compile with the user flags and need no libc symbols" "( cd user/src && gcc \$UF -c shell.c -o \$W/sh.o && gcc \$UF -c ticker.c -o \$W/tk.o && [ -z \"\$(nm -u \$W/sh.o)\" ] && [ -z \"\$(nm -u \$W/tk.o)\" ] )"
check "desktop: the menu's terminal Copy is the same code as Ctrl+Shift+C" "grep -aq 'if(act==TS_KEY_COPY){term_copy(wi);return;}' $D && grep -aq 'if(id==CM_COPY)term_copy(wi);' $D"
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

echo "== kernel link sanity (every referenced symbol is defined somewhere)"
bash "$ROOT/tests/host/link_check.sh" > "$W/link.out" 2>&1 && ok "$(tail -1 "$W/link.out")" || { cat "$W/link.out"; bad "kernel link check"; }

echo "== ycfs.py: migrate a v1 image (the old 16MB layout), keeping files and the FAT16 area"
cd "$W"; head -c 1048576 /dev/urandom > fat.bin; truncate -s 64M disk.img; dd if=fat.bin of=disk.img conv=notrunc 2>/dev/null
head -c 67108864 disk.img | sha256sum > fat.sha
# build a genuine v1 image with a tiny inline copy of the old format writer
python3 - << 'PYEOF'
import struct
B=4096; S=131072*512
f=open("disk.img","r+b"); f.truncate(S+16*1024*1024)
def blk(n,d): f.seek(S+n*B); f.write(d.ljust(B,b"\0"))
sb=struct.pack("<15I",0x59434653,1,B,4096,1024,4096-164,1024-3,1,2,3,32,163-0,1,35,128)
# layout: sb0, ibm1, bbm2, itable 3..34, journal 35..162, data 163..
sb=struct.pack("<15I",0x59434653,1,B,4096,1024,4096-165,1024-3,1,2,3,32,163,1,35,128)
blk(0,sb); blk(1,bytes([0b111])); 
bm=bytearray(B)
for i in range(165): bm[i>>3]|=1<<(i&7)
blk(2,bytes(bm))
def inode(mode,size,used,direct,uid=0,gid=0,perm=0o644):
    return struct.pack("<IQII12IIQIIH",mode,size,1,used,*(direct+[0]*(12-len(direct))),0,0,uid,gid,perm).ljust(128,b"\0")
hello=b"hello v1\n"
ents=struct.pack("<IHBB56s",2,64,5,1,b"a.txt".ljust(56,b"\0"))+struct.pack("<IHBB56s",3,64,8,1,b"auth.dat".ljust(56,b"\0"))
blk(3,b"\0"*128+inode(2,len(ents),1,[163])+inode(1,len(hello),1,[164])+inode(1,11,1,[165],uid=1,gid=1,perm=0o600))
blk(163,ents); blk(164,hello); blk(165,b"user1:hash\n")
bm=bytearray(bm)
for i in (165,): bm[i>>3]|=1<<(i&7)
blk(2,bytes(bm)); blk(1,bytes([0b1111]))
sb=struct.pack("<15I",0x59434653,1,B,4096,1024,4096-166,1024-4,1,2,3,32,163,1,35,128); blk(0,sb)
PYEOF
$Y fsck disk.img | tail -1 | grep -q OK && ok "hand-built v1 image passes fsck" || bad "v1 fsck"
$Y migrate disk.img --size 2G > mig.out 2>&1 && ok "migrate v1 -> v2 (2G)" || { cat mig.out; bad "migrate"; }
$Y get disk.img /auth.dat auth.out >/dev/null 2>&1 && [ "$(cat auth.out)" = "user1:hash" ] && ok "account file content survived" || bad "account file content"
$Y ls disk.img | grep auth.dat | grep -q -- "-rw-------    1    1" && ok "owner uid/gid and 0600 survived" || bad "ownership"
head -c 67108864 disk.img | sha256sum | cmp -s - fat.sha && ok "FAT16 area byte-identical" || bad "FAT16 area changed"

echo "== file-size boundaries (direct / indirect / double-indirect), tool <-> real kernel code"
mkdir -p src out
for n in 0 1 4095 4096 4097 49152 49153 4243455 4243456 4243457 8486912 20971521; do head -c $n /dev/urandom > src/f_$n.bin; done
for f in src/*.bin; do $Y put disk.img "$f" /$(basename "$f") >/dev/null; done
$Y fsck disk.img | tail -1 | grep -q OK && ok "fsck after tool wrote all sizes" || bad "fsck after puts"
for f in src/*.bin; do b=$(basename "$f"); "$W/kh" disk.img read "$b" out/k_$b >/dev/null 2>&1 && cmp -s "$f" out/k_$b && ok "kernel reads tool-written $b" || bad "kernel reads $b"; done
for f in src/*.bin; do b=$(basename "$f"); $Y rm disk.img /$b; done
for f in src/*.bin; do b=$(basename "$f" .bin); "$W/kh" disk.img write $b.k "$f" >/dev/null 2>&1 || bad "kernel write $b"; done
$Y fsck disk.img | tail -1 | grep -q OK && ok "fsck after KERNEL wrote all sizes" || bad "fsck after kernel writes"
for f in src/*.bin; do b=$(basename "$f" .bin); $Y get disk.img /$b.k out/p_$b >/dev/null 2>&1 && cmp -s "$f" out/p_$b && ok "tool reads kernel-written $b" || bad "tool reads $b"; done
for f in src/*.bin; do b=$(basename "$f" .bin); "$W/kh" disk.img unlink $b.k >/dev/null 2>&1 || bad "kernel unlink $b"; done
$Y fsck disk.img | tail -1 | grep -q OK && ok "fsck after kernel unlinks (no leaks, counters exact)" || bad "fsck after unlinks"
"$W/kh" disk.img journaltest 2>&1 | grep -q PASS && ok "journal self-test" || bad "journal self-test"
"$W/kh" disk.img fstest > fst.out 2>&1; grep -q "fstest: PASS" fst.out && ok "kernel: time stamps, change counter and extended listing ($(grep -c '^PASS' fst.out) checks)" || { grep FAIL fst.out | head; bad "kernel time stamps / change counter / extended listing"; }
$Y fsck disk.img | tail -1 | grep -q OK && ok "fsck after the time-stamp test (new inode field is clean)" || bad "fsck after time-stamp test"
truncate -s 64M fss.img; $Y mkfs fss.img --size 1G --yes >/dev/null 2>&1
"$W/kh" fss.img fsstat > fss.out 2>&1; grep -q "fsstat: PASS" fss.out && ok "kernel: how-full numbers (SYS_FSSTAT) follow creates, writes and deletes, and stay sane while a write is running ($(grep -c '^PASS' fss.out) checks)" || { grep FAIL fss.out | head; bad "kernel how-full numbers"; }
FSS=$(grep '^FSSTAT' fss.out); INFO=$($Y info fss.img)
[ "$(echo "$FSS" | sed 's/^FSSTAT total=\([0-9]*\) .*/\1/')" = "$(echo "$INFO" | sed -n 's/.*(\([0-9]*\) blocks of 4096.*/\1/p')" ] && [ "$(echo "$FSS" | sed 's/.* free=\([0-9]*\) .*/\1/')" = "$(echo "$INFO" | sed -n 's/^ *free .*(\([0-9]*\) blocks).*/\1/p')" ] && [ "$(echo "$FSS" | sed 's/.*itotal=\([0-9]*\) .*/\1/') $(echo "$FSS" | sed 's/.*ifree=//')" = "$(echo "$INFO" | sed -n 's/^ *inodes *\([0-9]*\) total, \([0-9]*\) free.*/\1 \2/p')" ] && ok "kernel numbers equal what tools/ycfs.py reads from the disk (blocks total / free, inodes total / free)" || bad "kernel numbers differ from tools/ycfs.py info ($FSS)"
$Y fsck fss.img | tail -1 | grep -q OK && ok "fsck after the how-full test" || bad "fsck after how-full test"
rm -f fss.img
$Y put disk.img src/f_1.bin /stamped.bin >/dev/null; "$W/kh" disk.img list3 /ycfs 2>/dev/null | awk '$1=="stamped.bin"{ if ($2==1 && $3>1700000000 && $3==$4 && $5==0) ok=1 } END{exit ok?0:1}' && ok "extended listing shows what tools/ycfs.py wrote (size, modified = created, 1 byte)" || bad "extended listing of a tool-written file"
$Y rm disk.img /stamped.bin
echo "== crash safety: power cut at every disk write, then boot (the kernel's own recovery) and fsck"
python3 "$ROOT/tests/host/crash_recovery_test.py" "$W/kh" "$W/crashwork" > "$W/crash.out" 2>&1; rc=$?
grep -c '^  ok' "$W/crash.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "crash safety: $(grep -h 'power cut at' "$W/crash.out" | sed 's/.*power cut at each of \([0-9]*\) disk writes.*/\1/' | paste -sd+ | bc) power-cut points over writes, deletes, copies, renames; boot-time recovery leaves fsck clean every time" || { grep -E "FAIL|point" "$W/crash.out" | head -8; bad "crash safety / boot-time recovery"; }
gcc -g -w -fsanitize=address,undefined -DREC_WIN=32768u -I "$ROOT/include" -o "$W/kh_win" "$ROOT/tests/host/ycfs_kernel_harness.c" "$ROOT/kernel/fs/ycfs.c" || { echo "windowed harness build failed"; exit 1; }
QUICK=1 python3 "$ROOT/tests/host/crash_recovery_test.py" "$W/kh_win" "$W/crashwork_w" > "$W/crashw.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "crash safety again with tiny recovery windows (8 passes over the disk: the many-windows path)" || { grep -E "FAIL|point" "$W/crashw.out" | head -6; bad "crash safety with tiny recovery windows"; }
echo "== batched delete (ycfs_unlink_many / SYS_UNLINKV): the same disk as deleting one by one, with far fewer disk writes"
timeout 200 python3 "$ROOT/tests/host/unlink_many_test.py" "$W/kh" "$W/unlinkwork" > "$W/unlink.out" 2>&1; rc=$?
grep -c '^  ok' "$W/unlink.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "batched delete: byte-for-byte the disk of one-by-one deletes with a fraction of the writes; stops at a missing / non-empty / duplicate path; 32-path cap; empty list; large folders; fsck clean; clean reboot ($(grep -c '^  ok' "$W/unlink.out") checks)" || { grep -E "FAIL" "$W/unlink.out" | head -6; bad "batched delete"; }
gcc -g -w -fsanitize=address,undefined -I "$ROOT/include" -o "$W/unlinkv_test" "$ROOT/tests/host/unlinkv_test.c" && "$W/unlinkv_test" > "$W/unlinkv.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "SYS_UNLINKV argument format (unlinkv.h): split / pack, every malformed list refused ($(grep -c '^  ok' "$W/unlinkv.out") checks)" || { grep FAIL "$W/unlinkv.out" | head; bad "unlinkv.h"; }
check "kernel: shutdown and reboot mark the disk clean as their last disk write (syscalls and the console)" "[ \$(grep -c 'ycfs_shutdown_prepare();' \$ROOT/kernel/arch/x86_64/syscall.c) -eq 2 ] && [ \$(grep -c 'ycfs_shutdown_prepare();' \$ROOT/kernel/arch/x86_64/kernel_main.c) -eq 2 ] && grep -B2 'ycfs_shutdown_prepare' \$ROOT/kernel/arch/x86_64/kernel_main.c | grep -q 'before the cli'"
check "kernel: mounting runs the recovery when the disk is not clean, then marks it in use" "grep -q 'if (sb.state != YCFS_STATE_CLEAN) ycfs_recover();' \$ROOT/kernel/fs/ycfs.c && grep -q 'sb.state = YCFS_STATE_MOUNTED;' \$ROOT/kernel/fs/ycfs.c"
gcc -g -O0 -Wall -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=undefined -I "$ROOT/include" -I "$ROOT" -o "$W/pmm_test" "$ROOT/tests/host/pmm_test.c" || { echo "pmm test build failed"; exit 1; }
"$W/pmm_test" > "$W/pmm.out" 2>&1; rc=$?; grep -c '^  ok' "$W/pmm.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "physical memory manager: the reservation covers the kernel image, GRUB's info block and boot modules, measured not assumed ($(grep -c '^  ok' "$W/pmm.out") checks)" || { grep FAIL "$W/pmm.out" | head; bad "physical memory manager"; }
check "kernel: pmm_init measures the kernel image (_kernel_end), the bitmap is in .bss, no fixed 5 MB / 6 MB left in the allocator" "grep -q 'pmm_init_ex(mb2_info_addr, (uint64_t)_kernel_end)' \$ROOT/kernel/mm/pmm.c && grep -q 'static uint8_t   bitmap_store' \$ROOT/kernel/mm/pmm.c && ! grep -q 'BITMAP_ADDR' \$ROOT/kernel/mm/pmm.c && ! grep -q 'ADDR_TO_PFN(0x600000)' \$ROOT/kernel/mm/pmm.c"
check "kernel: the boot log prints the memory layout and warns when there is no framebuffer" "grep -q 'reserved up to' \$ROOT/kernel/arch/x86_64/kernel_main.c && grep -q 'the bootloader gave none' \$ROOT/kernel/arch/x86_64/kernel_main.c && grep -q 'fb_found = 1;' \$ROOT/kernel/arch/x86_64/kernel_main.c"
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I "$ROOT/include" -o "$W/hangdump_test" "$ROOT/tests/host/hangdump_test.c" || { echo "hangdump test build failed"; exit 1; }
timeout 60 "$W/hangdump_test" > "$W/hd.out" 2>&1; rc=$?; grep -c '^  ok' "$W/hd.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "freeze detective: when it speaks (2 s, reminders, recovery) and what it says (deadlock, starvation, busy loop, lost wake-up), never overflows ($(grep -c '^  ok' "$W/hd.out") checks)" || { grep FAIL "$W/hd.out" | head; bad "freeze detective"; }
check "kernel: the timer tick runs the freeze detective and SYS_TICKS marks the desktop's progress" "grep -q 'if ((total_ticks % HD_CHECK_EVERY) == 0) hang_watch();' \$ROOT/kernel/proc/scheduler.c && grep -q 'sched_note_progress();' \$ROOT/kernel/arch/x86_64/syscall.c && grep -q 'void sched_note_progress(void)' \$ROOT/kernel/proc/scheduler.c"
check "kernel: last_progress is the LAST field of process_t (nothing the context switch uses moves)" "python3 -c \"import re,sys; t=open('\$ROOT/include/kernel/process.h').read(); i=t.index('} process_t;'); body=t[t.rindex('typedef struct process',0,i):i]; f=[l for l in body.split(chr(10)) if ';' in l and not l.strip().startswith(('/*','*'))]; sys.exit(0 if 'last_progress' in f[-1] and 'next;' in f[-2] else 1)\""
check "kernel: the storage lock and the descriptor table can be inspected for the report" "grep -q 'void storage_lock_info' \$ROOT/kernel/proc/sync.c && grep -q 'int vfs_open_count' \$ROOT/kernel/fs/vfs.c"
check "desktop: the settings, including the saved unit choice, are loaded once at start-up (cfg_load, then the splash step; no separate units loader)" "python3 -c \"t=open('\$ROOT/user/src/desktop.c','rb').read().decode('latin-1'); import sys; sys.exit(0 if '    cfg_load();\\n    draw_loading_splash(200);\\n' in t else 1)\""
check "kernel: the boot screen prints what the recovery did (not just that it ran)" "grep -q 'say what was found, right here on the boot screen' \$ROOT/kernel/fs/ycfs.c && grep -q 'char rb\\[320\\];' \$ROOT/kernel/fs/ycfs.c && grep -q 'char rb\\[320\\];' \$ROOT/kernel/arch/x86_64/kernel_main.c"
check "desktop: the syslog command reads the whole log and shows its real tail (the old one showed lines 11-20 only)" "grep -aq 'tc_word(cmd,\"syslog\")){tc_syslog(tc_arg(cmd));return 1;}' \$ROOT/user/src/desktop.c && ! grep -aq 'int start=lc>10?lc-10:0;' \$ROOT/user/src/desktop.c && grep -aq 'else if(msll){tc_syslog(\"\");}' \$ROOT/user/src/desktop.c"
check "kernel: the boot log gets a line when a recovery repaired something" "grep -q 'ycfs_recovery_summary(rb' \$ROOT/kernel/arch/x86_64/kernel_main.c"
check "kernel and tools agree on the new superblock fields (state, mount_count, recovered_blocks at offset 76)" "grep -q 'uint32_t state;' \$ROOT/include/kernel/ycfs.h && grep -q 'uint8_t  reserved\\[4096 - 76 - 12\\]' \$ROOT/include/kernel/ycfs.h && grep -q '\"state\", \"mount_count\", \"recovered_blocks\"' \$ROOT/tools/ycfs.py && python3 -c \"import struct,sys; sys.path.insert(0,'\$ROOT/tools'); import ycfs; assert struct.calcsize(ycfs.SB_FMT)==76+12\""

echo "== read batching: contiguous blocks need few disk commands; interleaved (fragmented) files still read exactly"
head -c 20971520 /dev/urandom > src/rb20.bin
"$W/kh" disk.img write rb20 src/rb20.bin >/dev/null 2>&1 || bad "write 20MB for read-count test"
RC=$("$W/kh" disk.img readcount rb20 2>/dev/null | grep -o "in [0-9]* read" | grep -o "[0-9]*")
[ -n "$RC" ] && [ "$RC" -lt 400 ] && ok "20MB contiguous file read with $RC disk commands (4KB-per-command would need 5120+)" || bad "read batching: $RC commands"
"$W/kh" disk.img read rb20 out/rb20.out >/dev/null 2>&1 && cmp -s src/rb20.bin out/rb20.out && ok "batched read returns the exact 20MB" || bad "batched read content"
FR=$("$W/kh" disk.img frag 2>&1 | tee frag.out | grep -o "[0-9]* read commands" | grep -o "^[0-9]*")
grep -q "frag: PASS" frag.out && ok "interleaved files read back exactly (incl. an unaligned range across gaps)" || bad "fragmented read content"
[ -n "$FR" ] && [ "$FR" -gt 150 ] && ok "the test files really were fragmented ($FR read commands for 400 blocks)" || bad "fragmentation test is vacuous ($FR read commands)"
$Y fsck disk.img | tail -1 | grep -q OK && ok "fsck after the read-batching runs" || bad "fsck after read batching"

echo "== 1 TB image: metadata, and the kernel allocating past the 128GB LBA28 limit"
truncate -s 64M big.img; $Y mkfs big.img --size 1T --yes >/dev/null && ok "mkfs 1TB" || bad "mkfs 1TB"
$Y fsck big.img | tail -1 | grep -q OK && ok "fsck 1TB (empty)" || bad "fsck 1TB"
python3 - "$ROOT" << 'PYEOF'
import sys; sys.path.insert(0, sys.argv[1] + "/tools")
import ycfs
img = ycfs.Image("big.img", write=True); img.sb["block_hint"] = (600 * 2**30) // 4096; img.sb_dirty = True; img.close()
PYEOF
head -c 5000001 /dev/urandom > hi.bin
"$W/kh" big.img write hi.k hi.bin > hi.log 2>&1; lba=$(grep -o 'highest LBA [0-9]*' hi.log | grep -o '[0-9]*$')
[ "${lba:-0}" -gt 268435456 ] && ok "kernel wrote beyond sector 2^28 (highest LBA $lba)" || bad "did not reach high LBA"
$Y get big.img /hi.k hi.out >/dev/null 2>&1 && cmp -s hi.bin hi.out && ok "tool reads file stored at ~600GB" || bad "high-LBA readback"
"$W/kh" big.img read hi.k hi.k.out >/dev/null 2>&1 && cmp -s hi.bin hi.k.out && ok "kernel re-reads file stored at ~600GB" || bad "kernel high-LBA readback"
$Y fsck big.img | tail -1 | grep -q OK && ok "fsck 1TB after kernel write" || bad "fsck 1TB after write"

echo "== kernel file semantics: shrinking overwrite, chunked writes, folder safety (one continuous mount)"
cd "$W"; truncate -s 64M ops.img; $Y mkfs ops.img --size 2G --yes >/dev/null
head -c 20000000 /dev/urandom > huge.bin; head -c 3000000 /dev/urandom > mid.bin; head -c 30000 /dev/urandom > small.bin
head -c 5 /dev/urandom > tiny.bin; printf '%0200d' 0 | tr 0 A > long.txt; printf short > short.txt
cat > ops.txt << 'OPS'
save /n.txt long.txt
save /n.txt short.txt
size /n.txt 5
read /n.txt back.txt
save /h.bin huge.bin
save /h.bin small.bin
size /h.bin 30000
read /h.bin hback.bin
save /m.bin mid.bin
save /m.bin tiny.bin
size /m.bin 5
chunkfile /c.bin huge.bin 65536
size /c.bin 20000000
chunkfile /c.bin small.bin 4096
size /c.bin 30000
chunkfile /odd.bin huge.bin 4093
chunkfile /empty.bin short.txt 0
mkdir /d1
save /d1/a.txt short.txt
unlink_must_fail /d1
mkdir /d2
rename_must_fail /d1 /d1/inside
rename_must_fail /d1 /d1
rename /d1 /d2/d1
read /d2/d1/a.txt moved.txt
unlink /d2/d1/a.txt
unlink /d2/d1
unlink /d2
OPS
"$W/kh" ops.img script ops.txt > ops.out 2>&1; grep -q "errors=0" ops.out && ok "kernel operations script (no failures)" || { cat ops.out; bad "kernel operations script"; }
head -c 5 short.txt | cmp -s - back.txt && ok "overwriting a longer file with 5 bytes leaves exactly 5 bytes" || bad "shrink-overwrite content"
head -c 30000 small.bin | cmp -s - <(head -c 30000 hback.bin) && ok "20MB file overwritten by 30KB: content exact" || bad "20MB->30KB content"
cmp -s short.txt moved.txt && ok "moved folder's file intact" || bad "moved folder content"
$Y get ops.img /odd.bin odd.out >/dev/null 2>&1; cmp -s huge.bin odd.out && ok "20MB written in odd 4093-byte chunks: byte-identical" || bad "chunked 20MB"
$Y fsck ops.img | tail -1 | grep -q OK && ok "fsck after all of it (no leaks, no orphans)" || bad "fsck after operations"

echo "== write efficiency (every disk command costs a drive-cache flush, so fewer commands = faster copies)"
truncate -s 64M perf.img; $Y mkfs perf.img --size 1G --yes >/dev/null
printf 'chunkfile /big.bin huge.bin 65536\n' > perf1.txt
w=$("$W/kh" perf.img script perf1.txt 2>&1 | grep -o '[0-9]* writes' | grep -o '^[0-9]*')
[ "${w:-999999}" -lt 2500 ] && ok "20MB copy in 64KB chunks: $w write commands (was 20003 before batching)" || bad "20MB copy used ${w:-?} write commands (limit 2500)"
printf 'chunkfile /big1m.bin huge.bin 1048576\n' > perf3.txt
w=$("$W/kh" perf.img script perf3.txt 2>&1 | grep -o '[0-9]* writes' | grep -o '^[0-9]*')
[ "${w:-999999}" -lt 400 ] && ok "20MB copy in 1MB chunks: $w write commands (8KB chunks cost 12231)" || bad "20MB in 1MB chunks used ${w:-?} write commands (limit 400)"
for i in 1 2 3 4 5 6 7 8 9 10; do echo "chunkfile /s$i.bin tiny.bin 65536"; done > perf2.txt
w=$("$W/kh" perf.img script perf2.txt 2>&1 | grep -o '[0-9]* writes' | grep -o '^[0-9]*')
[ "${w:-999999}" -lt 400 ] && ok "10 small files: $w write commands (was 438)" || bad "10 small files used ${w:-?} write commands (limit 400)"
$Y fsck perf.img | tail -1 | grep -q OK && ok "fsck after the efficiency runs" || bad "fsck after efficiency runs"

echo "== file manager copy / move / delete (user/src/fs_tree.h on the real kernel filesystem)"
gcc -g -w -fsanitize=address,undefined -I "$ROOT/include" -o "$W/ftt" "$ROOT/tests/host/fs_tree_test.c" "$ROOT/kernel/fs/ycfs.c" || { echo "fs_tree test build failed"; exit 1; }
T="python3 $ROOT/tests/host/tree_check.py"; F="$W/ftt"
truncate -s 64M ft.img; $Y mkfs ft.img --size 1G --yes >/dev/null; $T setup ft.img
check2(){ if eval "$2" >/dev/null 2>&1; then ok "$1"; else bad "$1"; fi; }
$F ft.img copy /ycfs/src /ycfs/dest/src 1 >/dev/null 2>&1;      check2 "copy folder tree (nested, empty file, 5MB file) is identical" "$T compare ft.img /src /dest/src"
$F ft.img copy /ycfs/huge.bin /ycfs/dest/huge.bin 0 >/dev/null 2>&1; check2 "copy 20MB file in chunks is identical" "$T compare ft.img /huge.bin /dest/huge.bin"
$F ft.img copy /ycfs/many /ycfs/dest/many 1 >/dev/null 2>&1;    check2 "copy 100-entry folder is identical" "$T compare ft.img /many /dest/many"
check2 "refuses copying a folder into itself" "! $F ft.img copy /ycfs/src /ycfs/src/inside 1"
check2 "...and leaves nothing behind" "$T absent ft.img /src/inside"
check2 "refuses a 300-entry folder instead of silently truncating" "! $F ft.img copy /ycfs/toomany /ycfs/dest/toomany 1"
check2 "...and leaves no half-copy" "$T absent ft.img /dest/toomany"
check2 "refuses a too-deeply-nested copy" "! $F ft.img copy /ycfs/deep1 /ycfs/dest/deep1 1"
check2 "...and leaves no half-copy" "$T absent ft.img /dest/deep1"
$F ft.img move /ycfs/dest/src /ycfs/src_moved >/dev/null 2>&1;  check2 "move (cut+paste) keeps a folder's contents" "$T compare ft.img /src /src_moved"
check2 "old location is gone after a move" "$T absent ft.img /dest/src"
check2 "refuses moving a folder into its own subfolder" "! $F ft.img move /ycfs/src_moved /ycfs/src_moved/d1/x"
check2 "refuses moving a folder onto itself" "! $F ft.img move /ycfs/src_moved /ycfs/src_moved"
check2 "...and the folder is still intact" "$T compare ft.img /src /src_moved"
$F ft.img remove /ycfs/src_moved 1 >/dev/null 2>&1;             check2 "delete non-empty folder tree" "$T absent ft.img /src_moved"
$F ft.img remove /ycfs/toomany 1 >/dev/null 2>&1;               check2 "delete folder with 300 entries" "$T absent ft.img /toomany"
$F ft.img remove /ycfs/deep1 1 >/dev/null 2>&1;                 check2 "delete 7-level-deep tree" "$T absent ft.img /deep1"
$F ft.img remove /ycfs/dest 1 >/dev/null 2>&1;                  check2 "delete tree holding copies of a 20MB file" "$T absent ft.img /dest"
$F ft.img remove /ycfs/many 1 >/dev/null 2>&1; $F ft.img remove /ycfs/huge.bin 0 >/dev/null 2>&1; $F ft.img remove /ycfs/src 1 >/dev/null 2>&1
$Y fsck ft.img | tail -1 | grep -q "OK" && ok "fsck after all copies/moves/deletes (nothing leaked)" || bad "fsck after file-manager operations"

echo "== non-blocking copy job (ft_job_*): bounded steps, progress, cancel, failure cleanup"
truncate -s 64M job.img; $Y mkfs job.img --size 1G --yes >/dev/null; $T setup job.img
jobout=$($F job.img job /ycfs/src /ycfs/dest/src 1 3 2>&1 | grep '^job')
echo "$jobout" | grep -q "job DONE" && ok "folder tree copied by the job engine" || bad "job folder tree: $jobout"
echo "$jobout" | grep -q "pct_regressed=0" && ok "progress never goes backwards" || bad "progress regressed"
check2 "job copy is identical to the source" "$T compare job.img /src /dest/src"
steps=$(echo "$jobout" | grep -o 'steps=[0-9]*' | grep -o '[0-9]*'); [ "${steps:-0}" -gt 10 ] && ok "work was split into $steps small steps (not one blocking call)" || bad "job ran in only ${steps:-?} steps"
jobout=$($F job.img job /ycfs/huge.bin /ycfs/dest/huge.bin 0 3 2>&1 | grep '^job')
mx=$(echo "$jobout" | grep -o 'max_bytes_per_step=[0-9]*' | grep -o '[0-9]*$'); [ "${mx:-999999999}" -le 1048576 ] && ok "no step moved more than 1MB (moved at most $mx)" || bad "a step moved $mx bytes"
check2 "20MB file copied by the job is identical" "$T compare job.img /huge.bin /dest/huge.bin"
$F job.img job /ycfs/src /ycfs/dest/cancelled 1 3 12 >/dev/null 2>&1; check2 "cancelled folder copy leaves nothing behind" "$T absent job.img /dest/cancelled"
$F job.img job /ycfs/huge.bin /ycfs/dest/h2.bin 0 3 6 >/dev/null 2>&1;     # chunks double each step, so a 20MB copy is over in ~20 steps: cancel early
 check2 "cancelled 20MB copy removes the partial file" "$T absent job.img /dest/h2.bin"
check2 "300-entry folder refused before anything is created" "! $F job.img job /ycfs/toomany /ycfs/dest/toomany 1 3"
check2 "...nothing created" "$T absent job.img /dest/toomany"
check2 "too-deep folder refused during the scan" "! $F job.img job /ycfs/deep1 /ycfs/dest/deep1 1 3"
check2 "...nothing created" "$T absent job.img /dest/deep1"
check2 "copying a folder into itself refused" "! $F job.img job /ycfs/src /ycfs/src/inside 1 3"
$F job.img job /ycfs/src/empty.bin /ycfs/dest/empty2.bin 0 3 >/dev/null 2>&1; check2 "empty file copies" "$T compare job.img /src/empty.bin /dest/empty2.bin"
$F job.img remove /ycfs/dest 1 >/dev/null 2>&1
$Y fsck job.img | tail -1 | grep -q OK && ok "fsck after every job scenario" || bad "fsck after jobs"
truncate -s 64M full.img; $Y mkfs full.img --size 80M --yes >/dev/null; head -c 9000000 /dev/urandom > nine.bin; $Y put full.img nine.bin /nine.bin >/dev/null
free0=$($Y info full.img | grep 'free  ')
check2 "copy larger than the free space fails" "! $F full.img job /ycfs/nine.bin /ycfs/nine_copy.bin 0 3"
check2 "...partial copy removed" "$T absent full.img /nine_copy.bin"
[ "$($Y info full.img | grep 'free  ')" = "$free0" ] && ok "...free space exactly restored" || bad "free space not restored after failed copy"
$Y fsck full.img | tail -1 | grep -q OK && ok "fsck after disk-full failure" || bad "fsck after disk-full"

echo "== background transfer worker (xfer_proto.h: desktop <-> copyd protocol, with the real worker logic and filesystem)"
truncate -s 64M wk.img; $Y mkfs wk.img --size 1G --yes >/dev/null; $T setup wk.img
wo=$($F wk.img wjob 0 /ycfs/src /ycfs/dest/src 1 2>&1 | grep '^wjob')
echo "$wo" | grep -q "wjob DONE" && ok "folder tree copied through the worker protocol" || bad "worker folder copy: $wo"
echo "$wo" | grep -q "regress=0" && ok "progress snapshots never go backwards" || bad "worker progress regressed"
echo "$wo" | grep -q "msgs=[1-9]" && ok "the desktop received progress snapshots ($(echo "$wo" | grep -o 'msgs=[0-9]*'))" || bad "no snapshots received"
check2 "worker copy is identical to the source" "$T compare wk.img /src /dest/src"
wo=$($F wk.img wjob 0 /ycfs/huge.bin /ycfs/dest/huge.bin 0 2>&1 | grep '^wjob')
echo "$wo" | grep -q "wjob DONE" && ok "20MB file copied through the worker" || bad "worker 20MB copy: $wo"
check2 "20MB worker copy is identical" "$T compare wk.img /huge.bin /dest/huge.bin"
wo=$($F wk.img wjob 0 /ycfs/src /ycfs/dest/slow 1 -1 1 2>&1 | grep '^wjob')
echo "$wo" | grep -q "wjob DONE" && ok "desktop that drains rarely (progress queue overflows): copy still completes" || bad "slow desktop: $wo"
check2 "...and the copy is identical" "$T compare wk.img /src /dest/slow"
wo=$($F wk.img wjob 0 /ycfs/huge.bin /ycfs/dest/h2.bin 0 3 2>&1 | grep '^wjob')
echo "$wo" | grep -q "wjob CANCELLED" && ok "cancel message stops a running 20MB copy" || bad "cancel: $wo"
check2 "...the worker removed the partial file itself" "$T absent wk.img /dest/h2.bin"
wo=$($F wk.img wjob 0 /ycfs/src /ycfs/dest/c2 1 4 2>&1 | grep '^wjob')
echo "$wo" | grep -q "wjob CANCELLED" && ok "cancel stops a folder copy" || bad "folder cancel: $wo"
check2 "...and nothing is left behind" "$T absent wk.img /dest/c2"
wo=$($F wk.img wjob 0 /ycfs/src /ycfs/dest/c3 1 0 2>&1 | grep '^wjob')
echo "$wo" | grep -q "wjob CANCELLED" && ok "cancel sent before the worker started" || bad "early cancel: $wo"
check2 "...nothing created" "$T absent wk.img /dest/c3"
wo=$($F wk.img wjob 0 /ycfs/toomany /ycfs/dest/toomany 1 2>&1 | grep '^wjob')
echo "$wo" | grep -q "wjob FAILED: .*too many" && ok "300-entry folder refused with the reason delivered to the desktop" || bad "refusal: $wo"
check2 "...and nothing was created" "$T absent wk.img /dest/toomany"
wo=$($F wk.img wjob 0 /ycfs/deep1 /ycfs/dest/deep1 1 2>&1 | grep '^wjob')
echo "$wo" | grep -q "wjob FAILED" && ok "too-deep folder refused through the worker" || bad "deep refusal: $wo"
wo=$($F wk.img wjob 0 /ycfs/src /ycfs/dest/pre 1 -1 0 1 2>&1 | grep '^wjob')
echo "$wo" | grep -q "wjob DONE" && ok "stale messages left from an earlier job are cleared, not mistaken for this one" || bad "stale messages: $wo"
check2 "...copy identical" "$T compare wk.img /src /dest/pre"
wo=$($F wk.img wjob 1 /ycfs/dest/pre "" 1 2>&1 | grep '^wjob')
echo "$wo" | grep -q "wjob DONE" && ok "folder deleted through the worker" || bad "worker delete: $wo"
check2 "...it is gone" "$T absent wk.img /dest/pre"
wo=$($F wk.img wjob 1 /ycfs/dest/slow "" 1 3 2>&1 | grep '^wjob')
echo "$wo" | grep -q "wjob CANCELLED" && ok "delete can be stopped part-way" || bad "delete cancel: $wo"
$F wk.img wjob 1 /ycfs/dest "" 1 >/dev/null 2>&1; check2 "...and the rest can then be deleted" "$T absent wk.img /dest"
$F wk.img wproto 2>&1 | grep -q "wproto OK" && ok "protocol: 219-char paths survive splitting; missing request reported; garbage ignored; full queue cannot lose the final report" || bad "protocol corner cases"
$Y fsck wk.img | tail -1 | grep -q OK && ok "fsck after every worker scenario" || bad "fsck after worker scenarios"

echo "== ycfs.py fsck --repair (orphans -> /lost+found, leaks, bad counters, unclean journal)"
python3 "$ROOT/tests/host/repair_test.py" > repair.out 2>&1; rc=$?
grep -E "^  (ok|FAIL)" repair.out | sed 's/^  ok  /  ok    /' | sed 's/^  FAIL  /  FAIL  /'
[ $rc -eq 0 ] || { fails=$((fails+1)); }

echo "== copy pacing adapts to disk speed (fake clock: 1ms vs 400ms per round trip; hitch limit 250ms)"
$Y mkdir job.img /dest >/dev/null 2>&1
fast=$(FAKE_STEP=1 $F job.img job /ycfs/huge.bin /ycfs/dest/fast.bin 0 3 2>&1 | grep '^job')
echo "$fast" | grep -q "job DONE" && ok "copy on a fast simulated disk" || bad "fast-disk copy: $fast"
cl=$(echo "$fast" | grep -o 'chunk_len=[0-9]*' | grep -o '[0-9]*$'); [ "${cl:-0}" -ge 1000000 ] && ok "fast disk: round trips grow to $cl bytes" || bad "fast disk chunk_len=$cl"
check2 "fast-disk copy is identical" "$T compare job.img /huge.bin /dest/fast.bin"
slow=$(FAKE_STEP=400 $F job.img job /ycfs/huge.bin /ycfs/dest/slow.bin 0 3 2>&1 | grep '^job')
echo "$slow" | grep -q "job DONE" && ok "copy on a very slow simulated disk" || bad "slow-disk copy: $slow"
cl=$(echo "$slow" | grep -o 'chunk_len=[0-9]*' | grep -o '[0-9]*$'); [ "${cl:-999999}" -le 16384 ] && ok "slow disk: round trips shrink to $cl bytes" || bad "slow disk chunk_len=$cl"
mx=$(echo "$slow" | grep -o 'max_bytes_per_step=[0-9]*' | grep -o '[0-9]*$'); [ "${mx:-999999}" -le 16384 ] && ok "slow disk: no step moved more than $mx bytes (UI stays responsive)" || bad "slow disk step moved $mx"
check2 "slow-disk copy is identical" "$T compare job.img /huge.bin /dest/slow.bin"
$F job.img remove /ycfs/dest 1 >/dev/null 2>&1

echo "== non-blocking delete job (ft_job_start_delete): progress, huge folders, cancel, no hang"
$Y mkdir job.img /dest >/dev/null 2>&1
$F job.img copy /ycfs/src /ycfs/dest/src 1 >/dev/null 2>&1; $F job.img copy /ycfs/huge.bin /ycfs/dest/huge.bin 0 >/dev/null 2>&1; $F job.img copy /ycfs/many /ycfs/dest/many 1 >/dev/null 2>&1
dj=$($F job.img jobdel /ycfs/dest 1 3 2>&1 | grep '^deljob')
echo "$dj" | grep -q "deljob DONE" && ok "folder tree (with a 20MB file and 100 entries) deleted by the job" || bad "delete job: $dj"
echo "$dj" | grep -q "pct_regressed=0" && ok "delete progress never goes backwards" || bad "delete progress regressed"
echo "$dj" | grep -q "known=1" && ok "item count known up front (real percentage)" || bad "delete total not known"
st=$(echo "$dj" | grep -o 'steps=[0-9]*' | grep -o '[0-9]*'); [ "${st:-0}" -gt 20 ] && ok "delete split into $st small steps" || bad "delete ran in ${st:-?} steps"
check2 "deleted tree is gone" "$T absent job.img /dest"
dj=$($F job.img jobdel /ycfs/toomany 1 3 2>&1 | grep '^deljob'); echo "$dj" | grep -q "deljob DONE" && ok "300-entry folder deleted (too big to count: indeterminate progress)" || bad "300-entry delete: $dj"
echo "$dj" | grep -q "known=0" && ok "...reported as not countable" || bad "300-entry delete claimed a known total"
check2 "...and it is gone" "$T absent job.img /toomany"
dj=$($F job.img jobdel /ycfs/deep1 1 3 2>&1 | grep '^deljob'); echo "$dj" | grep -q "deljob DONE" && ok "7-level-deep tree deleted" || bad "deep delete: $dj"

# ---- batched deletes: a run of files in a listing is ONE sys_unlink_many call (SYS_UNLINKV); folders and leftovers use sys_unlink ----
truncate -s 64M bd.img; $Y mkfs bd.img --size 1G --yes >/dev/null; $T setup bd.img
bo=$($F bd.img jobdel /ycfs/toomany 1 3 2>&1); echo "$bo" | grep -q "deljob DONE" && echo "$bo" | grep -qx "unlinks: single=1 batches=10 batched=300 max_batch=32" && ok "300 files are deleted in 10 batched calls of 32 (the folder itself on its own)" || bad "batched delete of 300 files: $bo"
bo=$($F bd.img jobdel /ycfs/many 1 3 2>&1); echo "$bo" | grep -q "deljob DONE.*items=101/101" && echo "$bo" | grep -qx "unlinks: single=1 batches=4 batched=100 max_batch=32" && ok "100 files: 4 batched calls + the folder, progress counted exactly (101 of 101 items)" || bad "batched delete of 100 files: $bo"
check2 "...and both folders are gone" "$T absent bd.img /toomany && $T absent bd.img /many"
$T flat bd.img /dt 100
bo=$(FT_DENY=a050 $F bd.img jobdel /ycfs/dt 1 3 2>&1); echo "$bo" | grep -q "deljob FAILED.*items=49/101.*cannot delete (no access?)" && ok "a refused file in the middle of a batch: the job stops after exactly the 49 files in front of it, with the exact reason" || bad "refused file: $bo"
check2 "...the 49 files in front of it were deleted" "$T absent bd.img /dt/a001 && $T absent bd.img /dt/a033 && $T absent bd.img /dt/a049"
check2 "...the refused file and everything after it are untouched" "$T exists bd.img /dt/a050 && $T exists bd.img /dt/a051 && $T exists bd.img /dt/a100"
bo=$(FT_NO_BATCH=1 $F bd.img jobdel /ycfs/dt 1 3 2>&1); echo "$bo" | grep -q "deljob DONE" && echo "$bo" | grep -qx "unlinks: single=52 batches=0 batched=0 max_batch=0" && ok "a kernel without the batched call (it answers -1): everything is deleted one by one" || bad "no-batch fallback: $bo"
check2 "...completely" "$T absent bd.img /dt"
$T mix bd.img /mix
bo=$($F bd.img jobdel /ycfs/mix 1 3 2>&1); echo "$bo" | grep -q "deljob DONE.*items=6/6" && echo "$bo" | grep -qx "unlinks: single=2 batches=2 batched=4 max_batch=2" && ok "two files, a folder, two files: two batches of exactly 2 around the folder, which is emptied and removed on its own" || bad "mixed folder: $bo"
check2 "...and everything is gone" "$T absent bd.img /mix"
$T flat bd.img /nm 40
bo=$(PRINT_NAMES=1 $F bd.img jobdel /ycfs/nm 1 3 2>&1); echo "$bo" | grep -qx "name=a032" && ok "the progress line shows the last file of each batch (a032 after the first 32)" || bad "progress names: $(echo "$bo" | grep '^name=' | tr '\n' ' ')"
$F job.img copy /ycfs/many /ycfs/many2 1 >/dev/null 2>&1
$F job.img jobdel /ycfs/many2 1 3 20 >/dev/null 2>&1; $Y fsck job.img | tail -1 | grep -q OK && ok "cancelling a delete mid-way leaves a consistent filesystem" || bad "fsck after cancelled delete"
check2 "...and the not-yet-deleted part is still there" "$T exists job.img /many2"
$F job.img jobdel /ycfs/many2 1 3 >/dev/null 2>&1; check2 "finishing the delete afterwards works" "$T absent job.img /many2"
check2 "deleting a nonexistent item fails cleanly" "! $F job.img jobdel /ycfs/nope.bin 0 3"
$F job.img jobdel /ycfs/many 1 3 >/dev/null 2>&1; $F job.img jobdel /ycfs/src 1 3 >/dev/null 2>&1; $F job.img jobdel /ycfs/huge.bin 0 3 >/dev/null 2>&1
$Y fsck job.img | tail -1 | grep -q OK && ok "fsck after every delete scenario" || bad "fsck after deletes"

echo "== desktop window slots (real desktop.c with stubbed syscalls)"
DW="$W/deskhost"; mkdir -p "$DW/user/lib" "$DW/user/src"; cp "$ROOT"/user/src/*.h "$ROOT"/user/src/desktop.c "$DW/user/src/"
mkdir -p "$DW/include/kernel"; cp "$ROOT/include/kernel/fstime.h" "$ROOT/include/kernel/fsent.h" "$ROOT/include/kernel/fsstat.h" "$ROOT/include/kernel/unlinkv.h" "$DW/include/kernel/"   # user headers include these shared kernel headers
python3 - "$ROOT" "$DW" << 'PY'
import sys
root, w = sys.argv[1:3]
s = open(root + "/user/lib/syscall.h").read()
i = s.index("static inline uint64_t _sc("); j = s.index("}\n", s.index("return r;", i)) + 2
s = s[:i] + ("uint64_t host_sc(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e);\n"
             "static inline uint64_t _sc(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e)"
             "{return host_sc(n,a,b,c,d,e);}\n") + s[j:]
open(w + "/user/lib/syscall.h", "w").write(s)
PY
cp "$ROOT/tests/host/window_slots_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/slots" "$DW/window_slots_test.c" && "$DW/slots" > "$DW/slots.out" 2>&1; rc=$?
grep -E '^(ok|FAIL)' "$DW/slots.out" | sed 's/^ok: /  ok    /; s/^FAIL/  FAIL/'
[ $rc -eq 0 ] || bad "desktop window-slot test"
echo "== file manager (pure view model, then the real desktop.c drawing and driving a fake disk)"
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I "$ROOT" -I "$ROOT/include" -o "$W/fmview_test" "$ROOT/tests/host/fmview_test.c" || { echo "fmview test build failed"; exit 1; }
"$W/fmview_test" > "$W/fv.out" 2>&1; rc=$?; grep -c '^  ok' "$W/fv.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "file manager view model (layout of 20000+ window sizes, hit testing, scrolling, history, breadcrumb, menu)" || { grep -E "FAIL|ERROR|runtime" "$W/fv.out" | head; bad "file manager view model"; }
cp "$ROOT/tests/host/fm_render_test.c" "$DW/"
cp "$ROOT"/user/src/*.h "$ROOT"/user/src/desktop.c "$DW/user/src/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/fmr" "$DW/fm_render_test.c" && timeout 60 "$DW/fmr" > "$DW/fmr.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/fmr.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "file manager in the real desktop.c: libraries, search, sorting, history, grid, details, menu, paths, live updates ($(grep -c '^  ok' "$DW/fmr.out") checks)" || { grep -E "FAIL" "$DW/fmr.out" | head; bad "file manager in the real desktop.c"; }

echo "== wallpaper (BMP / PNG / JPEG, any size up to 1920x1080) and the versioned settings file, in the real desktop.c"
cp "$ROOT/tests/host/wall_cfg_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/wct" "$DW/wall_cfg_test.c" -lm && timeout 120 "$DW/wct" "$ROOT/tests/host/data" > "$DW/wct.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/wct.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "wallpaper loader and yos.conf in the real desktop.c: formats, size caps, refusals keep the old wallpaper, save/load/migration ($(grep -c '^  ok' "$DW/wct.out") checks)" || { grep -E "FAIL" "$DW/wct.out" | head; bad "wallpaper loader and settings file in the real desktop.c"; }
echo "== Settings window in the real desktop.c: every page, clipping, drawn controls are the clickable ones, search, scrolling"
cp "$ROOT/tests/host/settings_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/sut" "$DW/settings_ui_test.c" -lm && timeout 120 "$DW/sut" > "$DW/sut.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/sut.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "Settings window in the real desktop.c: 11 pages, clip rectangle, click targets, search, keys, wheel and thumb drag ($(grep -c '^  ok' "$DW/sut.out") checks)" || { grep -E "FAIL" "$DW/sut.out" | head; bad "Settings window in the real desktop.c"; }
echo "== picture chooser in the real desktop.c: filter, footer drawn where it is clickable, Select / Cancel / double-click / Enter / Esc, no file changes"
cp "$ROOT/tests/host/chooser_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/cut" "$DW/chooser_ui_test.c" -lm && timeout 120 "$DW/cut" > "$DW/cut.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/cut.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "picture chooser in the real desktop.c: image filter, footer, Select / Cancel / double-click / Enter / Esc, nothing can change files, normal File Manager untouched ($(grep -c '^  ok' "$DW/cut.out") checks)" || { grep -E "FAIL" "$DW/cut.out" | head; bad "picture chooser in the real desktop.c"; }
echo "== Settings -> Storage in the real desktop.c: bar, colours, texts, units, unavailable state, narrowest window"
cp "$ROOT/tests/host/storage_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/sgt" "$DW/storage_ui_test.c" -lm && timeout 120 "$DW/sgt" > "$DW/sgt.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/sgt.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "Settings -> Storage in the real desktop.c: usage bar (pixel-exact), colour levels, every text line, units, live updates, unavailable state, minimum width ($(grep -c '^  ok' "$DW/sgt.out") checks)" || { grep -E "FAIL" "$DW/sgt.out" | head; bad "Settings -> Storage in the real desktop.c"; }
echo "== time zones in the real desktop.c: clock, yos.conf key, Date & time picker, file times"
cp "$ROOT/tests/host/tz_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/tzt" "$DW/tz_ui_test.c" -lm && timeout 120 "$DW/tzt" > "$DW/tzt.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/tzt.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "time zones in the real desktop.c: local clock with date roll-over, yos.conf key, Date & time picker (pixels, saving, greyed ends), file times in the File Manager ($(grep -c '^  ok' "$DW/tzt.out") checks)" || { grep -E "FAIL" "$DW/tzt.out" | head; bad "time zones in the real desktop.c"; }
echo "== File Manager dialog fields (Rename, New Folder, Properties) on LineEdit in the real desktop.c: editing keys, clipboard, mouse caret, octal filter, pixels"
cp "$ROOT/tests/host/fld_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/fldt" "$DW/fld_ui_test.c" -lm && timeout 120 "$DW/fldt" > "$DW/fldt.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/fldt.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "File Manager dialog fields on LineEdit: cursor movement, selection, Ctrl+A/C/X/V, mouse caret, 38/31/3 character limits, octal-only permissions, Enter and button commit, error text, scrolling, pixels ($(grep -c '^  ok' "$DW/fldt.out") checks)" || { grep -E "FAIL" "$DW/fldt.out" | head; bad "File Manager dialog fields"; }
echo "== folder sizes (foldersize.h): the background walk behind the side panel and Properties"
gcc -g -w -fsanitize=address,undefined -I "$ROOT/include" -o "$W/foldersize_test" "$ROOT/tests/host/foldersize_test.c" && "$W/foldersize_test" > "$W/foldersize.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "folder-size walk on a fake tree: totals, paging (a short page is the last), call budget, depth / entry limits, unreadable folders, errors, restart rules, texts ($(grep -c '^  ok' "$W/foldersize.out") checks)" || { grep FAIL "$W/foldersize.out" | head; bad "foldersize.h"; }
timeout 120 python3 "$ROOT/tests/host/foldersize_ycfs_test.py" "$W/kh" "$W/fszwork" > "$W/foldersize_ycfs.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "folder-size walk on a REAL YCFS image equals the Python reader's totals (files of every size class, a 75-file folder, nested and empty folders; $(grep -c '^  ok' "$W/foldersize_ycfs.out") checks)" || { grep FAIL "$W/foldersize_ycfs.out" | head; bad "foldersize on a real image"; }
echo "== folder sizes in the real desktop.c: side panel rows, Properties lines, per-frame walk, request lifetime"
cp "$ROOT/tests/host/fsize_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/fszt" "$DW/fsize_ui_test.c" -lm && timeout 120 "$DW/fszt" > "$DW/fszt.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "folder sizes in the desktop: Size row for folders (Calculating..., N items so far, totals, lower bound, unavailable), Properties Size lines for files and folders, 2 listing calls per frame, restart / expiry rules, pixels ($(grep -c '^  ok' "$DW/fszt.out") checks)" || { grep -E "FAIL" "$DW/fszt.out" | head; bad "folder sizes in the desktop"; }
echo "== thumbnails and the folder-size cache (thumbs.h, dircache.h), then both in the real desktop.c"
gcc -g -w -fsanitize=address,undefined -I "$ROOT" -I "$ROOT/include" -o "$W/thumbs_test" "$ROOT/tests/host/thumbs_test.c" && "$W/thumbs_test" > "$W/thumbs.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "thumbnail cache and folder-size cache: picking, staleness, scaling, eviction ($(grep -c '^  ok' "$W/thumbs.out") checks)" || { grep FAIL "$W/thumbs.out" | head; bad "thumbs test"; }
cp "$ROOT/tests/host/thumbs_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/tht" "$DW/thumbs_ui_test.c" -lm && timeout 120 "$DW/tht" > "$DW/tht.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "Size column and grid thumbnails in the real desktop.c ($(grep -c '^  ok' "$DW/tht.out") checks)" || { grep FAIL "$DW/tht.out" | head; bad "thumbnails UI test"; }
echo "== set the clock by hand: rtc_write on a fake CMOS, the editor, then Settings -> Date & time in the real desktop.c"
gcc -g -w -fsanitize=address,undefined -I "$ROOT" -I "$ROOT/include" -o "$W/rtc_test" "$ROOT/tests/host/rtc_test.c" && "$W/rtc_test" > "$W/rtc.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "rtc_write (all four register formats, refusals, clock held while writing) and the clock editor ($(grep -c '^  ok' "$W/rtc.out") checks)" || { grep FAIL "$W/rtc.out" | head; bad "rtc test"; }
cp "$ROOT/tests/host/clock_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/clkt" "$DW/clock_ui_test.c" -lm && timeout 120 "$DW/clkt" > "$DW/clkt.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "Set date and time in the real desktop.c: steppers, UTC conversion, refusal, cancel ($(grep -c '^  ok' "$DW/clkt.out") checks)" || { grep FAIL "$DW/clkt.out" | head; bad "clock UI test"; }
check "SYS_RTCSET: kernel and user library agree on 66, and it is table entry 66, right after UNLINKV" "grep -q '^#define SYS_RTCSET  *66' \"$ROOT/include/kernel/syscall.h\" && grep -q '^#define SYS_RTCSET  *66' \"$ROOT/user/lib/syscall.h\" && awk '/^    sys_unlinkv,/{a=NR} /^    sys_rtcset,/{b=NR} END{exit !(a&&b==a+1)}' \"$ROOT/kernel/arch/x86_64/syscall.c\""
echo "== File Manager multi-select in the real desktop.c"
cp "$ROOT/tests/host/msel_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/mst" "$DW/msel_ui_test.c" -lm && timeout 120 "$DW/mst" > "$DW/mst.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "multi-select: Ctrl/Shift clicks, keys, menu, delete, move, copy queue ($(grep -c '^  ok' "$DW/mst.out") checks)" || { grep FAIL "$DW/mst.out" | head; bad "multi-select UI test"; }
check "SYS_MODS: kernel and user library agree on 67, and the driver exports keyboard_mods" "grep -q '^#define SYS_MODS  *67' \"$ROOT/include/kernel/syscall.h\" && grep -q '^#define SYS_MODS  *67' \"$ROOT/user/lib/syscall.h\" && grep -q '^int  *keyboard_mods' \"$ROOT/kernel/drivers/keyboard.c\""
check "main loop: fm_queue_pump() runs right after xfer_pump()" "grep -v '^ *//' \"$ROOT/user/src/desktop.c\" | awk '/ xfer_pump[(][)];/{a=NR} / fm_queue_pump[(][)];/{b=NR;n++} END{exit !(a&&n==1&&b==a+1)}'"
check "Shift+click reaches Notepad: npx_shift is set right before npx_mouse_down()" "grep -v '^ *//' \"$ROOT/user/src/desktop.c\" | awk '/npx_shift=click_shift[(][)];/{a=NR} /npx_mouse_down[(]hit/{b=NR} END{exit !(a&&b==a+1)}'"
check "Shift+click: the Settings search box extends the selection" "grep -q 'le_click(&sv_st.q,le_col_at(&sv_st.q,rx-(L.search.x+32),15),click_shift())' \"$ROOT/user/src/desktop.c\""
# the parts of desktop.c that only run inside main() / the window loop cannot be driven on the host: check the wiring text
DSK="$ROOT/user/src/desktop.c"
check "start-up loads the settings file (cfg_load) before the lock screen" "grep -q '^    cfg_load();' \"$DSK\""
check "the Settings wallpaper card's 'Use default' button calls wall_clear" "grep -q 'wall_path\\[0\\]?0:2))wall_clear();' \"$DSK\""
check "the old on/off wallpaper toggle and the fixed binary blob are gone" "! grep -q 'load_wallpaper_bmp\\|CfgBlob\\|wallpaper_on' \"$DSK\""
check "main loop: a click inside the Settings window goes to settings_click" "grep -v '^ *//' \"$DSK\" | grep -qF 'if(w->id==WIN_SETTINGS&&!w->minimized){settings_click(w);goto click_done;}'"
check "main loop: keys reach the Settings window (plain keys and Ctrl keys)" "grep -v '^ *//' \"$DSK\" | grep -qF 'settings_key(focused,typed[k],key_shift,0)' && grep -v '^ *//' \"$DSK\" | grep -qF 'settings_key(focused,(int)ch,key_shift,1)'"
check "wheel_dispatch: the wheel over the Settings window scrolls it (and logs it)" "grep -v '^ *//' \"$DSK\" | grep -qF 'wins[top].id==WIN_SETTINGS){int b0=sv_cur_scroll(&sv_st);settings_wheel(top,(int)wdelta);'"
check "main loop: the scrollbar thumb follows the mouse while the button is held" "grep -v '^ *//' \"$DSK\" | grep -qF 'settings_drag_update(mouse_btn&1);'"
check "main loop: the maximize button calls wm_toggle_max (restore goes back to the saved geometry)" "grep -v '^ *//' \"$DSK\" | grep -qF 'wm_toggle_max(w);'"
check "main loop: starting a move or a resize ends the maximized state" "[ \$(grep -v '^ *//' \"$DSK\" | grep -cF 'drag_oy=mouse_y-w->y;w->maxed=0;') -eq 1 ] && [ \$(grep -v '^ *//' \"$DSK\" | grep -cF 'resize_win=hit;resize_edge=edge;w->maxed=0;') -eq 1 ]"
check "main loop: wheel reports go through wheel_dispatch" "grep -v '^ *//' \"$DSK\" | grep -qF 'wheel_dispatch(sys_mousewheel());'"
check "the accent macro is the system accent (cfg_accent), not a fixed blue" "grep -qF '#define ACCENT (cfg_accent)' \"$DSK\""
check "do_restart and do_shutdown save the settings first (icon positions are saved then)" "python3 -c \"import re,sys; t=open(sys.argv[1],'rb').read().decode('latin-1'); sys.exit(0 if all(re.search(r'static void '+f+r'\\(void\\)\\{\\s*cfg_save\\(\\);',t) for f in ('do_restart','do_shutdown')) else 1)\" \"$DSK\"" 

check "Settings' 'Choose picture...' opens the picture chooser" "grep -v '^ *//' \"$DSK\" | grep -qF 'static void settings_choose_picture(void){open_picture_chooser();}'"
check "both File Manager loaders (folder and library / search results) apply the chooser filter" "[ \$(grep -v '^ *//' \"$DSK\" | grep -cF 'fm_filter_chooser();') -eq 2 ]"
check "the File Manager's picture test is the chooser's (one definition of 'image')" "grep -v '^ *//' \"$DSK\" | grep -qF 'static int fm_is_image_name(const char*n){return ch_is_image_name(n);}'"
check "the chooser view model is included and the stop-gap is gone" "grep -v '^ *//' \"$DSK\" | grep -qF '#include \"chooser.h\"' && ! grep -q 'Right-click it, then Set as wallpaper' \"$DSK\""
check "the old yos.units file is only read (two mentions: the define and the one read); main has no separate units loader any more" "[ \$(grep -v '^ *//' \"$DSK\" | grep -cF 'UNITS_OLD_PATH') -eq 2 ] && ! grep -v '^ *//' \"$DSK\" | grep -q 'units_load' && ! grep -v '^ *//' \"$DSK\" | grep -F 'UNITS_OLD_PATH' | grep -q 'save_file'"
check "units_set saves through the settings file (cfg_save), not a file of its own" "grep -v '^ *//' \"$DSK\" | grep -qF 'if(save)cfg_save();'"
check "Settings -> Storage asks the kernel and shows nothing it cannot believe" "grep -v '^ *//' \"$DSK\" | grep -qF 'int have=(sys_fsstat(&fs)==0&&fss_valid(&fs));'"
check "kernel: SYS_FSSTAT hands the user's buffer to ycfs_get_stats and refuses a NULL pointer" "grep -v '^ *//' \"$ROOT/kernel/arch/x86_64/syscall.c\" | grep -qF 'ycfs_get_stats((FsStat*)a1);' && grep -v '^ *//' \"$ROOT/kernel/arch/x86_64/syscall.c\" | grep -qF 'if (!a1) return (uint64_t)(int64_t)-1;'"
check "every date shown from a file time goes through tz_file_time (File Manager columns, Properties, terminal lsl): every fmz_date / fmz_date_full call takes a converted time, six calls in all" "A=\$(grep -v '^ *//' \"$DSK\" | grep -oE 'fmz_date(_full)?\\(' | wc -l); B=\$(grep -v '^ *//' \"$DSK\" | grep -oE 'fmz_date(_full)?\\(tz_file_time\\(' | wc -l); [ \"\$A\" -eq 6 ] && [ \"\$B\" -eq 6 ]"
check "the clock converts the hardware clock with the chosen offset (time_refresh uses tz_civil) and a zone choice saves and re-reads the clock" "grep -v '^ *//' \"$DSK\" | grep -qF ',cfg_tz_min,&g_yr,&g_mo,&g_dy,&g_hh,&g_mi,&g_ss);' && grep -v '^ *//' \"$DSK\" | grep -qF 'cfg_tz_min=m;g_rtc_polled=0;cfg_save();'"
check "the time zone is saved to and loaded from yos.conf (tz_offset_min)" "grep -v '^ *//' \"$DSK\" | grep -qF 'cs_set_int(&g_cfg,\"tz_offset_min\",cfg_tz_min);' && grep -v '^ *//' \"$DSK\" | grep -qF 'cfg_tz_min=cs_get_int(&g_cfg,\"tz_offset_min\",0,TZ_MIN_MIN,TZ_MAX_MIN);'"

check "main loop: dialog keys go to fm_dlg_key, once with and once without Ctrl" "grep -v '^ *//' \"$DSK\" | grep -o 'fm_dlg_key(focused,(int)ch,key_shift,1)' | grep -c . | grep -qx 1 && grep -v '^ *//' \"$DSK\" | grep -o 'fm_dlg_key(focused,typed\[k\],key_shift,0)' | grep -c . | grep -qx 1"
check "the hand-made dialog text editing (append / backspace on dlg_buf and the owner buffer) is gone" "! grep -q 'fm_dlg_buf\\[fm_dlg_len++\\]\\|fm_prop_owner_buf\\[fm_prop_owner_len++\\]\\|fm_dlg_buf\\[--fm_dlg_len\\]' \"$DSK\""
check "the four dialog fields are drawn by fld_draw (Rename, New Folder, owner, permissions) and pressed through fld_press (name box, owner, permissions; fld_press calls fld_click once)" "grep -v '^ *//' \"$DSK\" | grep -o 'fld_draw(' | grep -c . | grep -qx 5 && grep -v '^ *//' \"$DSK\" | grep -o 'fld_press(' | grep -c . | grep -qx 4 && grep -v '^ *//' \"$DSK\" | grep -o 'fld_click(' | grep -c . | grep -qx 2"
check "Enter and the dialog button share one commit (fm_dlg_commit: called once from the key and once from the click)" "grep -v '^ *//' \"$DSK\" | grep -o 'fm_dlg_commit();' | grep -c . | grep -qx 2"
check "main loop: a right-click on a File Manager window tries the dialog-field menu (tmenu_open_for) on the very line before the File Manager's own menu (fm_rclick)" "grep -v '^ *//' \"$DSK\" | awk '/tmenu_open_for[(]fmi[)]/{a=NR} /fm_rclick[(]fmi[)];/{b=NR} END{exit !(a&&b&&b==a+1)}'"
check "main loop: fld_drag_frame() runs once per frame, right after the menu hover is updated" "grep -v '^ *//' \"$DSK\" | awk '/tmenu[.]hov=tmenu[.]open/{a=NR} /fld_drag_frame[(][)];/{b=NR;n++} END{exit !(a&&n==1&&b==a+1)}'"
check "main loop: fm_thumb_update() runs once per frame, right after fm_fsz_update()" "grep -v '^ *//' \"$DSK\" | awk '/fm_fsz_update[(][)];/{a=NR} /fm_thumb_update[(][)];/{b=NR;n++} END{exit !(a&&n==1&&b==a+1)}'"
check "main loop: fm_fsz_update() runs once per frame, right after fld_drag_frame()" "grep -v '^ *//' \"$DSK\" | awk '/fld_drag_frame[(][)];/{a=NR} /fm_fsz_update[(][)];/{b=NR;n++} END{exit !(a&&n==1&&b==a+1)}'"
check "the Properties dialog height comes from FM_PROP_DLG_H everywhere (draw, click, field lookup): no hard-coded 190 or 200 left" "[ \$(grep -v '^ *//' \"$DSK\" | grep -o 'FM_PROP_DLG_H' | grep -c .) -eq 4 ] && ! grep -v '^ *//' \"$DSK\" | grep -q 'dh=190\|(d==4)?190:'"
echo "== persistent system log (real syslog.c on the real ycfs.c, power cuts) and the repair notification"
gcc -g -w -DSYSLOG_HOST_TEST -fsanitize=address,undefined -I "$ROOT/include" -o "$W/slog" "$ROOT/tests/host/syslog_test.c" "$ROOT/kernel/syslog.c" "$ROOT/kernel/fs/ycfs.c" && timeout 120 python3 "$ROOT/tests/host/syslog_test.py" "$W/slog" "$W/slogd" > "$W/slog.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "persistent system log ($(grep -c '^  ok' "$W/slog.out") checks)" || { grep -E 'FAIL|rror' "$W/slog.out" | head; bad "persistent system log"; }
cp "$ROOT/tests/host/bootnote_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/bnt" "$DW/bootnote_ui_test.c" -lm && timeout 60 "$DW/bnt" > "$DW/bnt.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "repair notification in the real desktop.c ($(grep -c '^  ok' "$DW/bnt.out") checks)" || { grep FAIL "$DW/bnt.out" | head; bad "repair notification"; }
K="$ROOT/kernel"
check "main: the repair note is checked once, after login and before the main loop" "grep -v '^ *//' \"$DSK\" | awk '/lock_screen_run[(]LOCK_MODE_BOOT[)];/{a=NR} /^ *boot_note_check[(][)];/{b=NR;n++} /u64 last_ticks=0;/{c=NR} END{exit !(a&&n==1&&a<b&&b<c)}'"
check "kernel: SYS_TICKS saves new log lines" "grep -qE '^ *syslog_tick[(][)];' $K/arch/x86_64/syscall.c"
check "kernel: shutdown and reboot (syscalls and console) save the log before the disk is marked clean" "for f in $K/arch/x86_64/syscall.c $K/arch/x86_64/kernel_main.c; do awk '/^ *syslog_flush[(][)];/{a=NR} /ycfs_shutdown_prepare[(][)]; }/{n++; if(!a||NR-a>2)bad=1} END{exit !(n==2&&!bad)}' \$f || exit 1; done"
check "kernel: the saved log is loaded at mount, before this boot's repair lines" "awk '/^ *syslog_ready[(][)];/{a=NR} /syslog_write[(]\"RECOVERY\"/{b=NR} END{exit !(a&&b&&a<b)}' $K/arch/x86_64/kernel_main.c"
echo "== UTF-8 text (utf8.h, fields, Notepad engine) and what the real desktop.c draws"
gcc -g -w -fsanitize=address,undefined -I "$ROOT/include" -I "$ROOT/user/src" -o "$W/u8t" "$ROOT/tests/host/utf8_test.c" && timeout 120 "$W/u8t" > "$W/u8t.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "UTF-8 text logic ($(grep -c '^  ok' "$W/u8t.out") checks)" || { grep -E 'FAIL|rror' "$W/u8t.out" | head; bad "UTF-8 text logic"; }
gcc -g -w -fsanitize=address,undefined -o "$W/bidit" "$ROOT/tests/host/bidi_test.c" && timeout 120 "$W/bidit" "$ROOT/tests/host/data/bidi_cases.txt" > "$W/bidi.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "Arabic joining and right-to-left order ($(grep -c '^  ok' "$W/bidi.out") checks, $(wc -l < "$ROOT/tests/host/data/bidi_cases.txt") reference cases)" || { grep -E 'FAIL|rror|order|shape' "$W/bidi.out" | head; bad "Arabic joining and right-to-left order"; }
cp "$ROOT/tests/host/utf8_ui_test.c" "$DW/"; cp "$ROOT/user/src/utf8.h" "$DW/user/src/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/u8ui" "$DW/utf8_ui_test.c" -lm && timeout 60 "$DW/u8ui" > "$DW/u8ui.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "UTF-8 on screen ($(grep -c '^  ok' "$DW/u8ui.out") checks)" || { grep FAIL "$DW/u8ui.out" | head; bad "UTF-8 on screen"; }
cp "$ROOT/tests/host/kbd_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/kbd" "$DW/kbd_ui_test.c" -lm && timeout 60 "$DW/kbd" > "$DW/kbd.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "keyboard layouts and Arabic typing in the real desktop.c ($(grep -c '^  ok' "$DW/kbd.out") checks)" || { grep FAIL "$DW/kbd.out" | head; bad "keyboard layouts and Arabic typing"; }
check "main loop: Alt+Shift is polled once per frame, and Ctrl keys never go through the Arabic layout" "grep -v '^ *//' \"$DSK\" | grep -qF 'kb_hotkey(&kb_hot,sys_mods(),' && grep -v '^ *//' \"$DSK\" | grep -qF 'kb_typed(input_ar,key_ctrl,'"
check "main loop: all three key readers (account setup, lock screen, desktop) use the chosen English layout" "[ \$(grep -v '^ *//' \"$DSK\" | grep -o 'ch=kb_code(kev);' | grep -c .) -eq 3 ]"
check "main loop: each text target gets every typed character" "for f in settings_key fm_dlg_key fm_key npx_key; do grep -qF \"for(int k=0;k<ntyped;k++)\$f(focused,typed[k],key_shift,0);\" \"$DSK\" || exit 1; done"
check "kernel: the USB keyboard reports scancodes and held modifiers" "grep -q 'e.scancode=husage_scan(k);' $ROOT/kernel/drivers/uhci.c && grep -q 'keyboard_set_usb_mods(sh' $ROOT/kernel/drivers/uhci.c"
echo "== atomic operations: power cuts, lost cache writes, write errors, damaged journal (real ycfs.c)"
gcc -g -w -fsanitize=address,undefined -I "$ROOT/include" -o "$W/atom" "$ROOT/tests/host/atomic_test.c" "$ROOT/kernel/fs/ycfs.c" && timeout 250 python3 "$ROOT/tests/host/atomic_test.py" "$W/atom" "$W/atomd" > "$W/atom.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "atomic create / rename / delete / permissions ($(grep -c '^  ok' "$W/atom.out") checks)" || { grep -E 'FAIL|rror' "$W/atom.out" | head | cut -c1-300; bad "atomic operations"; }
echo
[ $fails -eq 0 ] && echo "ALL HOST TESTS PASSED" || echo "$fails TEST(S) FAILED"
exit $fails
