CC      = x86_64-elf-gcc
NASM    = nasm
LD      = x86_64-elf-ld

CFLAGS  = -ffreestanding -fno-stack-protector -mno-red-zone \
          -mno-mmx -mno-sse -mno-sse2 -O2 -nostdlib \
          -fno-pic -mcmodel=large

LDFLAGS = -T user.ld -nostdlib

# Code that uses float / double is opt-in: a lane file named *_fp.c is built with SSE2 (no AVX). Call it from
# the rest of the program with integers and pointers only: the other files cannot pass or return a float.
FPFLAGS = $(filter-out -mno-sse -mno-sse2,$(CFLAGS))
%_fp.o: CFLAGS := $(FPFLAGS)

CRT0    = lib/crt0.o

# The lanes' own folders: a new .c or .h there is picked up without editing this file.
LANE_DIRS = src/apps src/media src/browser
APP_C     = $(wildcard $(LANE_DIRS:%=%/*.c))
APP_O     = $(APP_C:.c=.o)
# The desktop is rebuilt when any header it can include has changed.
DESK_H    = $(wildcard src/*.h $(LANE_DIRS:%=%/*.h) lib/*.h ../include/kernel/*.h)
PROGS   = hello cat shell fbtest desktop mpy crashtest exectest spawntest iotest seektest schedtest copyd ticker fputest heaptest audiotest threadtest nslookup bigtest libctest fetch

all: $(PROGS:%=bin/%)

bin/:
	mkdir -p bin

lib/crt0.o: lib/crt0.asm
	$(NASM) -f elf64 $< -o $@

bin/hello: src/hello.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/hello.o: src/hello.c
	$(CC) $(CFLAGS) -c $< -o $@

bin/crashtest: src/crashtest.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/crashtest.o: src/crashtest.c
	$(CC) $(CFLAGS) -c $< -o $@

bin/exectest: src/exectest.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/exectest.o: src/exectest.c
	$(CC) $(CFLAGS) -c $< -o $@

bin/spawntest: src/spawntest.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/spawntest.o: src/spawntest.c
	$(CC) $(CFLAGS) -c $< -o $@

bin/seektest: src/seektest.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/seektest.o: src/seektest.c
	$(CC) $(CFLAGS) -c $< -o $@

bin/iotest: src/iotest.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/iotest.o: src/iotest.c
	$(CC) $(CFLAGS) -c $< -o $@

bin/schedtest: src/schedtest.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/schedtest.o: src/schedtest.c
	$(CC) $(CFLAGS) -c $< -o $@

bin/ticker: src/ticker.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/ticker.o: src/ticker.c
	$(CC) $(CFLAGS) -c $< -o $@

bin/fputest: src/fputest.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/fputest.o: CFLAGS := $(FPFLAGS)
src/fputest.o: src/fputest.c src/fputest.h
	$(CC) $(CFLAGS) -c $< -o $@

bin/heaptest: src/heaptest.o lib/heap.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) src/heaptest.o lib/heap.o -o $@

src/heaptest.o: src/heaptest.c lib/heap.h lib/syscall.h
	$(CC) $(CFLAGS) -c $< -o $@

lib/heap.o: lib/heap.c lib/heap.h lib/syscall.h lib/mutex.h
	$(CC) $(CFLAGS) -c $< -o $@

bin/audiotest: src/audiotest.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/audiotest.o: src/audiotest.c lib/syscall.h
	$(CC) $(CFLAGS) -c $< -o $@

bin/threadtest: src/threadtest.o lib/heap.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) src/threadtest.o lib/heap.o -o $@

src/threadtest.o: src/threadtest.c lib/syscall.h lib/thread.h lib/mutex.h lib/heap.h
	$(CC) $(CFLAGS) -c $< -o $@

bin/nslookup: src/nslookup.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/nslookup.o: src/nslookup.c lib/syscall.h lib/net.h ../include/kernel/netapi.h
	$(CC) $(CFLAGS) -c $< -o $@

bin/bigtest: src/bigtest.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/bigtest.o: src/bigtest.c lib/syscall.h lib/thread.h lib/net.h
	$(CC) $(CFLAGS) -c $< -o $@

# ---- the C library (libc/README.md), for large programs ----
LIBC_GCC   = -ffreestanding -fno-stack-protector -fno-pic -O2 -fno-asynchronous-unwind-tables -nostdinc
LIBC_OWN   = $(LIBC_GCC) -fno-builtin -fno-tree-loop-distribute-patterns -frounding-math -fno-strict-aliasing -std=c99 -D_XOPEN_SOURCE=700 -w \
             -Ilibc/youos/arch -Ilibc/musl/arch/x86_64 -Ilibc/musl/arch/generic -Ilibc/musl/src/include \
             -Ilibc/musl/src/internal -Ilibc/musl/private -Ilibc/include -Ilib -Ilibc/youos
# for programs built on it (floating point allowed)
LIBC_APP   = $(LIBC_GCC) -isystem libc/include -Ilib
LIBC_C     = $(wildcard libc/musl/src/*/*.c libc/youos/*.c)
LIBC_S     = $(wildcard libc/musl/src/*/*.s)
LIBC_O     = $(LIBC_C:.c=.o) $(LIBC_S:.s=.o) libc/heap.o
AR         = x86_64-elf-ar

libc/%.o: libc/%.c libc/youos/sys.h ../include/kernel/fsapi.h ../include/kernel/netapi.h
	$(CC) $(LIBC_OWN) -c $< -o $@

libc/%.o: libc/%.s
	$(CC) -c $< -o $@

libc/heap.o: lib/heap.c lib/heap.h lib/mutex.h lib/syscall.h libc/youos/sys.h
	$(CC) $(LIBC_OWN) -std=gnu11 -include libc/youos/sys.h '-DHEAP_SBRK(d)=__yos_sbrk(d)' -c $< -o $@

libc/youos/crt.o: libc/youos/crt.asm
	$(NASM) -f elf64 $< -o $@

libc/libyos.a: $(LIBC_O)
	rm -f $@
	$(AR) rcs $@ $(LIBC_O)

bin/fetch: libc/youos/crt.o src/fetch.o libc/libyos.a | bin/
	$(LD) $(LDFLAGS) libc/youos/crt.o src/fetch.o libc/libyos.a -o $@

src/fetch.o: src/fetch.c
	$(CC) $(LIBC_APP) -c $< -o $@

bin/libctest: libc/youos/crt.o src/libctest.o libc/libyos.a | bin/
	$(LD) $(LDFLAGS) libc/youos/crt.o src/libctest.o libc/libyos.a -o $@

# (-fno-builtin: the test is of the library's functions, not of what the compiler puts in their place)
src/libctest.o: src/libctest.c
	$(CC) $(LIBC_APP) -D_GNU_SOURCE -fno-builtin -frounding-math -c $< -o $@

bin/copyd: src/copyd.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/copyd.o: src/copyd.c src/fs_tree.h src/xfer_proto.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f lib/*.o src/*.o $(LANE_DIRS:%=%/*.o) bin/*
	rm -f libc/*.o libc/*.a libc/youos/*.o libc/musl/src/*/*.o

bin/cat: src/cat.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/cat.o: src/cat.c
	$(CC) $(CFLAGS) -c $< -o $@

bin/shell: src/shell.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/shell.o: src/shell.c
	$(CC) $(CFLAGS) -c $< -o $@

bin/fbtest: src/fbtest.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/fbtest.o: src/fbtest.c
	$(CC) $(CFLAGS) -c $< -o $@

bin/desktop: src/desktop.o $(APP_O) lib/heap.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) src/desktop.o $(APP_O) lib/heap.o -o $@

src/desktop.o: src/desktop.c $(DESK_H)
	$(CC) $(CFLAGS) -c $< -o $@

$(APP_O): %.o: %.c $(DESK_H)
	$(CC) $(CFLAGS) -c $< -o $@

# --- MicroPython REPL ----------------------------------------------------
MPY_PORT_DIR = ../third_party/micropython/ports/youos
MPY_CORE_O   = $(MPY_PORT_DIR)/build/mpycore.o

bin/mpy: $(MPY_CORE_O) $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $(MPY_CORE_O) -o $@

# Delegate to the port's own Makefile (it drives MicroPython's qstr/
# moduledefs generation via py.mk). Always re-invoke -- its own
# dependency tracking decides whether a rebuild is actually needed, same
# as any other recursive-make subproject.
.PHONY: $(MPY_CORE_O)
$(MPY_CORE_O):
	$(MAKE) -C $(MPY_PORT_DIR)
