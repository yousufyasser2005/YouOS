#!/bin/sh
# Host test for the player's sound source (WAV/FLAC/MP3 to 48 kHz stereo).
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
S="-g -O1 -fsanitize=address,undefined -fno-sanitize-recover=undefined"
gcc $S -w -I "$ROOT" -c -o "$W/mp3.o" "$ROOT/user/src/media/mp3_fp.c"
gcc $S -w -I "$ROOT" -o "$W/t" "$ROOT/tests/host/media/audiosrc_test.c" "$W/mp3.o"
"$W/t" "$ROOT/tests/host/media/data"
