#!/bin/sh
# Host test for the FLAC and MP3 decoders. Run: bash tests/host/media/run_audio_test.sh
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
# address and undefined-behaviour checks stop the test
S="-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined"
gcc $S -w -I "$ROOT" -c -o "$W/mp3.o" "$ROOT/user/src/media/mp3_fp.c"
gcc $S -Wall -Wextra -Wno-unused-function -I "$ROOT" -o "$W/audio_test" "$ROOT/tests/host/media/audio_test.c" "$W/mp3.o"
"$W/audio_test" "$ROOT/tests/host/media/data"
# as user programs are built: no libc headers, nothing left undefined. Only mp3_fp.c gets SSE.
F="-c -ffreestanding -fno-stack-protector -mno-red-zone -mno-mmx -O2 -nostdlib -fno-pic -mcmodel=large -nostdinc"
INC=$(gcc -print-file-name=include)
gcc $F -isystem "$INC" -o "$W/mp3_u.o" "$ROOT/user/src/media/mp3_fp.c"
cat > "$W/fs.c" << 'END'
#include <stdint.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t s64;
#include "user/src/media/flac.h"
#include "user/src/media/mp3.h"
void* use[] = { (void*)flac_open, (void*)flac_read, (void*)flac_error_str, (void*)mp3_open, (void*)mp3_next };
END
gcc $F -mno-sse -mno-sse2 -isystem "$INC" -I "$ROOT" -o "$W/fs.o" "$W/fs.c"
ld -r -o "$W/all.o" "$W/fs.o" "$W/mp3_u.o"
if [ -n "$(nm -u "$W/all.o")" ]; then echo "  FAIL  undefined symbols:"; nm -u "$W/all.o"; exit 1; fi
echo "  ok    freestanding build has no undefined symbols"
