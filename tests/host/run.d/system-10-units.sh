# drivers, locks and small shared modules
cd "$ROOT"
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
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/cfgstore_test" tests/host/cfgstore_test.c || { echo "cfgstore test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/cfgstore_test" > "$W/cfgstore.out" 2>&1; rc=$?; grep -c '^  ok' "$W/cfgstore.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "versioned settings store (key=value text, unknown keys kept, tolerant reader, migration from the old yos.cfg blob)" || { grep -E "FAIL|ERROR|runtime" "$W/cfgstore.out" | head; bad "versioned settings store"; }
gcc -g -O1 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined -I . -o "$W/textwrap_test" tests/host/textwrap_test.c || { echo "textwrap test build failed"; exit 1; }
ASAN_OPTIONS=detect_leaks=0 "$W/textwrap_test" > "$W/textwrap.out" 2>&1; rc=$?; grep -c '^  ok' "$W/textwrap.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "notification word wrap (examples, exact fits, truncation, 4000 random texts)" || { grep -E "FAIL|ERROR|runtime" "$W/textwrap.out" | head; bad "notification word wrap"; }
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

echo "== FPU / SSE state (kernel/fpu.h, fputest)"
gcc -O2 -Wall -Wextra -I include -I . -o "$W/fpu_test" tests/host/fpu_test.c || { echo "fpu test build failed"; exit 1; }
"$W/fpu_test" > "$W/fpu.out" 2>&1; rc=$?; grep -c '^  ok' "$W/fpu.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "FPU / SSE save, restore and clean start" || { cat "$W/fpu.out"; bad "FPU / SSE state"; }
check "kernel: every switch saves the old process's FPU state and restores the next one's, before switch_context" "awk '/^ *fpu_save\(old->fpu_state\);/{a=NR} /^ *fpu_restore\(next->fpu_state\);/{b=NR} /^ *switch_context\(&old->context/{c=NR} END{exit !(a&&b==a+1&&c>b)}' kernel/proc/scheduler.c && grep -q 'fpu_cpu_init();' kernel/proc/scheduler.c && [ \$(grep -c 'fpu_state_new();' kernel/proc/scheduler.c) -eq 3 ]"
check "kernel: built so that it cannot use the FPU / SSE registers itself" "grep -q \"'-mgeneral-regs-only'\" kernel/meson.build"
check "kernel: all C sources still compile with -mgeneral-regs-only" "for f in \$(grep -oE \"'[a-z0-9_/]+\\.c'\" kernel/meson.build | tr -d \"'\"); do gcc -fsyntax-only -ffreestanding -mno-red-zone -mgeneral-regs-only -w -I include kernel/\$f || exit 1; done"
check "userspace: fputest builds with SSE and needs no libc" "( cd user/src && gcc \$(echo \"\$UF\" | sed 's/-mno-sse2//; s/-mno-sse//') -c fputest.c -o \$W/fpt.o && [ -z \"\$(nm -u \$W/fpt.o)\" ] )"

echo "== user heap (kernel/mm/uheap.c, user/lib/heap.c)"
for t in uheap heap; do
    gcc -g -O1 -Wall -fsanitize=address,undefined -fno-sanitize-recover=undefined -I include -I . -o "$W/${t}_test" tests/host/${t}_test.c || { echo "$t test build failed"; exit 1; }
    "$W/${t}_test" > "$W/$t.out" 2>&1; rc=$?; grep -c '^  ok' "$W/$t.out" | sed 's/^/  checks passed: /'
    [ $rc -eq 0 ] && ok "user heap: $t" || { grep -v '^  ok' "$W/$t.out" | head; bad "user heap: $t"; }
done
check "kernel: page tables are only touched on the kernel's own tables (reaping, kernel heap growth)" "grep -q 'kspace_t k = kspace_enter();' kernel/proc/scheduler.c && grep -q 'kspace_leave(k);' kernel/proc/scheduler.c && grep -q 'heap_expand_in_kernel_space(bytes);' kernel/mm/heap.c"
check "userspace: heap.c and heaptest.c need no libc" "( cd user && for f in lib/heap.c src/heaptest.c; do gcc \$UF -c \$f -o \$W/h_\$(basename \$f .c).o || exit 1; done && ld -r \$W/h_heap.o \$W/h_heaptest.o -o \$W/h_all.o && [ -z \"\$(nm -u \$W/h_all.o)\" ] )"

