#!/usr/bin/env bash
# Full YouOS rebuild: userspace -> initrd -> kernel -> ISO, checking every stage.
#
#   cd /home/yousuf/codes/YouOS && bash rebuild.sh
#
# It stops at the FIRST failure and says which stage failed. At the end it
# proves that the desktop you just built is the one inside the kernel, because
# the initrd is compiled into youos.elf: a rebuilt desktop and initrd.img do
# nothing unless the kernel was rebuilt and copied into iso/boot too.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"
[ -f tools/mkinitrd.py ] && [ -d user ] && [ -d build ] || { echo "run this from the YouOS repository folder"; exit 1; }

say()  { printf '\n=== %s\n' "$*"; }
fail() { printf '\n*** FAILED at: %s\n' "$*" >&2; exit 1; }

PROGS="hello cat shell fbtest desktop mpy crashtest exectest spawntest iotest seektest schedtest copyd ticker fputest heaptest audiotest threadtest nslookup bigtest libctest fetch"

say "your source tree"
[ -f VERSION ] && echo "  version file: $(cat VERSION)" || echo "  (no VERSION file: this tree predates v3)"

say "is your source tree complete?"
missing=0
DESK=(user/src/desktop.c user/src/apps/*.h)
chk()  { local what="$1" pat="$2"; shift 2; if grep -q -- "$pat" "$@" 2>/dev/null; then printf '  [x] %s\n' "$what"; else printf '  [ ] %s   <-- not applied\n' "$what"; missing=1; fi; }
have() { [ -f "$1" ] || { printf '  [ ] %s   <-- file missing\n' "$1"; missing=1; }; }
# each lane keeps its own list
for f in tools/checks.d/*.sh; do . "$f"; done
if [ $missing -ne 0 ]; then
  echo
  echo "*** Your source tree is missing the items marked [ ] above. Nothing was built."
  echo "    Check 'git status' and 'git log --oneline -3', and apply the missing patch first."
  exit 1
fi

say "pre-flight: will the kernel link? (approximate check, needs only gcc)"
if [ -f tests/host/link_check.sh ]; then
  # A warning only: this is an approximation, and the real link in stage 3 is the authority.
  bash tests/host/link_check.sh || echo "  WARNING: the pre-check reported a problem (above). Continuing anyway; if the kernel link in stage 3 fails, that is why."
fi

say "1/6  userspace (make clean && make)"
( cd user && make clean >/dev/null && make 2>&1 | tail -3 ) || fail "userspace build"
for p in $PROGS; do [ -s "user/bin/$p" ] || fail "userspace build: user/bin/$p was not produced"; done
echo "  built: $PROGS"

say "2/6  initrd"
args=""; for p in $PROGS; do args="$args user/bin/$p"; done
python3 tools/mkinitrd.py iso/boot/initrd.img $args || fail "mkinitrd"
touch kernel/fs/initrd_blob.asm        # ninja does not track the initrd file itself

say "3/6  kernel (ninja)"
rm -f build/kernel/youos.elf           # so a stale one can never be mistaken for a fresh one
( cd build && ninja -t clean >/dev/null && ninja ) 2>&1 | tail -25 || true
[ -s build/kernel/youos.elf ] || fail "kernel build: build/kernel/youos.elf was NOT produced -- read the ninja output above for the first error"
echo "  kernel built: $(stat -c '%y' build/kernel/youos.elf | cut -c1-19)"

say "4/6  copy kernel into the ISO tree"
cp build/kernel/youos.elf iso/boot/youos.elf || fail "copy kernel"

say "5/6  ISO"
grub-mkrescue -o build/youos.iso iso 2>&1 | tail -2
[ -s build/youos.iso ] || fail "grub-mkrescue: build/youos.iso was not produced"

say "6/6  verify: is the desktop you just built really inside the kernel?"
python3 - << 'PY' || fail "verification"
import re, sys
desk = open("user/bin/desktop", "rb").read()
kern = open("iso/boot/youos.elf", "rb").read()
if desk in kern:
    print("  OK: the freshly built desktop (%d bytes) is embedded in iso/boot/youos.elf" % len(desk))
else:
    print("  *** the desktop binary you just built is NOT inside iso/boot/youos.elf"); sys.exit(1)
m = re.search(rb"\[desktop\] build ([A-Za-z]{3} +\d+ \d{4} \d\d:\d\d:\d\d)", desk)
print("  build stamp inside it:  %s" % (m.group(1).decode() if m else "(none -- the build-stamp patch is not applied)"))
PY
echo "  time now:               $(date '+%b %e %Y %H:%M:%S')"
echo
echo "Done. Boot it, and look for  '[desktop] build <that stamp>'  in the QEMU terminal."
