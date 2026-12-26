#!/usr/bin/env bash
# Full YouOS rebuild: userspace -> initrd -> kernel -> ISO, checking every stage.
#
#   cd /home/yousuf/codes/YouOS && bash rebuild.sh
#
# It stops at the FIRST failure and says which stage failed. At the end it
# proves that the desktop you just built is the one inside the kernel, because
# the initrd is compiled into youos.elf: a rebuilt desktop and initrd.img do
# nothing unless the kernel was rebuilt and copied into iso/boot too.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"
[ -f tools/mkinitrd.py ] && [ -d user ] && [ -d build ] || { echo "run this from the YouOS repository folder"; exit 1; }

say()  { printf '\n=== %s\n' "$*"; }
fail() { printf '\n*** FAILED at: %s\n' "$*" >&2; exit 1; }

PROGS="hello cat shell fbtest desktop mpy crashtest exectest spawntest iotest seektest schedtest copyd ticker"

say "your source tree"
[ -f VERSION ] && echo "  version file: $(cat VERSION)" || echo "  (no VERSION file: this tree predates v3)"

say "which patches are in your source tree"
chk() { if grep -q -- "$2" "$3" 2>/dev/null; then printf '  [x] %s\n' "$1"; else printf '  [ ] %s   <-- not applied\n' "$1"; fi; }
chk "rtc (real clock)"                 "SYS_RTC"                     include/kernel/syscall.h
chk "seek (fseek/fsize)"               "SYS_FSEEK"                   include/kernel/syscall.h
chk "ycfs v2 (big files/disks)"        "dindirect"                   include/kernel/ycfs.h
chk "fileops (chunked write syscall)"  "SYS_SAVECHUNK"               include/kernel/syscall.h
chk "transfer window"                  "xfer_pump"                   user/src/desktop.c
chk "window slots fix (wm_close)"      "wm_close"                    user/src/desktop.c
chk "delete job"                       "ft_job_start_delete"         user/src/fs_tree.h
chk "big chunks (1MB copy chunks)"     "define FT_CHUNK       1048576" user/src/fs_tree.h
chk "build stamp"                      "YOUOS_BUILD"                 user/src/desktop.c
chk "ATA WRITE MULTIPLE (fast writes)" "ata_write_multi"             kernel/drivers/ata.c
chk "ATA bus-master DMA writes"        "ata_write_dma"               kernel/drivers/ata.c
chk "serial-only diagnostics (DBGLOG)" "sys_dbglog"                  user/lib/syscall.h
chk "disk timing counters ([ata] lines)" "ata_stats_take"              kernel/drivers/ata.c
chk "DMA/PIO path report + [slow] lines" "ata_log_dma_fallback"        kernel/drivers/ata.c
chk "DMA paced wait + timing log"       "ata_dma_timeout_cycles"      kernel/drivers/ata.c
chk "DMA stall recovery + state dump"   "ata_dma_attempt"             kernel/drivers/ata.c
chk "DMA uses boot-verified addresses"  "ata_phys_buf"                kernel/drivers/ata.c
chk "DMA reads + deferred data flush"   "ata_write_sectors_nf"        kernel/drivers/ata.c
chk "sleeping locks + blocking I/O"     "sched_block"                 kernel/proc/scheduler.c
chk "interrupt-driven disk waits"       "ata_irq_init"                kernel/drivers/ata.c
chk "background copy worker (copyd)"    "xw_poll"                     user/src/xfer_proto.h
chk "fair storage lock"                 "sched_yield_kernel"          kernel/proc/sync.c
chk "text engine + new Notepad"         "npx_new_window"              user/src/notepad.h
chk "system clipboard + key events"     "clip_set"                    kernel/clipboard.c
chk "Open/Save dialog trace ([npx] lines)" "npx_tr"                    user/src/notepad.h
chk "double-click window 60 ticks (dialog fix)" "NPX_DBLCLICK_TICKS"       user/src/notepad.h
chk "terminal clipboard (select/copy/paste/Ctrl keys)" "ts_classify_ctrl" user/src/termsel.h
chk "terminals wired into the desktop"     "term_paste_pump"     user/src/desktop.c
chk "right-click text menu (Copy/Paste/...)" "cm_build"           user/src/ctxmenu.h
chk "right-click menu wired into desktop"  "tmenu_open_for"      user/src/desktop.c
chk "notification menu (Copy/Dismiss/Clear)" "nl_row_at"          user/src/notiflist.h
chk "notification menu wired into desktop" "tmenu_open_notif"    user/src/desktop.c
chk "clipboard history (store + panel)"   "cbh_add"            user/src/cliphist.h
chk "clipboard history wired into desktop" "cbp_open_panel"     user/src/desktop.c
chk "terminal foreground jobs (Ctrl+C stops a program)" "tty_foreground" include/kernel/ttyfg.h
chk "run command + ticker program"         "cmd_run"             user/src/shell.c
chk "file times + change counter (kernel)" "ycfs_change_seq"    kernel/fs/ycfs.c
chk "extended directory listing syscall"   "SYS_READDIR3"        include/kernel/syscall.h
chk "size/date formatter"                  "fmz_size"            user/src/fmtsize.h
chk "library classes (every extension)"    "lib_classify"        user/src/libclass.h
chk "library index"                        "li_step"             user/src/libindex.h
chk "file manager view model"              "fmv_layout"          user/src/fmview.h
chk "crash recovery at boot (kernel)"      "ycfs_shutdown_prepare" kernel/fs/ycfs.c
chk "syslog command shows the real tail"    "tc_syslog"           user/src/desktop.c
chk "memory manager measures the kernel"    "pmm_init_ex"         kernel/mm/pmm.c
chk "freeze detective"                      "hang_watch"          kernel/proc/scheduler.c
chk "file size units switch"               "fmz_set_binary"      user/src/fmtsize.h
chk "file manager (new window)"            "fm_click"            user/src/desktop.c
chk "image decoders with caller limits"     "png_decode_ex"       user/src/png_decoder.h
chk "versioned settings store (yos.conf)"   "cs_import_v0"        user/src/cfgstore.h
chk "wallpaper from any BMP/PNG/JPEG"       "wall_set"            user/src/desktop.c
chk "notification text wraps"             "tw_wrap"             user/src/textwrap.h
chk "settings window view model"           "sv_hit"              user/src/setview.h
chk "settings window (new pages)"           "settings_page"       user/src/desktop.c
chk "picture chooser"                      "ch_layout"           user/src/chooser.h
chk "units in yos.conf"                     "cs_units_parse"     user/src/cfgstore.h
chk "disk usage (SYS_FSSTAT)"              "ycfs_get_stats"     kernel/fs/ycfs.c
chk "disk usage numbers"                   "fss_valid"          include/kernel/fsstat.h
chk "time zones"                            "tz_civil"           user/src/tzone.h
chk "dialog text fields (LineEdit)"          "le_col_at"          user/src/lineedit.h
chk "dialog text fields in the desktop"       "fld_draw"           user/src/desktop.c
chk "dialog field menu (CMK_FIELD)"          "CMK_FIELD"          user/src/ctxmenu.h
chk "dialog field menu in the desktop"        "fm_dlg_field_at"    user/src/desktop.c
chk "dialog field polish (drag-select)"       "fld_drag_frame"     user/src/desktop.c
chk "batched delete in the kernel"            "ycfs_unlink_many"   kernel/fs/ycfs.c
chk "batched delete syscall format"           "unlinkv_split"      include/kernel/unlinkv.h
chk "batched delete in the file manager"      "ft_unlinkv_buf"     user/src/fs_tree.h
chk "folder sizes (walk)"                     "fsz_start"          user/src/foldersize.h
chk "folder sizes in the desktop"             "fm_fsz_update"      user/src/desktop.c
chk "folder size cache (Size column)"        "dc_pick"            user/src/dircache.h
chk "thumbnails in the desktop"              "fm_thumb_update"    user/src/desktop.c
chk "set the clock (kernel)"                 "rtc_write"          kernel/drivers/rtc.c
chk "set the clock (desktop)"                "sys_rtcset"         user/src/desktop.c
chk "held modifier keys (kernel)"            "keyboard_mods"      kernel/drivers/keyboard.c
chk "File Manager multi-select"              "fm_queue_pump"      user/src/desktop.c
chk "Shift+click in text fields"             "click_shift"        user/src/desktop.c
chk "persistent system log"                "syslog_tick"        kernel/arch/x86_64/syscall.c
chk "repair notification"                  "boot_note_check"    user/src/desktop.c
chk "UTF-8 text"                           "u8_step"            user/src/desktop.c
chk "Arabic display"                       "bd_line"            user/src/desktop.c
chk "keyboard layouts"                     "kb_typed"           user/src/desktop.c
chk "Arabic editing in fields"             "le_bidi"            user/src/lineedit.h
chk "atomic metadata"                      "tx_commit_record"   kernel/fs/ycfs.c
chk "quiet journal self test"              "replay_quiet"       kernel/fs/ycfs.c
chk "DMA test area in the journal"         "ycfs_dma_scratch_lba" kernel/arch/x86_64/kernel_main.c

