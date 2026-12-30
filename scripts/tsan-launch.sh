#!/bin/sh
# Only retry GCC's explicit shadow reservation failure before GoogleTest starts.
# A crash, a sanitizer report or any failed assertion stops this invocation.
set -eu
out=$(mktemp)
trap 'rm -f "$out"' EXIT
attempt=0
while [ "$attempt" -lt 40 ]; do
    attempt=$((attempt + 1))
    echo "TSan launch $attempt"
    if "$@" >"$out" 2>&1; then
        cat "$out"
        exit 0
    else
        status=$?
    fi
    cat "$out"
    if [ "$(wc -l < "$out")" -ne 1 ] ||
       ! grep -q '^FATAL: ThreadSanitizer: unexpected memory mapping ' "$out"; then
        exit "$status"
    fi
done
exit 1