echo "== sound stream (real ac97.c against a mock of QEMU's AC97)"
gcc -g -O1 -Wall -fsanitize=address,undefined -fno-sanitize-recover=undefined -I include -o "$W/ac97_test" tests/host/ac97_test.c || { echo "ac97 test build failed"; exit 1; }
"$W/ac97_test" > "$W/ac97.out" 2>&1; rc=$?; grep -c '^  ok' "$W/ac97.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "sound stream" || { grep -E "FAIL|ERROR|runtime" "$W/ac97.out" | head; bad "sound stream"; }

echo "== threads (real thread.c against a mock scheduler)"
gcc -g -O1 -Wall -fsanitize=address,undefined -fno-sanitize-recover=undefined -I include -o "$W/thread_test" tests/host/thread_test.c kernel/proc/thread.c || { echo "thread test build failed"; exit 1; }
"$W/thread_test" > "$W/thread.out" 2>&1; rc=$?; grep -c '^  ok' "$W/thread.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "threads" || { grep -E "FAIL|ERROR|runtime" "$W/thread.out" | head; bad "threads"; }
check "kernel: a switch compares with the page tables actually loaded" "grep -q 'if (next->as.pml4_phys != (cr3 & PTE_ADDR_MASK)) {' kernel/proc/scheduler.c"

echo "== user mutex (real lib/mutex.h with real threads)"
gcc -O2 -Wall -pthread -o "$W/mutex_test" tests/host/mutex_test.c || { echo "mutex test build failed"; exit 1; }
timeout 60 "$W/mutex_test" > "$W/mutex.out" 2>&1; rc=$?; grep -c '^  ok' "$W/mutex.out" | sed 's/^/  checks passed: /'
[ $rc -eq 0 ] && ok "user mutex" || { grep FAIL "$W/mutex.out" | head; bad "user mutex"; }

echo "== network (real rtl8139.c against a mock card, real dhcp.c and dns.c against mock servers)"
gcc -g -w -I include -o "$W/rtl_test" tests/host/rtl8139_test.c || { echo "rtl8139 test build failed"; exit 1; }
gcc -g -Wall -fsanitize=address,undefined -fno-sanitize-recover=undefined -I include -o "$W/dhcp_test" tests/host/dhcp_test.c kernel/net/dhcp.c || { echo "dhcp test build failed"; exit 1; }
gcc -g -Wall -fsanitize=address,undefined -fno-sanitize-recover=undefined -I include -o "$W/dns_test" tests/host/dns_test.c kernel/net/dns.c || { echo "dns test build failed"; exit 1; }
for t in rtl dhcp dns; do
    "$W/${t}_test" > "$W/$t.out" 2>&1; rc=$?; grep -c '^  ok' "$W/$t.out" | sed 's/^/  checks passed: /'
    [ $rc -eq 0 ] && ok "network: $t" || { grep -v '^  ok' "$W/$t.out" | head; bad "network: $t"; }
done

echo "== C library (user/libc: the same checks as the host's C library passes)"
sh tests/host/libc_test.sh "$W" > "$W/libc.out" 2>&1 && ok "C library" || { grep -E "FAIL|error|undefined|disagrees|stopped" "$W/libc.out" | head; bad "C library"; }

echo "== SYS_FS (kernel/fs/fsapi.c on a real ycfs.c): descriptors, gaps, names, limits, permissions"
truncate -s 1M "$W/fsapi.img" && python3 tools/ycfs.py mkfs "$W/fsapi.img" --size 200M --yes >/dev/null \
  && gcc -g -w -fsanitize=address,undefined -I include -o "$W/fsapi" tests/host/fsapi_test.c kernel/fs/ycfs.c kernel/fs/fsapi.c \
  && "$W/fsapi" "$W/fsapi.img" > "$W/fsapi.out" 2>&1 && python3 tools/ycfs.py fsck "$W/fsapi.img" >> "$W/fsapi.out" 2>&1 \
  && ok "file calls, then fsck" || { grep -E "FAIL|error" "$W/fsapi.out" | head; bad "file calls"; }

echo "== TCP (the real tcp.c against a scripted peer, and transfers over a link that loses and reorders)"
gcc -g -Wall -fsanitize=address,undefined -fno-sanitize-recover=undefined -I include -o "$W/tcp_test" tests/host/tcp_test.c kernel/net/tcp.c \
  && timeout 200 "$W/tcp_test" > "$W/tcp.out" 2>&1 && ok "TCP" || { grep -E "FAIL|ERROR|error" "$W/tcp.out" | head; bad "TCP"; }
