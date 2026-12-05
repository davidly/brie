#!/bin/sh
# Build Brie on macOS or Linux. Extra arguments are passed to CMake configuration.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null) || jobs=2

cmake -S "$root" -B "$root/build" -DCMAKE_BUILD_TYPE=Release "$@"
cmake --build "$root/build" --parallel "$jobs"
