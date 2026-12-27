# System lane: status (newest first)

## S2: float / double for user programs (FPU / SSE state)
* Each process has its own x87 / SSE registers (saved and restored at every switch). SSE2 only, no AVX.
* Apps lane: name a file `*_fp.c` (in `user/src/apps/`, `media/` or `browser/`) and the Makefile builds it
  with SSE2. Call it with integers and pointers only; other files are still built without SSE, so keep
  `float` / `double` out of the headers they share. This unblocks MP3 and FLAC.
* `run fputest` in a terminal window checks it on the running system.

## S1: wave 0, prepare the split
* Apps moved from `desktop.c` into `user/src/apps/` (pure moves; expanded source identical).
* Tests split into `system` and `apps` groups; `rebuild.sh` checks split into `tools/checks.d/`.
* Syscall table uses `[SYS_X] = sys_x`; the Makefile picks up files in the lane folders.
* The Apps lane can start wave 1 once S1 is pushed.
