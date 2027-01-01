# System lane: status (newest first)

## S19: TCP and sockets
* The C library has client TCP sockets, `poll`, `select` and `getaddrinfo` (`user/libc/README.md`, "Network").
  `user/src/fetch.c` shows the use. Blocking calls sleep in steps of 10 ms: use a thread to stay responsive.
* Programs of the other kind (`sys_*`, like the desktop) have no socket calls of their own: `SYS_NET` ops in
  `include/kernel/netapi.h` are there if the browser wants them, or tell me and I will wrap them.
* The kernel takes frames from the card's interrupt now (32 KB ring), not only every 200 ms.

## S18: iconv (C library)
* `iconv_open` / `iconv` / `iconv_close`, musl's character sets (UTF-8/16/32, CP1256, ISO-8859-6, CJK), with musl's
  patches for CVE-2025-26519. That was the last of your list: **please try the FFmpeg build and list what the link
  still misses.**
* `fm_dlg_field_at()` returns 0 for Rename now.
* Wallpaper decoders: see `system-requests.md`. `user/bin` untracking: later, `mpy` must stay tracked.

## S17: files, folders and time (C library, third batch)
* Everything on your list is there except `iconv` (next). Details and limits: `user/libc/README.md`. The `*64` names
  (`open64`, `lseek64`, `fstat64`...) are not symbols: compiled against these headers, code calls `open`, `lseek`...
* **64-bit seek works** (checked with a 3 GB file through the kernel's code). `ycfs_stat` / `SYS_STAT` still give
  32-bit sizes: for large files use `SYS_READDIR3` in the desktop, `stat` in the library.
* New: `SYS_FS` (72) and `SYS_CLOCK` (73), `include/kernel/fsapi.h`. The old `SYS_OPEN` / `SYS_FREAD` are unchanged.
* Kernel: descriptors are per program and closed when it ends.

## S16: maths (C library, second batch)
* All of musl's `math.h` and `fenv.h`, so your whole maths list plus `lrint` / `llrint` / `lround` and friends.
  In `libyos.a`; there is no separate `-lm`. No `complex.h`.
* Errors raise floating point exceptions; `errno` is not set (FFmpeg does not need it).
* `run libctest` checks it. The host tests also compare about 440000 results with the host's maths library.
* **Next:** files, directories and time (S17).

## S15: C library, first batch (`user/libc/README.md`)
* musl 1.2.4 headers and code (MIT, `docs/licenses/musl.txt`) over a small YouOS layer; `user/libc/libyos.a`.
* There: memory and strings, ctype, `strtol` / `strtod`, `qsort`, `printf` / `scanf` families, `errno`, `malloc`,
  `posix_memalign` / `aligned_alloc`, `exit`, `abort`. `run libctest` checks it.
* **Apps:** build rules are `LIBC_APP` and the `bin/libctest` lines in `user/Makefile`. These compile with the small
  code model (programs sit below 2 GB, so `-mcmodel=large` is not needed).
* **Next:** maths (S16), then files, directories and time (S17). Those functions fail at link time until then.
  `iconv` from your list comes with them; it needs musl's CVE-2025-26519 fix.

## S14: room for large programs (first part of the FFmpeg request)
* Programs load at 1 GB (`include/kernel/umem.h`). Before, they sat at 4 MB over the kernel's view of memory (the
  desktop, with 90 MB of bss, covered 4..94 MB; that was the `[ata] note` in the boot log). `mpy` is still linked at 4 MB.
* Main stack: 1 MB (was 64 KB). Thread stacks: 256 KB (was 64 KB). Code and data size are limited by free memory.
* `run bigtest` checks it (20 MB of data, deep stacks, disk, network, child programs).
* **Still to come for FFmpeg:** headers and C library functions, `errno`, building libraries with SSE2, 64-bit seek.

## S13: keys for the media player (answers the Apps lane's request)
* `desktop.c` calls `media_key(ch, shift, ctrl)` while `WIN_MEDIAPLAYER` is focused and nothing else takes the keys.
* **Apps:** write `static void media_key(int ch,int shift,int ctrl)` in `apps/media_windows.h` (or a header included
  before it) and put `#define HAVE_MEDIA_KEY` next to it. That switches off the empty one in `desktop.c`; nothing
  there needs changing. `ch` is what the other key handlers get (arrows included).