# This script is only meant for a tree that has everything above. If the newest feature is
# missing, the tree is out of date (usually: an older archive was extracted) -- stop NOW
# instead of building something that silently lacks it.
if ! grep -q -- "ycfs_dma_scratch_lba" kernel/arch/x86_64/kernel_main.c 2>/dev/null || ! grep -q -- "replay_quiet" kernel/fs/ycfs.c 2>/dev/null || ! grep -q -- "tx_commit_record" kernel/fs/ycfs.c 2>/dev/null || ! grep -q -- "le_bidi" user/src/lineedit.h 2>/dev/null || [ ! -f user/src/langicon.h ] || ! grep -q -- "kb_typed" user/src/desktop.c 2>/dev/null || [ ! -f user/src/kblayout.h ] || [ ! -f user/src/kbmaps.h ] || ! grep -q -- "husage_scan" kernel/drivers/uhci.c 2>/dev/null || ! grep -q -- "bd_line" user/src/desktop.c 2>/dev/null || [ ! -f user/src/bidi.h ] || [ ! -f user/src/arfont.h ] || [ ! -f user/src/arshape.h ] || ! grep -q -- "u8_step" user/src/desktop.c 2>/dev/null || [ ! -f user/src/utf8.h ] || ! grep -q -- "syslog_tick" kernel/arch/x86_64/syscall.c 2>/dev/null || ! grep -q -- "boot_note_check" user/src/desktop.c 2>/dev/null || [ ! -f user/src/bootnote.h ] || ! grep -q -- "click_shift" user/src/desktop.c 2>/dev/null || ! grep -q -- "fm_queue_pump" user/src/desktop.c 2>/dev/null || [ ! -f user/src/msel.h ] || ! grep -q -- "rtc_write" kernel/drivers/rtc.c 2>/dev/null || [ ! -f user/src/clockset.h ] || ! grep -q -- "fm_thumb_update" user/src/desktop.c 2>/dev/null || [ ! -f user/src/thumbs.h ] || [ ! -f user/src/dircache.h ] || ! grep -q -- "npx_new_window" user/src/notepad.h 2>/dev/null || ! grep -q -- "clip_set" kernel/clipboard.c 2>/dev/null || ! grep -q -- "sched_yield_kernel" kernel/proc/sync.c 2>/dev/null || ! grep -q -- "xw_poll" user/src/xfer_proto.h 2>/dev/null || [ ! -f user/src/copyd.c ] || ! grep -q -- "sched_block" kernel/proc/scheduler.c 2>/dev/null || ! grep -q -- "npx_tr" user/src/notepad.h 2>/dev/null || ! grep -q -- "NPX_DBLCLICK_TICKS" user/src/notepad.h 2>/dev/null || ! grep -q -- "ts_classify_ctrl" user/src/termsel.h 2>/dev/null || ! grep -q -- "tmenu_open_for" user/src/desktop.c 2>/dev/null || ! grep -q -- "tmenu_open_notif" user/src/desktop.c 2>/dev/null || ! grep -q -- "cbp_open_panel" user/src/desktop.c 2>/dev/null || ! grep -q -- "tty_foreground" include/kernel/ttyfg.h 2>/dev/null || [ ! -f user/src/ticker.c ] || ! grep -q -- "ycfs_change_seq" kernel/fs/ycfs.c 2>/dev/null || ! grep -q -- "SYS_READDIR3" include/kernel/syscall.h 2>/dev/null || ! grep -q -- "fmz_size" user/src/fmtsize.h 2>/dev/null || ! grep -q -- "lib_classify" user/src/libclass.h 2>/dev/null || ! grep -q -- "li_step" user/src/libindex.h 2>/dev/null || ! grep -q -- "tcmd_fs" user/src/desktop.c 2>/dev/null || ! grep -q -- "ycfs_shutdown_prepare" kernel/fs/ycfs.c 2>/dev/null || ! grep -q -- "tc_syslog" user/src/desktop.c 2>/dev/null || ! grep -q -- "pmm_init_ex" kernel/mm/pmm.c 2>/dev/null || ! grep -q -- "hang_watch" kernel/proc/scheduler.c 2>/dev/null || ! grep -q -- "fmz_set_binary" user/src/fmtsize.h 2>/dev/null || ! grep -q -- "fmv_layout" user/src/fmview.h 2>/dev/null || ! grep -q -- "fm_click" user/src/desktop.c 2>/dev/null || ! grep -q -- "cs_import_v0" user/src/cfgstore.h 2>/dev/null || ! grep -q -- "wall_set" user/src/desktop.c 2>/dev/null || ! grep -q -- "tw_wrap" user/src/textwrap.h 2>/dev/null || ! grep -q -- "sv_hit" user/src/setview.h 2>/dev/null || ! grep -q -- "settings_page" user/src/desktop.c 2>/dev/null || ! grep -q -- "ch_layout" user/src/chooser.h 2>/dev/null || ! grep -q -- "open_picture_chooser" user/src/desktop.c 2>/dev/null || ! grep -q -- "cs_units_parse" user/src/cfgstore.h 2>/dev/null || ! grep -q -- "units_read_old" user/src/desktop.c 2>/dev/null || ! grep -q -- "ycfs_get_stats" kernel/fs/ycfs.c 2>/dev/null || ! grep -q -- "fss_valid" include/kernel/fsstat.h 2>/dev/null || ! grep -q -- "tz_civil" user/src/tzone.h 2>/dev/null || ! grep -q -- "tz_pick" user/src/desktop.c 2>/dev/null || ! grep -q -- "le_col_at" user/src/lineedit.h 2>/dev/null || ! grep -q -- "fld_draw" user/src/desktop.c 2>/dev/null || ! grep -q -- "CMK_FIELD" user/src/ctxmenu.h 2>/dev/null || ! grep -q -- "fm_dlg_field_at" user/src/desktop.c 2>/dev/null || ! grep -q -- "fld_drag_frame" user/src/desktop.c 2>/dev/null || ! grep -q -- "ycfs_unlink_many" kernel/fs/ycfs.c 2>/dev/null || ! grep -q -- "unlinkv_split" include/kernel/unlinkv.h 2>/dev/null || ! grep -q -- "ft_unlinkv_buf" user/src/fs_tree.h 2>/dev/null || ! grep -q -- "fsz_start" user/src/foldersize.h 2>/dev/null || ! grep -q -- "fm_fsz_update" user/src/desktop.c 2>/dev/null; then
  echo
  echo "*** Your source tree is OLDER than this script expects (no new Notepad / clipboard: user/src/notepad.h, user/src/textedit.h, kernel/clipboard.c, plus the earlier v14 files)."
  echo "    Extract the NEWEST archive over the repository first, then run this again:"
  echo "        ls -la ~/Downloads/youos_tree_v*.tar     # pick the highest version"
  echo "        tar -xf ~/Downloads/youos_fix_v28.tar"
  echo "    (a browser may have saved the new download as 'name (1).tar' next to an old one with the same name)"
  exit 1
