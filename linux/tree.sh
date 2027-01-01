#!/bin/bash
# linux/tree.sh [OUT]: lays out what goes into the AppImage (default build/linux/AppDir), from the parts built and unpacked in build/linux. Nothing of the game goes in: the player's own Deck builds the game code.
# Run from port/ after env.sh. OUT is made anew each time. PGO=1: the build with counts of the runtime (KZ_PGO_RT), which measured no faster (docs/STEAMDECK.md).
O=${1:-build/linux/AppDir}; case "$O" in build/linux/*) ;; *) echo "only below build/linux"; exit 1;; esac
command -v llvm-objcopy > /dev/null || { echo "source env.sh first"; exit 1; }
set -e; rm -rf "$O"; K=$O/k3xpc; mkdir -p $K/lib $K/sdk/include/kz $K/sdk/game $K/sdk/shaders $K/tools $K/toolchain/llvm $K/licenses
if [ "${PGO:-0}" = 1 ]; then KZ_PGO_RT=use bash linux/build.sh build/linux/rt_use/K3XPC | grep -qx "errors: 0" || { echo "the build with counts failed: build/linux/t/log.txt"; exit 1; }; cp build/linux/rt_use/K3XPC $K/; else cp build/linux/K3XPC $K/; fi
llvm-objcopy --strip-debug $K/K3XPC; cp build/linux/sdl3/out/libSDL3.so.0 $K/lib/ # linux/sdl.sh: takes the desktop's libraries only when they are there
cp runtime/include/kz/*.h $K/sdk/include/kz/; cp runtime/game/game_module.cpp runtime/game/k2xpc_game.def build/linux/gen/exports.cpp linux/game/prefix.h linux/game/spu_after.h linux/game/setjmp.h $K/sdk/game/; cp runtime/game/shaders/pipelines.k3x runtime/game/shaders/pipelines_dlc.k3x $K/sdk/shaders/
cp tools/pgo/game_linux_k3.profdata $K/sdk/; 
# The same code can come out with another build number, and the game is built again when one byte here is another: the file made first from this code is kept, as in tools/package/make_package.sh
H=$({ cat tools/ppurecomp/*.cpp tools/ppurecomp/*.h tools/spurecomp/spu*.cpp tools/spurecomp/spu.h tools/spurecomp/spu_ops.inc; } | tr -d '\r' | sha256sum | cut -c1-16); R=build/package/recompiler/linux_$H; mkdir -p build/package/recompiler
if [ ! -f $R ]; then cp build/linux/ppurecomp $R; llvm-objcopy --strip-debug $R; echo "recompiler: NEW (linux_$H)"; fi; cp $R $K/tools/ppurecomp; cp tools/ppurecomp/hooks.txt $K/tools/
C=build/linux/clang-full; mkdir -p $K/toolchain/llvm/{bin,lib,libexec}; cp $C/bin/{clang,clang-19,ld.lld,lld} $K/toolchain/llvm/bin/; cp -r $C/lib/clang $K/toolchain/llvm/lib/; cp $C/libexec/*.so* $K/toolchain/llvm/libexec/; rm -f $K/toolchain/llvm/libexec/lib{lldb,form,panel}.so*; cp -r $C/distro-info/licenses $K/licenses/clang
cp build/linux/ffmpeg/libffh264.so $K/lib/; cp linux/package/licenses/*.txt $K/licenses/; cp online/LICENSE.txt $K/licenses/K2XPC-MP.txt; cp linux/package/THIRD_PARTY.txt $K/
cp linux/package/AppRun linux/package/k3xpc.desktop $O/; python linux/tools/icon.py runtime/res/k3xpc_1024.png $O/k3xpc.png 256; cp $O/k3xpc.png $O/.DirIcon
du -sm $K $K/* | sort -n
