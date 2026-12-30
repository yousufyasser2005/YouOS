# YouOS C library (System lane)

For large programs, FFmpeg first. `include/` and `musl/` are from **musl 1.2.4** (MIT, `musl/COPYRIGHT`), copied
unmodified by `tools/vendor_musl.sh`; only the files in use. `youos/` is what sits underneath: output, errno,
locks, start and exit. The heap is `user/lib/heap.c`.

A program: compile with `$(LIBC_APP)` (floating point allowed), link `libc/youos/crt.o`, its objects, then
`libc/libyos.a` (see `bin/libctest` in `user/Makefile`). `main(argc, argv)`: `argv[1]` is the whole argument.

**There so far:** memory and strings, ctype, number parsing (`strtol`, `strtod`), `qsort`, `bsearch`, the
`printf` and `scanf` families (to stdout, stderr and strings), `errno`, `malloc` and aligned allocation, `exit`,
`abort`. **Not yet** (they fail at link time): maths, files and directories, time.

**Limits:** `errno` is shared by all threads; only the C locale; no environment variables.
