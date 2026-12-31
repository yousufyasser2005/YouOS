# apps drawn and driven in the real desktop
cd "$ROOT"
echo "== file manager (pure view model, then the real desktop.c drawing and driving a fake disk)"
gcc -g -O0 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I "$ROOT" -I "$ROOT/include" -o "$W/fmview_test" "$ROOT/tests/host/fmview_test.c" || { echo "fmview test build failed"; exit 1; }
"$W/fmview_test" > "$W/fv.out" 2>&1; rc=$?; grep -c '^  ok' "$W/fv.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "file manager view model (layout of 20000+ window sizes, hit testing, scrolling, history, breadcrumb, menu)" || { grep -E "FAIL|ERROR|runtime" "$W/fv.out" | head; bad "file manager view model"; }
cp "$ROOT/tests/host/fm_render_test.c" "$DW/"
cp "$ROOT"/user/src/*.h "$ROOT"/user/src/desktop.c "$DW/user/src/"; cp -r "$ROOT"/user/src/apps "$DW/user/src/"
gcc -g -w -c -I "$ROOT" -o "$DW/mp3.o" "$ROOT/user/src/media/mp3_fp.c" || { echo "mp3 build failed"; exit 1; }   # the desktop plays MP3
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/fmr" "$DW/fm_render_test.c" "$DW/mp3.o" && timeout 60 "$DW/fmr" > "$DW/fmr.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/fmr.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "file manager in the real desktop.c: libraries, search, sorting, history, grid, details, menu, paths, live updates ($(grep -c '^  ok' "$DW/fmr.out") checks)" || { grep -E "FAIL" "$DW/fmr.out" | head; bad "file manager in the real desktop.c"; }

echo "== wallpaper (BMP / PNG / JPEG, any size up to 1920x1080) and the versioned settings file, in the real desktop.c"
cp "$ROOT/tests/host/wall_cfg_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/wct" "$DW/wall_cfg_test.c" "$DW/mp3.o" -lm && timeout 120 "$DW/wct" "$ROOT/tests/host/data" > "$DW/wct.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/wct.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "wallpaper loader and yos.conf in the real desktop.c: formats, size caps, refusals keep the old wallpaper, save/load/migration ($(grep -c '^  ok' "$DW/wct.out") checks)" || { grep -E "FAIL" "$DW/wct.out" | head; bad "wallpaper loader and settings file in the real desktop.c"; }
echo "== Settings window in the real desktop.c: every page, clipping, drawn controls are the clickable ones, search, scrolling"
cp "$ROOT/tests/host/settings_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/sut" "$DW/settings_ui_test.c" "$DW/mp3.o" -lm && timeout 120 "$DW/sut" > "$DW/sut.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/sut.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "Settings window in the real desktop.c: 11 pages, clip rectangle, click targets, search, keys, wheel and thumb drag ($(grep -c '^  ok' "$DW/sut.out") checks)" || { grep -E "FAIL" "$DW/sut.out" | head; bad "Settings window in the real desktop.c"; }
echo "== picture chooser in the real desktop.c: filter, footer drawn where it is clickable, Select / Cancel / double-click / Enter / Esc, no file changes"
cp "$ROOT/tests/host/chooser_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/cut" "$DW/chooser_ui_test.c" "$DW/mp3.o" -lm && timeout 120 "$DW/cut" > "$DW/cut.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/cut.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "picture chooser in the real desktop.c: image filter, footer, Select / Cancel / double-click / Enter / Esc, nothing can change files, normal File Manager untouched ($(grep -c '^  ok' "$DW/cut.out") checks)" || { grep -E "FAIL" "$DW/cut.out" | head; bad "picture chooser in the real desktop.c"; }
echo "== Settings -> Storage in the real desktop.c: bar, colours, texts, units, unavailable state, narrowest window"
cp "$ROOT/tests/host/storage_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/sgt" "$DW/storage_ui_test.c" "$DW/mp3.o" -lm && timeout 120 "$DW/sgt" > "$DW/sgt.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/sgt.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "Settings -> Storage in the real desktop.c: usage bar (pixel-exact), colour levels, every text line, units, live updates, unavailable state, minimum width ($(grep -c '^  ok' "$DW/sgt.out") checks)" || { grep -E "FAIL" "$DW/sgt.out" | head; bad "Settings -> Storage in the real desktop.c"; }
echo "== time zones in the real desktop.c: clock, yos.conf key, Date & time picker, file times"
cp "$ROOT/tests/host/tz_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/tzt" "$DW/tz_ui_test.c" "$DW/mp3.o" -lm && timeout 120 "$DW/tzt" > "$DW/tzt.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/tzt.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "time zones in the real desktop.c: local clock with date roll-over, yos.conf key, Date & time picker (pixels, saving, greyed ends), file times in the File Manager ($(grep -c '^  ok' "$DW/tzt.out") checks)" || { grep -E "FAIL" "$DW/tzt.out" | head; bad "time zones in the real desktop.c"; }
echo "== File Manager dialog fields (Rename, New Folder, Properties) on LineEdit in the real desktop.c: editing keys, clipboard, mouse caret, octal filter, pixels"
cp "$ROOT/tests/host/fld_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/fldt" "$DW/fld_ui_test.c" "$DW/mp3.o" -lm && timeout 120 "$DW/fldt" > "$DW/fldt.out" 2>&1; rc=$?
grep -c '^  ok' "$DW/fldt.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "File Manager dialog fields on LineEdit: cursor movement, selection, Ctrl+A/C/X/V, mouse caret, 38/31/3 character limits, octal-only permissions, Enter and button commit, error text, scrolling, pixels ($(grep -c '^  ok' "$DW/fldt.out") checks)" || { grep -E "FAIL" "$DW/fldt.out" | head; bad "File Manager dialog fields"; }
echo "== folder sizes (foldersize.h): the background walk behind the side panel and Properties"
gcc -g -w -fsanitize=address,undefined -I "$ROOT/include" -o "$W/foldersize_test" "$ROOT/tests/host/foldersize_test.c" && "$W/foldersize_test" > "$W/foldersize.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "folder-size walk on a fake tree: totals, paging (a short page is the last), call budget, depth / entry limits, unreadable folders, errors, restart rules, texts ($(grep -c '^  ok' "$W/foldersize.out") checks)" || { grep FAIL "$W/foldersize.out" | head; bad "foldersize.h"; }
timeout 120 python3 "$ROOT/tests/host/foldersize_ycfs_test.py" "$W/kh" "$W/fszwork" > "$W/foldersize_ycfs.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "folder-size walk on a REAL YCFS image equals the Python reader's totals (files of every size class, a 75-file folder, nested and empty folders; $(grep -c '^  ok' "$W/foldersize_ycfs.out") checks)" || { grep FAIL "$W/foldersize_ycfs.out" | head; bad "foldersize on a real image"; }
echo "== folder sizes in the real desktop.c: side panel rows, Properties lines, per-frame walk, request lifetime"
cp "$ROOT/tests/host/fsize_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/fszt" "$DW/fsize_ui_test.c" "$DW/mp3.o" -lm && timeout 120 "$DW/fszt" > "$DW/fszt.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "folder sizes in the desktop: Size row for folders (Calculating..., N items so far, totals, lower bound, unavailable), Properties Size lines for files and folders, 2 listing calls per frame, restart / expiry rules, pixels ($(grep -c '^  ok' "$DW/fszt.out") checks)" || { grep -E "FAIL" "$DW/fszt.out" | head; bad "folder sizes in the desktop"; }
echo "== thumbnails and the folder-size cache (thumbs.h, dircache.h), then both in the real desktop.c"
gcc -g -w -fsanitize=address,undefined -I "$ROOT" -I "$ROOT/include" -o "$W/thumbs_test" "$ROOT/tests/host/thumbs_test.c" && "$W/thumbs_test" > "$W/thumbs.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "thumbnail cache and folder-size cache: picking, staleness, scaling, eviction ($(grep -c '^  ok' "$W/thumbs.out") checks)" || { grep FAIL "$W/thumbs.out" | head; bad "thumbs test"; }
cp "$ROOT/tests/host/thumbs_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/tht" "$DW/thumbs_ui_test.c" "$DW/mp3.o" -lm && timeout 120 "$DW/tht" > "$DW/tht.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "Size column and grid thumbnails in the real desktop.c ($(grep -c '^  ok' "$DW/tht.out") checks)" || { grep FAIL "$DW/tht.out" | head; bad "thumbnails UI test"; }
echo "== set the clock by hand: rtc_write on a fake CMOS, the editor, then Settings -> Date & time in the real desktop.c"
gcc -g -w -fsanitize=address,undefined -I "$ROOT" -I "$ROOT/include" -o "$W/rtc_test" "$ROOT/tests/host/rtc_test.c" && "$W/rtc_test" > "$W/rtc.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "rtc_write (all four register formats, refusals, clock held while writing) and the clock editor ($(grep -c '^  ok' "$W/rtc.out") checks)" || { grep FAIL "$W/rtc.out" | head; bad "rtc test"; }
cp "$ROOT/tests/host/clock_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/clkt" "$DW/clock_ui_test.c" "$DW/mp3.o" -lm && timeout 120 "$DW/clkt" > "$DW/clkt.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "Set date and time in the real desktop.c: steppers, UTC conversion, refusal, cancel ($(grep -c '^  ok' "$DW/clkt.out") checks)" || { grep FAIL "$DW/clkt.out" | head; bad "clock UI test"; }
check "SYS_RTCSET: kernel and user library agree on 66" "grep -q '^#define SYS_RTCSET  *66' \"$ROOT/include/kernel/syscall.h\" && grep -q '^#define SYS_RTCSET  *66' \"$ROOT/user/lib/syscall.h\""
echo "== File Manager multi-select in the real desktop.c"
cp "$ROOT/tests/host/msel_ui_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/mst" "$DW/msel_ui_test.c" "$DW/mp3.o" -lm && timeout 120 "$DW/mst" > "$DW/mst.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "multi-select: Ctrl/Shift clicks, keys, menu, delete, move, copy queue ($(grep -c '^  ok' "$DW/mst.out") checks)" || { grep FAIL "$DW/mst.out" | head; bad "multi-select UI test"; }
check "SYS_MODS: kernel and user library agree on 67, and the driver exports keyboard_mods" "grep -q '^#define SYS_MODS  *67' \"$ROOT/include/kernel/syscall.h\" && grep -q '^#define SYS_MODS  *67' \"$ROOT/user/lib/syscall.h\" && grep -q '^int  *keyboard_mods' \"$ROOT/kernel/drivers/keyboard.c\""
check "main loop: fm_queue_pump() runs right after xfer_pump()" "grep -v '^ *//' \"$DSK\" | awk '/ xfer_pump[(][)];/{a=NR} / fm_queue_pump[(][)];/{b=NR;n++} END{exit !(a&&n==1&&b==a+1)}'"
check "Shift+click reaches Notepad: npx_shift is set right before npx_mouse_down()" "grep -v '^ *//' \"$DSK\" | awk '/npx_shift=click_shift[(][)];/{a=NR} /npx_mouse_down[(]hit/{b=NR} END{exit !(a&&b==a+1)}'"
check "Shift+click: the Settings search box extends the selection" "grep -q 'le_click(&sv_st.q,le_col_at(&sv_st.q,rx-(L.search.x+32),15),click_shift())' \"$DSK\""
echo "== media player in the real desktop.c: position bar, dragging, seeking, volume"
cp "$ROOT/tests/host/media/player_ui_test.c" "$DW/"
gcc -g -w -O0 -fsanitize=address,undefined -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/plt" "$DW/player_ui_test.c" "$DW/mp3.o" -lm && ASAN_OPTIONS=detect_leaks=0 timeout 120 "$DW/plt" > "$DW/plt.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "media player in the real desktop.c: seek by click and drag, paused and finished songs, volume, focus ($(grep -c '^  ok' "$DW/plt.out") checks)" || { grep -E "FAIL|ERROR|runtime" "$DW/plt.out" | head; bad "media player in the real desktop.c"; }
echo "== the Trash in the real desktop.c, over a fake disk that moves things"
cp "$ROOT/tests/host/trash_ui_test.c" "$DW/"
gcc -g -w -O0 -fsanitize=address,undefined -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/trt" "$DW/trash_ui_test.c" "$DW/mp3.o" -lm && ASAN_OPTIONS=detect_leaks=0 timeout 120 "$DW/trt" > "$DW/trt.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "Trash: move, restore, delete for good, 15% limit, auto-delete, empty ($(grep -c '^  ok' "$DW/trt.out") checks)" || { grep -E "FAIL|ERROR|runtime" "$DW/trt.out" | head; bad "Trash in the real desktop.c"; }
echo "== Notepad find / replace / go to line in the real desktop.c"
cp "$ROOT/tests/host/npfind_ui_test.c" "$DW/"
gcc -g -w -O0 -fsanitize=address,undefined -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/npf" "$DW/npfind_ui_test.c" "$DW/mp3.o" -lm && ASAN_OPTIONS=detect_leaks=0 timeout 120 "$DW/npf" > "$DW/npf.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "Notepad find, replace, go to line ($(grep -c '^  ok' "$DW/npf.out") checks)" || { grep -E "FAIL|ERROR|runtime" "$DW/npf.out" | head; bad "Notepad find / replace"; }
echo "== grid thumbnails in the real desktop.c: progressive JPEG, GIF, WebP"
cp "$ROOT/tests/host/media/thumb_ui_test.c" "$DW/"
gcc -g -w -O0 -fsanitize=address,undefined -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/thu" "$DW/thumb_ui_test.c" "$DW/mp3.o" -lm && ASAN_OPTIONS=detect_leaks=0 timeout 120 "$DW/thu" "$ROOT/tests/host/media/data" > "$DW/thu.out" 2>&1; rc=$?
[ $rc -eq 0 ] && ok "thumbnails from the new decoders ($(grep -c '^  ok' "$DW/thu.out") checks)" || { grep -E "FAIL|ERROR|runtime" "$DW/thu.out" | head; bad "thumbnails in the real desktop.c"; }
