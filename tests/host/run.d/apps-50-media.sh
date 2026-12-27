# The decoders in user/src/media/: one runner script each, in tests/host/media/.
echo "== media decoders"
for t in "$ROOT"/tests/host/media/run_*_test.sh; do
    n=$(basename "$t" _test.sh); n=${n#run_}
    if bash "$t" > "$W/media_$n.out" 2>&1; then
        grep -c '^  ok' "$W/media_$n.out" | sed 's/^/  checks passed: /'; ok "media: $n"
    else
        grep -E "FAIL|ERROR|runtime|error:" "$W/media_$n.out" | head; bad "media: $n"
    fi
done
