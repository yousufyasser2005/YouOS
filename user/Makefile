CC      = x86_64-elf-gcc
NASM    = nasm
LD      = x86_64-elf-ld

CFLAGS  = -ffreestanding -fno-stack-protector -mno-red-zone \
          -mno-mmx -mno-sse -mno-sse2 -O2 -nostdlib \
          -fno-pic -mcmodel=large

LDFLAGS = -T user.ld -nostdlib

CRT0    = lib/crt0.o
PROGS   = hello cat shell fbtest desktop mpy crashtest exectest spawntest iotest seektest schedtest copyd ticker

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

bin/copyd: src/copyd.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/copyd.o: src/copyd.c src/fs_tree.h src/xfer_proto.h
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	rm -f lib/*.o src/*.o bin/*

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

bin/desktop: src/desktop.o $(CRT0) | bin/
	$(LD) $(LDFLAGS) $(CRT0) $< -o $@

src/desktop.o: src/desktop.c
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
