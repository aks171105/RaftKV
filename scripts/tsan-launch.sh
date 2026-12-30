#!/bin/sh
# Every invocation starts a new process. Never retry a sanitizer/test result.
set -eu
runs=${TSAN_RUNS:-1}
case "$runs" in
    ''|*[!0-9]*|0*) echo "TSAN_RUNS must be a positive integer" >&2; exit 2 ;;
esac
printf 'ASLR=%s mmap_rnd_bits=%s\n' "$(cat /proc/sys/kernel/randomize_va_space)" "$(cat /proc/sys/vm/mmap_rnd_bits)"
i=1
while [ "$i" -le "$runs" ]; do
    echo "TSan process $i of $runs"
    "$@"
    i=$((i+1))
done
