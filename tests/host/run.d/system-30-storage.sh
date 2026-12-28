# the filesystem: tools and the real kernel code
cd "$ROOT"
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
check "kernel: last_progress follows next in process_t (nothing the context switch uses moves)" "python3 -c \"import re,sys; t=open('\$ROOT/include/kernel/process.h').read(); i=t.index('} process_t;'); body=t[t.rindex('typedef struct process',0,i):i]; f=[l for l in body.split(chr(10)) if ';' in l and not l.strip().startswith(('/*','*'))]; sys.exit(0 if any('next;' in a and 'last_progress' in b for a,b in zip(f,f[1:])) else 1)\""
check "kernel: the storage lock and the descriptor table can be inspected for the report" "grep -q 'void storage_lock_info' \$ROOT/kernel/proc/sync.c && grep -q 'int vfs_open_count' \$ROOT/kernel/fs/vfs.c"
check "desktop: the settings, including the saved unit choice, are loaded once at start-up (cfg_load, then the splash step; no separate units loader)" "python3 -c \"t=open('\$DSK','rb').read().decode('latin-1'); import sys; sys.exit(0 if '    cfg_load();\\n    draw_loading_splash(200);\\n' in t else 1)\""
check "kernel: the boot screen prints what the recovery did (not just that it ran)" "grep -q 'say what was found, right here on the boot screen' \$ROOT/kernel/fs/ycfs.c && grep -q 'char rb\\[320\\];' \$ROOT/kernel/fs/ycfs.c && grep -q 'char rb\\[320\\];' \$ROOT/kernel/arch/x86_64/kernel_main.c"
check "desktop: the syslog command reads the whole log and shows its real tail (the old one showed lines 11-20 only)" "grep -aq 'tc_word(cmd,\"syslog\")){tc_syslog(tc_arg(cmd));return 1;}' \$DSK && ! grep -aq 'int start=lc>10?lc-10:0;' \$DSK && grep -aq 'else if(msll){tc_syslog(\"\");}' \$DSK"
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

echo "== write efficiency (what makes a write slow is the drive-cache flush: count those)"
truncate -s 64M perf.img; $Y mkfs perf.img --size 1G --yes >/dev/null
printf 'chunkfile /big.bin huge.bin 65536\n' > perf1.txt
w=$("$W/kh" perf.img script perf1.txt 2>&1 | grep -o 'flushes: [0-9]*' | grep -o '[0-9]*$')
[ "${w:-999999}" -lt 1500 ] && ok "20MB copy in 64KB chunks: $w drive-cache flushes (the slow part of a write; each chunk is one transaction)" || bad "20MB copy used ${w:-?} cache flushes (limit 1500)"
printf 'chunkfile /big1m.bin huge.bin 1048576\n' > perf3.txt
w=$("$W/kh" perf.img script perf3.txt 2>&1 | grep -o '[0-9]* writes' | grep -o '^[0-9]*')
[ "${w:-999999}" -lt 400 ] && ok "20MB copy in 1MB chunks: $w write commands (8KB chunks cost 12231)" || bad "20MB in 1MB chunks used ${w:-?} write commands (limit 400)"
for i in 1 2 3 4 5 6 7 8 9 10; do echo "chunkfile /s$i.bin tiny.bin 65536"; done > perf2.txt
w=$("$W/kh" perf.img script perf2.txt 2>&1 | grep -o '[0-9]* writes' | grep -o '^[0-9]*')
[ "${w:-999999}" -lt 400 ] && ok "10 small files: $w write commands (was 438)" || bad "10 small files used ${w:-?} write commands (limit 400)"
$Y fsck perf.img | tail -1 | grep -q OK && ok "fsck after the efficiency runs" || bad "fsck after efficiency runs"

echo "== ycfs.py fsck --repair (orphans -> /lost+found, leaks, bad counters, unclean journal)"
python3 "$ROOT/tests/host/repair_test.py" > repair.out 2>&1; rc=$?
grep -E "^  (ok|FAIL)" repair.out | sed 's/^  ok  /  ok    /' | sed 's/^  FAIL  /  FAIL  /'
[ $rc -eq 0 ] || { fails=$((fails+1)); }

echo "== block cache (small files: fewer disk reads, same contents)"
head -c 3000 /dev/urandom > bc.bin
{ echo "mkdir /ycfs/s"; for i in $(seq 1 100); do echo "chunkfile /s/f$i bc.bin 1048576"; done; echo "read /s/f57 bc.out"; for i in $(seq 1 100); do echo "unlink /ycfs/s/f$i"; done; } > bc.txt
bc_run(){ rm -f bc.img; truncate -s 64M bc.img; python3 "$ROOT/tools/ycfs.py" mkfs bc.img --size 1G --yes >/dev/null; "$W/kh" bc.img script bc.txt 2>&1; }
with=$(bc_run | grep -o '[0-9]* reads' | grep -o '^[0-9]*'); cmp -s bc.bin bc.out; same=$?
python3 "$ROOT/tools/ycfs.py" fsck bc.img | grep -q OK; clean=$?
without=$(NOCACHE=1 bc_run | grep -o '[0-9]* reads' | grep -o '^[0-9]*')
[ $same -eq 0 ] && [ $clean -eq 0 ] && [ "${with:-999999}" -lt $(( ${without:-0} / 4 )) ] && ok "100 small files copied and removed: $with disk reads with the cache, $without without" || bad "block cache (reads ${with:-?} of ${without:-?}, same=$same clean=$clean)"
check "kernel: the cache is given heap memory, and the link fails if variables reach 4 MB" "grep -q 'ycfs_cache_enable(kmalloc(' \$ROOT/kernel/arch/x86_64/kernel_main.c && grep -q 'ASSERT(_bss_end <= 0x400000' \$ROOT/kernel/linker.ld"