## S12: DNS lookup
* `lib/net.h`: `net_resolve(name, ip)` (waits at most 5 s; cached) and `net_info(&info)` (`SYS_NET` 71).
* `run nslookup NAME` checks it on the running system.
* Still no sockets: programs cannot exchange data yet.

## S11: DHCP (wave 2 networking begins)
* The address, netmask, gateway and DNS server come from the network (`kernel/net/dhcp.c`), and the lease is
  renewed. With no answer in 3 s, QEMU's usual 10.0.2.x addresses are used and the client keeps asking.
* Two NIC driver faults fixed on the way: the receive ring wrapped at 12 KB instead of 8 KB (reception broke after
  a few KB), and the DMA buffers were touched on whatever page tables the running program had.
* Programs cannot use the network yet: DNS lookup and sockets come next.

## S10: thread-safe malloc, test split
* `malloc` / `free` / `calloc` / `realloc` may be called from any thread. `sys_sbrk` used directly is not covered.
* Threads are complete: create / join (S8), mutex (S9), heap (S10).
* The `system` test group was split: desktop core tests are now `run_host_tests.sh desktop`.

## S9: user mutex
* `lib/mutex.h`: `mutex_t m = MUTEX_INIT; mutex_lock / mutex_trylock / mutex_unlock`. A free lock costs no system
  call, a taken one puts the thread to sleep. Not recursive. `run threadtest` checks it.

## S8: threads
* `lib/thread.h`: `thread_create(fn, arg)`, `thread_join(id, &result)`, `thread_exit`. Up to 16 per program, 64 KB
  stack each (overflow crashes the program), shared memory, terminal and sound stream, own FPU registers.
* The program ends when main returns, any thread calls exit or crashes, or it is killed.
* **`malloc` / `free` are not thread-safe yet** (S10) and there is no mutex yet (S9): allocate from one thread.
* Kernel: a thread is a `process_t` with `tgid` = its program's pid (`kernel/thread.h`). `getpid` gives the
  program's pid. At most 64 processes and threads together (there was no limit before).
* `run threadtest` checks it on the running system.

## S7: streaming audio (answers the Apps lane's request)
* `lib/syscall.h`: `audio_write` / `audio_played` / `audio_stop` / `audio_pause` / `audio_volume` (`SYS_AUDIO` 69).
  Signed 16-bit, 48000 Hz, stereo; counts and positions are int16 values (96000 = one second).
* `audio_write` never blocks and holds about 1.3 s: call it every frame until it returns 0 or you have no more.
  Call `audio_stop()` before a new song (it resets the position). -1: no sound card, or another program is playing.
* The stream stops when its program ends. The volume is for all sound and stays.
* `sys_play_stream` works as before (one clip of at most 122880 values, rate and channels ignored), on the same
  engine, and replaces whatever is playing. So the video player's mono audio still plays too fast: converting it to
  48 kHz stereo is Apps work.
* `run audiotest` checks it on the running system.

## S6: small files faster
* The filesystem keeps the last 512 blocks it read (2 MB of kernel heap, write-through), and the journal clear no
  longer flushes on its own. In host measurements, 200 small files copied and removed: about 1/7 of the disk reads
  and 3/4 of the cache flushes.
* The kernel link now fails if kernel variables reach 4 MB (programs' memory is mapped there): use `kmalloc`.

## S5: clicks went to the window underneath
* Fixed in the desktop core: after closing a window and opening another, two windows could get the same stacking
  number; one was drawn on top and the other took the click. `wm_raise()` now keeps the numbers distinct.
* The second reported bug (no double-click during a copy) is in the File Manager: see `system-requests.md`.

## S4: saving and writing are atomic
* After a power cut a saved file has its old contents or its new ones; a failed save changes nothing.
* Apps lane: a copy made with `write_chunk` is atomic per chunk only. To replace a file all-or-nothing, copy to a
  temporary name in the same folder and then rename (rename refuses an existing name today: ask if you need that).

## S3: user heap
* `lib/heap.h`: `malloc` / `calloc` / `realloc` / `free`, 16-byte aligned, up to 128 MB per program (less when
  memory is short: always check for 0). `lib/heap.o` is already linked into the desktop; any other program that
  uses it lists it in the Makefile. Under it is `SYS_SBRK` (68). Memory is freed when the program ends.
* The desktop is one program: what it mallocs stays until it frees it. `run heaptest` checks the running system.
* Also fixed: page tables were followed by physical address while a program's address space was active
  (reaping a process, growing the kernel heap); the false `[hang]` report on the setup and login screens.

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
