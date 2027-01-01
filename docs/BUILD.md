# Build

## From this source to K3XPC.exe (Windows, Git Bash, in the folder with CMakeLists.txt)
Needs Visual Studio 2022 Build Tools with the clang-cl (19.1.5), CMake and Windows SDK components, the Vulkan SDK (`VULKAN_SDK`, or C:/VulkanSDK/1.4.363.0) and Python 3. `env.sh` holds the versions and folders of the compiler: change them there if yours differ.

    bash tools/package/get_toolchain.sh     # downloads and checks the compiler that goes into the package (build/toolchain)
    bash tools/package/make_package.sh      # builds K3XPC.exe and lays out build/package/K3XPC
    python tools/package/make_zip.py        # the same as one zip

### Bundled SDL3 gamepad support (Windows)

The official SDL 3.5.2 preview x64 DLL and license are included in
third_party/SDL3. CMake fetches and verifies the matching SDK archive once in
the developer's build tree, for its headers only. For an offline build, set
`-DFETCHCONTENT_SOURCE_DIR_KZ_SDL3=/path/to/extracted/SDL3-3.5.2` to the matching
SDK directory containing include/SDL3/SDL.h. No SDK is required by players.
The normal Windows release ZIP always includes SDL3.dll and its license next
to K3XPC.exe. Extracting the ZIP or using CHECK FOR UPDATES installs both,
even when the game module does not need rebuilding. There are no separate
SDL downloads at installation or launch. The executable loads the local DLL.
Replacing it with a compatible newer x64 SDL3 DLL does not require recompiling.
If it cannot load, XInput and the existing PlayStation backend remain available.
The Linux/Steam Deck build retains its own upstream SDL backend and dependencies.
The loaded DLL supplies the gamepad list and type detection. Xbox/XInput, DS4/DS5
and Steam Controller retain their native Windows paths. Other mapped gamepads use SDL.
Nintendo-layout controllers use positional input and Nintendo labels.
For controllers that expose both motion sensors, PC SETTINGS > CONTROLLER has
independent GYRO AIMING (off by default) and PUZZLE MOTION (on by default)
options. The latter retains the earlier patch's `gyro` preference. With puzzle
motion disabled or unavailable, hold both shoulders and turn the left stick.
See [controller input](INPUT_KZ3.md) for the 1.3.0 aiming and trigger settings.
PC SETTINGS > CONTROLLER > BUTTON ICONS defaults to AUTO; Xbox, PlayStation,
and Nintendo can be selected manually without changing the actual input mapping.
Keyboard and mouse prompts still appear when the keyboard or mouse is used.

Controller-free mapping tests: build the `sdl_pad_tests` CMake target and run
its executable. Hardware validation still requires real controllers.

No game files are needed for this. The game's code is translated and built from your own copy when K3XPC.exe is started (LAUNCHER.md).

## K3XPC-x86_64.AppImage (Linux, Steam Deck)
Built on Windows too, with the same Git Bash: `. ./env.sh; . linux/tc.sh; python linux/ninja.py; ninja -f build/linux/build.ninja build/linux/K3XPC`, then `bash linux/tree.sh` and `bash linux/pack.sh`. The parts it is made from (a Linux sysroot, clang for Linux, SDL3, FFmpeg's
H.264 decoder, the AppImage runtime) are expected in `build/linux`, and packing runs `mksquashfs` on a Linux machine over SSH, whose address `build/linux/deck.sh` holds: neither is in this source, so it does not build out of the box. STEAMDECK.md says what each part is.

# Development builds, as in Killzone 2's port
What follows is from K2XPC and describes its build step by step; the folders and EBOOT are Killzone 2's.

Needs VS 2022 BuildTools with the clang-cl, CMake and Windows SDK components, plus Python 3.

    . ./env.sh
    mkdir -p build/tools
    clang-cl -nologo -std:c++20 -O2 -EHsc -D_CRT_SECURE_NO_WARNINGS tools/ppurecomp/main.cpp tools/ppurecomp/emit.cpp tools/ppurecomp/regs.cpp tools/spurecomp/spu_*.cpp -Febuild/tools/ppurecomp.exe -Fobuild/tools/
    ./build/tools/ppurecomp.exe "../Killzone 2  BCES00081/PS3_GAME/USRDIR/EBOOT.elf" generated/ppu tools/ppurecomp/hooks.txt
    ./build/tools/ppurecomp.exe --spu "../Killzone 2  BCES00081/PS3_GAME/USRDIR/EBOOT.elf" generated/spu
    python tools/nidgen.py generated/ppu/ppu_table.cpp tools/names.txt runtime/src/nid_names.inc
    cmake -S . -B build/rel -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang-cl
    bash run.sh

