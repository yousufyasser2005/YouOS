#!/bin/sh
# Host test for the image viewer's loader. Run: bash tests/host/media/run_imgload_test.sh
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
gcc -g -O1 -w -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I "$ROOT" -o "$W/imgload_test" "$ROOT/tests/host/media/imgload_test.c"
"$W/imgload_test" "$ROOT/tests/host/media/data"
