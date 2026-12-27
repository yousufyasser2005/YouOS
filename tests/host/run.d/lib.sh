# Shared setup for every test group. Sourced by ../run_host_tests.sh.
set -u
ROOT=$(cd "$(dirname "$0")/../.." && pwd); cd "$ROOT"
W=$(mktemp -d /tmp/youos_hosttest.XXXXXX); trap 'rm -rf "$W"' EXIT
Y="python3 $ROOT/tools/ycfs.py"; fails=0
ok()   { echo "  ok    $1"; }
bad()  { echo "  FAIL  $1"; fails=$((fails+1)); }
check(){ if eval "$2" >/dev/null 2>&1; then ok "$1"; else bad "$1"; fi; }
UF="-ffreestanding -fno-stack-protector -mno-red-zone -mno-mmx -mno-sse -mno-sse2 -O2 -nostdlib -fno-pic -mcmodel=large"
# Source-text checks read the desktop with its apps/ files written out in place.
DSK="$W/desktop_all.c"; D=$DSK
python3 tools/expand_includes.py user/src/desktop.c > "$DSK" || { echo "desktop expansion failed"; exit 1; }
check2(){ if eval "$2" >/dev/null 2>&1; then ok "$1"; else bad "$1"; fi; }

echo "== build host harnesses"
gcc -g -w -fsanitize=address,undefined -I include -o "$W/kh" tests/host/ycfs_kernel_harness.c kernel/fs/ycfs.c || { echo "harness build failed"; exit 1; }
python3 "$ROOT/tests/host/gen_ata_mock.py" "$ROOT" "$W" || { echo "ata mock generation failed"; exit 1; }
cp tests/host/ata_mock_test.c tests/host/vga_stub.c "$W/"
gcc -g -w -I include -I "$W" -o "$W/ata_test" "$W/ata_mock_test.c" "$W/vga_stub.c" || { echo "ata test build failed"; exit 1; }


# a copy of the desktop sources with the system calls stubbed, for the UI tests
DW="$W/deskhost"; mkdir -p "$DW/user/lib" "$DW/user/src"; cp "$ROOT"/user/src/*.h "$ROOT"/user/src/desktop.c "$DW/user/src/"; for d in apps media browser; do [ -d "$ROOT/user/src/$d" ] && cp -r "$ROOT/user/src/$d" "$DW/user/src/"; done
mkdir -p "$DW/include/kernel"; cp "$ROOT/include/kernel/fstime.h" "$ROOT/include/kernel/fsent.h" "$ROOT/include/kernel/fsstat.h" "$ROOT/include/kernel/unlinkv.h" "$DW/include/kernel/"   # user headers include these shared kernel headers
python3 - "$ROOT" "$DW" << 'PY'
import sys
root, w = sys.argv[1:3]
s = open(root + "/user/lib/syscall.h").read()
i = s.index("static inline uint64_t _sc("); j = s.index("}\n", s.index("return r;", i)) + 2
s = s[:i] + ("uint64_t host_sc(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e);\n"
             "static inline uint64_t _sc(uint64_t n,uint64_t a,uint64_t b,uint64_t c,uint64_t d,uint64_t e)"
             "{return host_sc(n,a,b,c,d,e);}\n") + s[j:]
open(w + "/user/lib/syscall.h", "w").write(s)
PY
