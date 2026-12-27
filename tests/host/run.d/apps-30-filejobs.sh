# file manager copy / move / delete on the real filesystem
cd "$ROOT"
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
