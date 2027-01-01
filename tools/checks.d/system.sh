# rebuild.sh source-tree checks of the system lane (only that lane edits this file).
#   chk "what" "text that must be there" file...     have file
# "$DESK" = desktop.c and the apps/ files, for code that may sit in either.
chk 'rtc (real clock)'                                   SYS_RTC                          include/kernel/syscall.h
chk 'seek (fseek/fsize)'                                 SYS_FSEEK                        include/kernel/syscall.h
chk 'ycfs v2 (big files/disks)'                          dindirect                        include/kernel/ycfs.h
chk 'fileops (chunked write syscall)'                    SYS_SAVECHUNK                    include/kernel/syscall.h
chk 'window slots fix (wm_close)'                        wm_close                         "${DESK[@]}"
chk 'build stamp'                                        YOUOS_BUILD                      "${DESK[@]}"
chk 'ATA WRITE MULTIPLE (fast writes)'                   ata_write_multi                  kernel/drivers/ata.c
chk 'ATA bus-master DMA writes'                          ata_write_dma                    kernel/drivers/ata.c
chk 'serial-only diagnostics (DBGLOG)'                   sys_dbglog                       user/lib/syscall.h
chk 'disk timing counters ([ata] lines)'                 ata_stats_take                   kernel/drivers/ata.c
chk 'DMA/PIO path report + [slow] lines'                 ata_log_dma_fallback             kernel/drivers/ata.c
chk 'DMA paced wait + timing log'                        ata_dma_timeout_cycles           kernel/drivers/ata.c
chk 'DMA stall recovery + state dump'                    ata_dma_attempt                  kernel/drivers/ata.c
chk 'DMA uses boot-verified addresses'                   ata_phys_buf                     kernel/drivers/ata.c
chk 'DMA reads + deferred data flush'                    ata_write_sectors_nf             kernel/drivers/ata.c
chk 'sleeping locks + blocking I/O'                      sched_block                      kernel/proc/scheduler.c
chk 'interrupt-driven disk waits'                        ata_irq_init                     kernel/drivers/ata.c
chk 'fair storage lock'                                  sched_yield_kernel               kernel/proc/sync.c
chk 'system clipboard + key events'                      clip_set                         kernel/clipboard.c
chk 'terminal clipboard (select/copy/paste/Ctrl keys)'   ts_classify_ctrl                 user/src/termsel.h
chk 'terminals wired into the desktop'                   term_paste_pump                  "${DESK[@]}"
chk 'right-click text menu (Copy/Paste/...)'             cm_build                         user/src/ctxmenu.h
chk 'right-click menu wired into desktop'                tmenu_open_for                   "${DESK[@]}"
chk 'notification menu (Copy/Dismiss/Clear)'             nl_row_at                        user/src/notiflist.h
chk 'notification menu wired into desktop'               tmenu_open_notif                 "${DESK[@]}"
chk 'clipboard history (store + panel)'                  cbh_add                          user/src/cliphist.h
chk 'clipboard history wired into desktop'               cbp_open_panel                   "${DESK[@]}"
chk 'terminal foreground jobs (Ctrl+C stops a program)'  tty_foreground                   include/kernel/ttyfg.h
chk 'run command + ticker program'                       cmd_run                          user/src/shell.c
chk 'file times + change counter (kernel)'               ycfs_change_seq                  kernel/fs/ycfs.c
chk 'extended directory listing syscall'                 SYS_READDIR3                     include/kernel/syscall.h
chk 'crash recovery at boot (kernel)'                    ycfs_shutdown_prepare            kernel/fs/ycfs.c
chk 'syslog command shows the real tail'                 tc_syslog                        "${DESK[@]}"
chk 'memory manager measures the kernel'                 pmm_init_ex                      kernel/mm/pmm.c
chk 'freeze detective'                                   hang_watch                       kernel/proc/scheduler.c
chk 'versioned settings store (yos.conf)'                cs_import_v0                     user/src/cfgstore.h
chk 'notification text wraps'                            tw_wrap                          user/src/textwrap.h
chk 'units in yos.conf'                                  cs_units_parse                   user/src/cfgstore.h
chk 'disk usage (SYS_FSSTAT)'                            ycfs_get_stats                   kernel/fs/ycfs.c
chk 'disk usage numbers'                                 fss_valid                        include/kernel/fsstat.h
chk 'dialog text fields (LineEdit)'                      le_col_at                        user/src/lineedit.h
chk 'dialog field menu (CMK_FIELD)'                      CMK_FIELD                        user/src/ctxmenu.h
chk 'batched delete in the kernel'                       ycfs_unlink_many                 kernel/fs/ycfs.c
chk 'batched delete syscall format'                      unlinkv_split                    include/kernel/unlinkv.h
chk 'set the clock (kernel)'                             rtc_write                        kernel/drivers/rtc.c
chk 'set the clock (desktop)'                            sys_rtcset                       "${DESK[@]}"
chk 'held modifier keys (kernel)'                        keyboard_mods                    kernel/drivers/keyboard.c
chk 'Shift+click in text fields'                         click_shift                      "${DESK[@]}"
chk 'persistent system log'                              syslog_tick                      kernel/arch/x86_64/syscall.c
chk 'repair notification'                                boot_note_check                  "${DESK[@]}"
chk 'UTF-8 text'                                         u8_step                          "${DESK[@]}"
chk 'Arabic display'                                     bd_line                          "${DESK[@]}"
chk 'keyboard layouts'                                   kb_typed                         "${DESK[@]}"
chk 'Arabic editing in fields'                           le_bidi                          user/src/lineedit.h
chk 'atomic metadata'                                    tx_commit_record                 kernel/fs/ycfs.c
chk 'quiet journal self test'                            replay_quiet                     kernel/fs/ycfs.c
chk 'DMA test area in the journal'                       ycfs_dma_scratch_lba             kernel/arch/x86_64/kernel_main.c
chk husage_scan                                          husage_scan                      kernel/drivers/uhci.c
chk tcmd_fs                                              tcmd_fs                          "${DESK[@]}"
chk tz_pick                                              tz_pick                          "${DESK[@]}"
have user/src/langicon.h
have user/src/kblayout.h
have user/src/kbmaps.h
have user/src/bidi.h
have user/src/arfont.h
have user/src/arshape.h
have user/src/utf8.h
have user/src/bootnote.h
have user/src/ticker.c
chk  'FPU / SSE state per process'                      fpu_restore                      kernel/proc/scheduler.c
have include/kernel/fpu.h
have user/src/fputest.c
chk  'user heap (SYS_SBRK)'                             SYS_SBRK                         include/kernel/syscall.h
have kernel/mm/uheap.c
have user/lib/heap.c
have user/src/heaptest.c
chk  'sound stream (SYS_AUDIO)'                          SYS_AUDIO                        include/kernel/syscall.h
have user/src/audiotest.c
chk  'threads (SYS_THREAD)'                              SYS_THREAD                       include/kernel/syscall.h
have kernel/proc/thread.c
have user/lib/thread.h
have user/src/threadtest.c
chk  'user mutex (THREAD_WAIT)'                          THREAD_WAIT                      include/kernel/syscall.h
have user/lib/mutex.h
chk  'DHCP client'                                       dhcp_start                       kernel/arch/x86_64/kernel_main.c
have kernel/net/dhcp.c
chk  'DNS lookup (SYS_NET)'                              SYS_NET                          include/kernel/syscall.h
have kernel/net/dns.c
have user/src/nslookup.c
chk  'media player keys'                                 'media_key((int)ch'              user/src/desktop.c
chk  'programs load at 1 GB'                             USER_PROGRAM_BASE                include/kernel/umem.h
have user/src/bigtest.c
chk  'C library'                                         __yos_start                      user/libc/youos/runtime.c
have user/libc/include/stdio.h
have user/src/libctest.c
chk  'C library maths'                                   LIBC_S                           user/Makefile
have user/libc/musl/src/math/pow.c
have user/libc/musl/src/fenv/fenv.s
chk  'C library files: the kernel call'                  'SYS_FS  '                       include/kernel/syscall.h
chk  'C library files: closed when the program ends'     'fs_release(child->pid)'         kernel/proc/scheduler.c
have kernel/fs/fsapi.c
have user/libc/youos/files.c
have user/libc/youos/time.c
chk  'TCP: timers run'                                   'tcp_tick(irq_get_ticks());'     kernel/net/arp.c
chk  'TCP: closed when the program ends'                 'tcp_release(child->pid)'        kernel/proc/scheduler.c
have user/libc/youos/socket.c
have user/src/fetch.c
chk  'C library iconv: the CVE-2025-26519 fix'          'if (k>4) goto ilseq;'          user/libc/musl/src/locale/iconv.c
