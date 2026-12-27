#!/bin/sh
# Host test for user/src/media/webp.h. Run from anywhere: bash tests/host/media/run_webp_test.sh
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
gcc -g -O1 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I "$ROOT" -o "$W/webp_test" "$ROOT/tests/host/media/webp_test.c"
"$W/webp_test" "$ROOT/tests/host/media/data"
# the decoder must also build the way user programs are built, with nothing left undefined
cat > "$W/fs.c" << 'END'
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
typedef unsigned long long u64; typedef long long s64;
#include "user/src/media/webp.h"
void* use[] = { (void*)webp_decode_ex, (void*)webp_error_str };
END
gcc -c -ffreestanding -fno-stack-protector -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -O2 -nostdlib \
    -fno-pic -mcmodel=large -I "$ROOT" -o "$W/fs.o" "$W/fs.c"
if [ -n "$(nm -u "$W/fs.o")" ]; then echo "  FAIL  undefined symbols:"; nm -u "$W/fs.o"; exit 1; fi
echo "  ok    freestanding build has no undefined symbols"