`hooks.txt` lists engine functions the runtime replaces: the recompiled one is then called `orig_X`, and `sub_X` is native. Running the recompiler again touches only files that change.

Use dash-style flags with clang-cl: Git Bash rewrites /flags into paths.

The renderer needs the Vulkan SDK at build time (VULKAN_SDK, default C:/VulkanSDK/1.4.363.0). Once, after the shader extraction in GRAPHICS.md:

    python tools/shaders/pack.py gamedata/shaders/shaders.pkl gamedata/shaders/programs.bin

Renderer tests: `bash tests/rsx/run.sh`. Switches are in RENDERER.md.

## Play
Build with `run.sh`, then start `Play Killzone 2.cmd`. F11 or Alt+Enter: window or fullscreen. Closing the window quits. Messages go to `last_run.log`.

## Runtime with counts (profile-guided)
**Killzone 3:** the counts are `tools/pgo/runtime_k3.profdata` (CMake's default), made by `bash build/pgo.sh` (two minutes of play). `build/svc` is configured with `-DKZ_PGO_RT=use` since
21 December 2026: the same view at the checkpoint, two runs each by turns: 286.8 against 284.4 fps, the slowest 1 % 178.7 against 167.5. Renew them after larger changes to the renderer.
What follows is Killzone 2's way.

The package exe is built with `-DKZ_PGO_RT=use` and `tools/pgo/runtime.profdata`. To renew the counts after larger changes: configure `build/rt_gen` with `-DKZ_PGO_RT=gen`, run
`EXE=build/rt_gen/kz2.exe python tools/bench/sands.py pg KZ_PGO_OUT=build/pgo_raw/rt.profraw`, then `llvm-profdata merge --sparse -o tools/pgo/runtime.profdata build/pgo_raw/rt.profraw`. Old counts do no harm: functions that changed are built without.

New hooks need three lists: `tools/ppurecomp/hooks.txt`, `runtime/game/k2xpc_game.def` (what the runtime calls) and `runtime/game/exe_exports.txt` (the hook itself); then run the recompiler, `cmake build/svc` and build `kz2 k2xpc_game`. `tools/bench/fnof.py ADDR` prints the recompiled function that contains an address.
`build/ref/rsxreplay.exe` is the renderer pictures are compared with (`tools/bench/replaycmp.sh HEIGHT`); copy a known good build there before changing the renderer.

## Game module with counts (27 December 2026, Killzone 3)
`-DKZ_PGO_GAME=use` builds the translated game code (PPU and SPU) with `tools/pgo/game_k3.profdata`; `build/svc` is configured so. Empty (the default) needs no counts. To renew them after larger changes to the generated code:
configure `build/game_gen` with `-DKZ_PGO_GAME=gen`, build `k2xpc_game`, copy it with `build/svc/kz2.exe` to `build/pgo_run`, run `bash build/pgo_game.sh NAME` (the plaza route) and `bash build/pgo_sections.sh NAME "2 1" "3 3" ..` (sections, four
at a time), then `llvm-profdata merge --sparse -weighted-input=4,ROUTE.profdata SECTIONS.. -o tools/pgo/game_k3.profdata`. The present counts: the route and Evacuation Orders 1, Pyrrhus Evac 3, Six Months On 2, Icy Incursion 3, Stahl Arms 1,
Scrapyard 2, The Reckoning 2, Interception 1. `KZ_GAME_ORDER` (functions in the order of `tools/pgo/order.py`) brought nothing and is not used. The runtime's counts were renewed the same day.
Comparing builds: `build/exeab.sh` (checkpoint) and `build/secab.sh` (any section), by turns. A run cut off by a time limit leaves its game running, and the next one in the same folder is then slow: `build/killmine.sh` first.

## The package (K3XPC, 28 December 2026)
`bash tools/package/make_package.sh` builds `build/pkg` (`-DK2XPC_PACKAGE=ON`: K3XPC.exe, ppurecomp.exe) and lays out `build/package/K3XPC`; `python tools/package/make_zip.py` checks it for game data and makes `build/package/K3XPC-1.0.1.zip`.
The version is in `runtime/res/*.rc`. After new pipelines have been met in play: `kz2 --make-list runtime/game/shaders/pipelines.k3x play/pipelines_known.bin play/userdata/gpu/pipelines.bin` first (LAUNCHER.md).
