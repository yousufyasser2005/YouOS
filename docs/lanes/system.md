# System lane: status (newest first)

## S1: wave 0, prepare the split
* Apps moved from `desktop.c` into `user/src/apps/` (pure moves; expanded source identical).
* Tests split into `system` and `apps` groups; `rebuild.sh` checks split into `tools/checks.d/`.
* Syscall table uses `[SYS_X] = sys_x`; the Makefile picks up files in the lane folders.
* The Apps lane can start wave 1 once S1 is pushed.
