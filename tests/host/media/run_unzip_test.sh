#!/bin/sh
# Host test for the streaming inflate and "Extract here". Run: bash tests/host/media/run_unzip_test.sh
set -eu
ROOT=$(cd "$(dirname "$0")/../../.." && pwd)
W=$(mktemp -d); trap 'rm -rf "$W"' EXIT
mkdir "$W/fx" "$W/wk"
python3 "$ROOT/tests/host/media/make_unzip_fixtures.py" "$W/fx"
gcc -g -O1 -w -fsanitize=address,undefined -fno-sanitize-recover=undefined \
    -I "$ROOT" -I "$ROOT/include" -o "$W/unzip_test" "$ROOT/tests/host/media/unzip_test.c"
"$W/unzip_test" "$W/fx" "$W/wk"
# the background worker must build the way user programs are built, with nothing left undefined
gcc -c -ffreestanding -fno-stack-protector -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -O2 -nostdlib \
    -fno-pic -mcmodel=large -w -o "$W/copyd.o" "$ROOT/user/src/copyd.c"
if [ -n "$(nm -u "$W/copyd.o")" ]; then echo "  FAIL  copyd has undefined symbols:"; nm -u "$W/copyd.o"; exit 1; fi
echo "  ok    copyd builds freestanding with no undefined symbols"
