# desktop core: windows, core wiring, system log, UTF-8, atomic operations
cd "$ROOT"
echo "== desktop window slots (real desktop.c with stubbed syscalls)"
cp "$ROOT/tests/host/window_slots_test.c" "$DW/"
gcc -g -w -O0 -I "$DW" -DDESKTOP_SRC='"user/src/desktop.c"' -o "$DW/slots" "$DW/window_slots_test.c" && "$DW/slots" > "$DW/slots.out" 2>&1; rc=$?
grep -E '^(ok|FAIL)' "$DW/slots.out" | sed 's/^ok: /  ok    /; s/^FAIL/  FAIL/'
[ $rc -eq 0 ] || bad "desktop window-slot test"
# the parts of desktop.c that only run inside main() / the window loop cannot be driven on the host: check the wiring text
check "main loop: the scrollbar thumb follows the mouse while the button is held" "grep -v '^ *//' \"$DSK\" | grep -qF 'settings_drag_update(mouse_btn&1);'"
check "main loop: the maximize button calls wm_toggle_max (restore goes back to the saved geometry)" "grep -v '^ *//' \"$DSK\" | grep -qF 'wm_toggle_max(w);'"
check "main loop: starting a move or a resize ends the maximized state" "[ \$(grep -v '^ *//' \"$DSK\" | grep -cF 'drag_oy=mouse_y-w->y;w->maxed=0;') -eq 1 ] && [ \$(grep -v '^ *//' \"$DSK\" | grep -cF 'resize_win=hit;resize_edge=edge;w->maxed=0;') -eq 1 ]"
check "main loop: wheel reports go through wheel_dispatch" "grep -v '^ *//' \"$DSK\" | grep -qF 'wheel_dispatch(sys_mousewheel());'"
check "the accent macro is the system accent (cfg_accent), not a fixed blue" "grep -qF '#define ACCENT (cfg_accent)' \"$DSK\""
check "kernel: SYS_FSSTAT hands the user's buffer to ycfs_get_stats and refuses a NULL pointer" "grep -v '^ *//' \"$ROOT/kernel/arch/x86_64/syscall.c\" | grep -qF 'ycfs_get_stats((FsStat*)a1);' && grep -v '^ *//' \"$ROOT/kernel/arch/x86_64/syscall.c\" | grep -qF 'if (!a1) return (uint64_t)(int64_t)-1;'"
check "main loop: fld_drag_frame() runs once per frame, right after the menu hover is updated" "grep -v '^ *//' \"$DSK\" | awk '/tmenu[.]hov=tmenu[.]open/{a=NR} /fld_drag_frame[(][)];/{b=NR;n++} END{exit !(a&&n==1&&b==a+1)}'"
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
[ $rc -eq 0 ] && ok "atomic create / rename / delete / permissions / save / write ($(grep -c '^  ok' "$W/atom.out") checks)" || { grep -E 'FAIL|rror' "$W/atom.out" | head | cut -c1-300; bad "atomic operations"; }
check "desktop: the focused media player gets plain and Ctrl keys" "[ \$(grep -c 'media_key((int)ch,key_shift,[01]);' $ROOT/user/src/desktop.c) -eq 2 ]"