fi

say "pre-flight: will the kernel link? (approximate check, needs only gcc)"
if [ -f tests/host/link_check.sh ]; then
  # A warning only: this is an approximation, and the real link in stage 3 is the authority.
  bash tests/host/link_check.sh || echo "  WARNING: the pre-check reported a problem (above). Continuing anyway; if the kernel link in stage 3 fails, that is why."
fi

say "1/6  userspace (make clean && make)"
( cd user && make clean >/dev/null && make 2>&1 | tail -3 ) || fail "userspace build"
for p in $PROGS; do [ -s "user/bin/$p" ] || fail "userspace build: user/bin/$p was not produced"; done
echo "  built: $PROGS"

say "2/6  initrd"
args=""; for p in $PROGS; do args="$args user/bin/$p"; done
python3 tools/mkinitrd.py iso/boot/initrd.img $args || fail "mkinitrd"
touch kernel/fs/initrd_blob.asm        # ninja does not track the initrd file itself

say "3/6  kernel (ninja)"
rm -f build/kernel/youos.elf           # so a stale one can never be mistaken for a fresh one
( cd build && ninja -t clean >/dev/null && ninja ) 2>&1 | tail -25 || true
[ -s build/kernel/youos.elf ] || fail "kernel build: build/kernel/youos.elf was NOT produced -- read the ninja output above for the first error"
echo "  kernel built: $(stat -c '%y' build/kernel/youos.elf | cut -c1-19)"

