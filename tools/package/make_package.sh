#!/bin/sh
# make_package.sh [BUILD] [OUT]: lays out K3XPC as a player gets it, from a package build (default build/pkg, configured with -DK2XPC_PACKAGE=ON, made here when missing) into OUT
# (default build/package/K3XPC). No game data and no generated code goes in: the game module is built from the player's EBOOT on first launch (runtime/src/game_build.cpp, docs/LAUNCHER.md).
# The toolchain comes from build/toolchain (tools/package/get_toolchain.sh): clang-cl and lld-link of the LLVM project's 19.1.5 release and Python's 3.12.10 embeddable package.
# sdk/shaders/pipelines.k3x (render states and hashes of programs): kz2 --make-list runtime/game/shaders/pipelines.k3x play/pipelines_known.bin play/userdata/gpu/pipelines.bin
# pipelines_dlc.k3x: the same for the maps of the map packs, used only with a pack (tools/shaders/k3x_minus.py)
cd "$(dirname "$0")/../.."; B=${1:-build/pkg}; O=${2:-build/package/K3XPC}; die() { echo "make_package: $*"; exit 1; }
. ./env.sh; [ -f "$B/build.ninja" ] || cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang-cl -DK2XPC_PACKAGE=ON -DKZ_PGO_RT=use -DKZ_PGO_GAME=use > /dev/null || exit 1
ninja -C "$B" kz2 k3xpc_skip ppurecomp > "$B/last.log" 2>&1 || { grep -E "error|FAILED" "$B/last.log"; die "the build failed"; }
TC=build/toolchain; [ -x "$TC/llvm/bin/clang-cl.exe" ] && [ -x "$TC/python/python.exe" ] || die "build/toolchain is missing: run tools/package/get_toolchain.sh"
# The exe and the module call each other's SPU code in a convention that belongs to the compiler's version (preserve_none, runtime/include/kz/spu_context.h)
[ "$(clang-cl --version | head -1 | grep -o 'version [0-9.]*')" = "$("$TC/llvm/bin/clang-cl.exe" --version | head -1 | grep -o 'version [0-9.]*')" ] || die "the exe's compiler and the package's are different versions: define KZ_SPU_PLAIN_CALLS on both sides"
[ -e "$O" ] && die "$O is already there: move it away first"
mkdir -p "$O/sdk/include/kz" "$O/sdk/game" "$O/sdk/lib" "$O/sdk/shaders" "$O/tools/spurecomp" "$O/toolchain" "$O/UPDATE AND GAME DATA HERE" || exit 1
set -e
cp "$B/K3XPC.exe" "$B/K3XPC Skip Launcher.exe" "$O/"; cp "$B/K3XPC.lib" "$O/sdk/lib/"; cp recomplauncher.json "$O/"
for f in README THIRD_PARTY; do sed 's/$/\r/' tools/package/$f.txt > "$O/$f.txt"; done
sed 's/\r*$/\r/' tools/package/data_folder_note.txt > "$O/UPDATE AND GAME DATA HERE/READ ME - WHAT GOES HERE.txt"   # the launcher writes the same note when it is missing (launcher_data.inc)
cp runtime/include/kz/*.h "$O/sdk/include/kz/"
cp runtime/game/game_module.cpp runtime/game/fltused.cpp "$B/k3xpc_game.def" "$O/sdk/game/"; cp tools/pgo/game_k3.profdata "$O/sdk/"
cp runtime/game/shaders/pipelines.k3x runtime/game/shaders/pipelines_dlc.k3x "$O/sdk/shaders/"
cp "$B/ppurecomp.exe" tools/ppurecomp/hooks.txt "$O/tools/"
for m in spurecomp regflow scalar demand pairs floatrun spu_isa programs analyze; do cp "tools/spurecomp/$m.py" "$O/tools/spurecomp/"; done
cp -r "$TC/llvm" "$TC/python" "$O/toolchain/"
[ -z "$(find "$O" -name '__pycache__' -not -path '*/toolchain/*')" ] || die "a __pycache__ came along"
for f in "$O/K3XPC.exe" "$O/K3XPC Skip Launcher.exe" "$O/tools/ppurecomp.exe"; do grep -aq 'level="asInvoker"' "$f" || die "$f has no manifest"; done
du -sm "$O" | cut -f1
