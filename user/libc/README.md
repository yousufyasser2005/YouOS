# YouOS C library (System lane)

For large programs, FFmpeg first. `include/` and `musl/` are from **musl 1.2.4** (MIT, `musl/COPYRIGHT`), copied
unmodified by `tools/vendor_musl.sh`; only the files in use, except maths, which is all of it. `youos/` is what sits underneath: output, errno,
locks, start and exit. The heap is `user/lib/heap.c`.

A program: compile with `$(LIBC_APP)` (floating point allowed), link `libc/youos/crt.o`, its objects, then
`libc/libyos.a` (see `bin/libctest` in `user/Makefile`). `main(argc, argv)`: `argv[1]` is the whole argument.

**There so far:** memory and strings, ctype, number parsing (`strtol`, `strtod`), `qsort`, `bsearch`, the
`printf` and `scanf` families (to stdout, stderr and strings), `errno`, `malloc` and aligned allocation, `exit`,
`abort`, all of `math.h` and `fenv.h` (no `complex.h`; no `-lm`, it is in `libyos.a`), files and folders (`open`,
`read`, `write`, `lseek`, `stat`, `opendir`, `mkstemp`..., `fopen` and the rest of `stdio`, `stdin`), clocks, sleeping,
`time.h`, `iconv`, and TCP sockets (`socket`, `connect`, `send`, `recv`, `poll`, `select`, `getaddrinfo`).

**Files** are on `/ycfs` only; a name without a leading `/` starts there (there is no current folder). Up to 32 open
per program, 55 characters a name, 4 GB a file. `rename` does not replace an existing name (`EEXIST`). `readdir`
does not list `.` and `..`. A file deleted while open answers `EIO`. Every `write` is on the disk when it returns,
so write in large pieces (streams use 32 KB buffers).

**Network:** IPv4 TCP, client side: no `bind` / `listen` / `accept`, no UDP sockets. Up to 8 connections in the whole
system, 32 KB of buffer each way. Socket descriptors start at 512. No `MSG_PEEK`, no TLS. `run fetch <address>` is a
small example.

**Time:** the clock is UTC to the second (10 ms steps between); `localtime` uses the desktop's time zone.

**Maths:** errors are reported by floating point exceptions, not `errno`. Accuracy is musl's: `exp10` can be 3 units
in the last place off, and `acosh` returns a number for some arguments below 1.

**Limits:** `errno` is shared by all threads; only the C locale; no environment variables.
