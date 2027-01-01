#!/bin/sh
# Builds FFmpeg's decoding libraries against YouOS's own C library, then lists what a program using them still
# cannot link. Nothing of FFmpeg is in this repository: give the path of its source.
#   git clone --depth 1 --branch n7.1 https://github.com/FFmpeg/FFmpeg ~/ffmpeg
#   (cd user && make libc/libyos.a) && sh user/src/media/ffmpeg/build.sh ~/ffmpeg
# LGPL 2.1 or later as configured (no GPL, no non-free parts); see docs/licenses/before-commercial.md.
set -e
SRC=$(cd "$1" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
USER_DIR=$(cd "$HERE/../../.." && pwd)
OUT=${OUT:-/tmp/youos-ffmpeg}
CC=${CC:-x86_64-elf-gcc}
AR=${AR:-x86_64-elf-ar}
NM=${NM:-x86_64-elf-nm}
RANLIB=${RANLIB:-x86_64-elf-ranlib}
[ -f "$USER_DIR/libc/libyos.a" ] || { echo "build it first: make -C user libc/libyos.a"; exit 1; }
# the Makefile's LIBC_APP flags
FLAGS="-ffreestanding -fno-stack-protector -fno-pic -fno-asynchronous-unwind-tables -nostdinc \
-isystem $USER_DIR/libc/include -isystem $($CC -print-file-name=include) -I$USER_DIR/lib"

mkdir -p "$OUT" && cd "$OUT"
[ -f config.h ] || "$SRC/configure" --enable-cross-compile --target-os=none --arch=x86_64 \
    --cc="$CC" --host-cc=gcc --ar="$AR" --nm="$NM" --ranlib="$RANLIB" \
    --extra-cflags="$FLAGS" --extra-ldflags="-nostdlib -static -Wl,-e,main" --extra-libs="$USER_DIR/libc/libyos.a" \
    --disable-everything --disable-programs --disable-doc --disable-network --disable-autodetect \
    --disable-pthreads --disable-asm --disable-avdevice --disable-avfilter --disable-swscale --disable-swresample \
    --enable-decoder=h264,hevc,vp8,vp9,mpeg4,aac,mp3,opus,vorbis --enable-demuxer=mov,matroska,avi \
    --enable-parser=h264,hevc,aac,vp9 --enable-protocol=file > configure.out 2>&1 || { tail -30 ffbuild/config.log; exit 1; }
make -j4 > make.out 2>&1 || { grep -m30 -B3 "error" make.out; exit 1; }

# probe: a real program, linked like bin/libctest. It is far too big for the initrd, so it waits for the kernel to
# load programs from the disk (docs/lanes/apps-requests.md).
$CC -std=c11 -O2 $FLAGS -D_GNU_SOURCE -I"$SRC" -I. -c "$HERE/probe.c" -o probe.o
[ -f "$USER_DIR/libc/youos/crt.o" ] || ${NASM:-nasm} -f elf64 "$USER_DIR/libc/youos/crt.asm" -o "$USER_DIR/libc/youos/crt.o"
${LD:-x86_64-elf-ld} -T "$USER_DIR/user.ld" -nostdlib "$USER_DIR/libc/youos/crt.o" probe.o \
    libavformat/libavformat.a libavcodec/libavcodec.a libavutil/libavutil.a \
    "$USER_DIR/libc/libyos.a" "$($CC -print-libgcc-file-name)" -o videoprobe
echo "--- linked: $OUT/videoprobe"
${SIZE:-x86_64-elf-size} videoprobe
