#!/bin/sh
# Build Brie and run its regression tests on macOS or Linux.
# Extra arguments are passed to ctest, for example: ./smoke.sh -R editor
# Uses its own build directory and does not install ~/bin/b. On Linux the saved
# Brie session is left alone; on macOS some tests may overwrite it.
# Tests run in parallel; use -j 1 to run them one at a time.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
build=$root/build-smoke
jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null) || jobs=2

cmake -S "$root" -B "$build" -DCMAKE_BUILD_TYPE=Release -DBRIE_COPY_TO_BIN=OFF
cmake --build "$build" --parallel "$jobs"
cd "$build"
XDG_STATE_HOME=$build/state
export XDG_STATE_HOME
test_jobs=$jobs
[ "$test_jobs" -le 8 ] || test_jobs=8
exec ctest --parallel "$test_jobs" --output-on-failure --no-tests=error "$@"
