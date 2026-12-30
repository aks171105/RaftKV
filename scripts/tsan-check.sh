#!/bin/sh
set -eu
cd /ts
export LD_LIBRARY_PATH=/ts/gbuild:/ts/prefix/lib
sha256sum raft/unit
# Fail closed if the loader silently falls back to uninstrumented packages.
ldd raft/unit >loaded.txt
for name in libgrpc++ libgrpc libgpr libabsl_synchronization libabsl_graphcycles_internal; do
    path=$(awk -v name="$name" 'index($1, name ".so.") == 1 { print $3 }' loaded.txt)
    case "$path" in
        /ts/*) ;;
        *) echo "Unexpected $name location: $path" >&2; exit 1 ;;
    esac
    nm -D "$path" | grep -q '__tsan_func_entry'
    echo "TSan instrumentation verified in $path"
done
exec sh /work/scripts/tsan-launch.sh /ts/raft/unit
