#!/bin/sh
# Builds and runs the tests of online play that need no game (docs/ONLINE.md). environment: B = build directory (default build/ton), JOBS.
# To try a running server on this PC: online_tests.exe FOLDER live [port of its menu server, 10060]
cd "$(dirname "$0")/../.."; . ./env.sh; B=${B:-build/ton}
[ -f "$B/build.ninja" ] || cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang-cl -DK2XPC_PACKAGE=ON > /dev/null || exit 1
ninja -C "$B" -j "${JOBS:-7}" online_tests > "$B/last.log" 2>&1 || { grep -E "error|FAILED" "$B/last.log"; exit 1; }
r=0; for m in off on shared; do timeout 60 "$B/online_tests.exe" "$B/t-$m" $m > "$B/$m.txt" 2>&1 || { echo "$m failed"; r=1; }; grep -aE "FAIL|FATAL|checks," "$B/$m.txt"; done; exit $r
