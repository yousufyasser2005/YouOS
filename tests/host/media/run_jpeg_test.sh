#!/bin/sh
# Host test for user/src/media/jpeg_full.h. Run from anywhere: bash tests/host/media/run_jpeg_test.sh
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
:
gcc -g -O1 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I "$ROOT" -o "$W/jpeg_test" "$ROOT/tests/host/media/jpeg_test.c"
"$W/jpeg_test" "$ROOT/tests/host/media/data"
# the decoder must also build the way user programs are built, with nothing left undefined
cat > "$W/fs.c" << 'END'
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
typedef unsigned long long u64; typedef long long s64;
#include "user/src/media/jpeg_full.h"
void* use[] = { (void*)jpegx_decode_ex };
END
gcc -c -ffreestanding -fno-stack-protector -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -O2 -nostdlib \
    -fno-pic -mcmodel=large -I "$ROOT" -o "$W/fs.o" "$W/fs.c"
if [ -n "$(nm -u "$W/fs.o")" ]; then echo "  FAIL  undefined symbols:"; nm -u "$W/fs.o"; exit 1; fi
echo "  ok    freestanding build has no undefined symbols"
