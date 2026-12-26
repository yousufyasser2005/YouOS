#!/bin/sh
# Host test for the GIF decoder. Run from anywhere: bash tests/host/media/run_gif_test.sh
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
gcc -g -O1 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I "$ROOT" -o "$W/gif_test" "$ROOT/tests/host/media/gif_test.c"
"$W/gif_test" "$ROOT/tests/host/media/data"
# the decoder must also build the way user programs are built, with nothing left undefined
cat > "$W/fs.c" << 'END'
typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32;
#include "user/src/media/gif.h"
void* use[] = { (void*)gif_open, (void*)gif_next_frame, (void*)gif_rewind, (void*)gif_error_str };
END
gcc -c -ffreestanding -fno-stack-protector -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -O2 -nostdlib \
    -fno-pic -mcmodel=large -I "$ROOT" -o "$W/fs.o" "$W/fs.c"
if [ -n "$(nm -u "$W/fs.o")" ]; then echo "  FAIL  undefined symbols:"; nm -u "$W/fs.o"; exit 1; fi
echo "  ok    freestanding build has no undefined symbols"
