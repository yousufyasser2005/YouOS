# YouOS C library (System lane)

For large programs, FFmpeg first. `include/` and `musl/` are from **musl 1.2.4** (MIT, `musl/COPYRIGHT`), copied
unmodified by `tools/vendor_musl.sh`; only the files in use, except maths, which is all of it. `youos/` is what sits underneath: output, errno,
locks, start and exit. The heap is `user/lib/heap.c`.

A program: compile with `$(LIBC_APP)` (floating point allowed), link `libc/youos/crt.o`, its objects, then
`libc/libyos.a` (see `bin/libctest` in `user/Makefile`). `main(argc, argv)`: `argv[1]` is the whole argument.

**There so far:** memory and strings, ctype, number parsing (`strtol`, `strtod`), `qsort`, `bsearch`, the
`printf` and `scanf` families (to stdout, stderr and strings), `errno`, `malloc` and aligned allocation, `exit`,
`abort`, all of `math.h` and `fenv.h` (no `complex.h`). **Not yet** (they fail at link time): files and directories,
time. No `-lm`: maths is in `libyos.a`.

**Maths:** errors are reported by floating point exceptions, not `errno`. Accuracy is musl's: `exp10` can be 3 units
in the last place off, and `acosh` returns a number for some arguments below 1.

**Limits:** `errno` is shared by all threads; only the C locale; no environment variables.
