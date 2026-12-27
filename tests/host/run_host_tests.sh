#!/usr/bin/env bash
# Host-side regression tests (no QEMU needed). Needs: gcc, python3. ~200MB of temp space.
#   bash tests/host/run_host_tests.sh system   # kernel, filesystem, desktop core   (run.d/system-*.sh)
#   bash tests/host/run_host_tests.sh apps     # File Manager, Notepad, Settings... (run.d/apps-*.sh)
#   bash tests/host/run_host_tests.sh          # both, one after the other
# Each group takes well under 300 s. Put a new test in your own lane's files.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
group=${1:-all}
case $group in
    all)
        rc=0
        bash "$HERE/run_host_tests.sh" system || rc=1
        bash "$HERE/run_host_tests.sh" apps || rc=1
        echo
        [ $rc -eq 0 ] && echo "ALL HOST TESTS PASSED" || echo "SOME TESTS FAILED"
        exit $rc ;;
    system|apps) ;;
    *) echo "usage: $0 [system|apps|all]"; exit 2 ;;
esac
. "$HERE/run.d/lib.sh"
for part in "$HERE"/run.d/"$group"-*.sh; do . "$part"; done
echo
[ $fails -eq 0 ] && echo "$group TESTS PASSED" || echo "$fails $group TEST(S) FAILED"
exit $fails
