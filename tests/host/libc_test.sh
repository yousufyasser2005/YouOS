#!/bin/sh
# The C library (user/libc) on this machine: user/src/libctest.c checks itself, first against the host's own C
# library (which proves the expected answers), then against ours. $1 = a scratch directory.
set -e
W=$1
rm -rf "$W/libc" && mkdir -p "$W/libc/files"
M="-fno-builtin -frounding-math -D_GNU_SOURCE"
gcc -O2 -w $M -DLIBCTEST_HOST user/src/libctest.c -o "$W/libc/with_glibc" -lm
# (the file checks work in the current folder; a time zone in the host's environment must not matter)
(cd "$W/libc/files" && TZ=UTC ../with_glibc 2>/dev/null) | grep -q '^libctest: OK' || { echo "libctest disagrees with the host's C library"; (cd "$W/libc/files" && ../with_glibc) | grep FAIL; exit 1; }
mkdir -p "$W/include/kernel" && cp include/kernel/fsapi.h include/kernel/netapi.h "$W/include/kernel/"
cp -r user/libc user/lib "$W/libc/" && find "$W/libc" -name '*.o' -delete && rm -f "$W/libc/libc/libyos.a"
cp user/Makefile "$W/libc/"
make -s -C "$W/libc" CC=gcc AR=ar libc/libyos.a >/dev/null 2>&1 || make -C "$W/libc" CC=gcc AR=ar libc/libyos.a
INC="-ffreestanding -fno-stack-protector -fno-pic -O2 -nostdinc -isystem $W/libc/libc/include -I$W/libc/lib -I$W/libc/libc/youos"
gcc $INC $M -DLIBCTEST_HOST -c user/src/libctest.c -o "$W/libc/test.o"
gcc $INC -w -c tests/host/libc_sys_host.c -o "$W/libc/sys_host.o"
printf '.globl _start\n_start:\n and $-16,%%rsp\n call __yos_start\n' | gcc -x assembler -c - -o "$W/libc/start.o"
# the host's system calls in place of youos/sys.o
ar d "$W/libc/libc/libyos.a" sys.o
gcc -nostdlib -static -no-pie "$W/libc/start.o" "$W/libc/test.o" "$W/libc/sys_host.o" "$W/libc/libc/libyos.a" -o "$W/libc/with_ours"
(cd "$W/libc/files" && ../with_ours > ../out 2> ../err) || { grep FAIL "$W/libc/out" || echo "libctest stopped early"; exit 1; }
grep -q '^libctest: OK' "$W/libc/out" && grep -q '^libctest: stderr' "$W/libc/err"

# every maths function over many arguments: ours against the host's
gcc -O2 -w $M tests/host/libc_math.c -o "$W/libc/math_glibc" -lm
gcc $INC $M -c tests/host/libc_math.c -o "$W/libc/math.o"
gcc -nostdlib -static -no-pie "$W/libc/start.o" "$W/libc/math.o" "$W/libc/sys_host.o" "$W/libc/libc/libyos.a" -o "$W/libc/math_ours"
"$W/libc/math_glibc" > "$W/libc/math_host.out"
"$W/libc/math_ours" > "$W/libc/math_ours.out"
python3 tests/host/libc_math_cmp.py "$W/libc/math_host.out" "$W/libc/math_ours.out"
