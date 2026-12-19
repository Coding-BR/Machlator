#!/bin/sh
# Builds and runs test_heap_guard.cpp in Linux / WSL: the heap check (runtime/core/heap_guard.cpp) behind the same
# linker --wrap options as in the APK.
set -e
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
wrap=""
for f in malloc calloc realloc free posix_memalign malloc_usable_size getline; do wrap="$wrap -Wl,--wrap=$f"; done
# -static-libstdc++: operator new is linked in and wrapped, as the NDK's static libc++ is.
g++ -std=c++20 -O1 -g -Wall -Wextra -fno-omit-frame-pointer -fno-builtin-malloc -fno-builtin-free -DMLR_HEAP_GUARD_WRAP \
    -I"$root/runtime" "$here/test_heap_guard.cpp" "$root/runtime/core/heap_guard.cpp" \
    -static-libstdc++ -static-libgcc $wrap -pthread -o "$out/test"
"$out/test"