say "4/6  copy kernel into the ISO tree"
cp build/kernel/youos.elf iso/boot/youos.elf || fail "copy kernel"

say "5/6  ISO"
grub-mkrescue -o build/youos.iso iso 2>&1 | tail -2
[ -s build/youos.iso ] || fail "grub-mkrescue: build/youos.iso was not produced"

say "6/6  verify: is the desktop you just built really inside the kernel?"
python3 - << 'PY' || fail "verification"
import re, sys
desk = open("user/bin/desktop", "rb").read()
kern = open("iso/boot/youos.elf", "rb").read()
if desk in kern:
    print("  OK: the freshly built desktop (%d bytes) is embedded in iso/boot/youos.elf" % len(desk))
else:
    print("  *** the desktop binary you just built is NOT inside iso/boot/youos.elf"); sys.exit(1)
m = re.search(rb"\[desktop\] build ([A-Za-z]{3} +\d+ \d{4} \d\d:\d\d:\d\d)", desk)
print("  build stamp inside it:  %s" % (m.group(1).decode() if m else "(none -- the build-stamp patch is not applied)"))
PY
echo "  time now:               $(date '+%b %e %Y %H:%M:%S')"
echo
echo "Done. Boot it, and look for  '[desktop] build <that stamp>'  in the QEMU terminal."
