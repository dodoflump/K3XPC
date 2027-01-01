# K3XPC on the Steam Deck (Linux)

A native Linux program, not Windows under Proton: the same runtime sources and recompilers as on Windows, built for Linux and packed as one file, `K3XPC-x86_64.AppImage`. It contains nothing of the game: the player's own Deck
builds the game code from the player's own copy, once. Made on 30 December 2026 the way K2XPC's was; what is the same there is described in K2XPC's docs/STEAMDECK.md and not repeated.

## For players

1. Copy `K3XPC-x86_64.AppImage` to the Deck (Desktop Mode), right click it, Properties, Permissions, "Is executable". Start it once: it makes `~/K3XPC` with the folder `UPDATE AND GAME DATA HERE`.
2. Put the game folder, update 1.14 (with its decrypted `EBOOT.elf` and `added_data_ps3.psarc`) and, if there are any, the map packs there, or choose another folder (an SD card, for example) with CHOOSE FOLDER. An `.iso` cannot be opened on Linux: copy its files out.
3. BUILD GAME CODE (once, plugged in), then PLAY.
4. For Game Mode: ADD TO STEAM on the setup screen, or in Steam "Add a Non-Steam Game" and choose the AppImage. The setup screen is steered with the Deck's own buttons there.

Everything K3XPC writes is in `~/K3XPC`: `game` (the built code), `userdata` (saves, settings, shader cache, `k3xpc.log`), `k3xpc.cfg`, `deck.cfg`. `--play` as launch option skips the setup screen when everything is ready. The setup screen, STEADY GRAPHICS
CLOCK, ADD TO STEAM and updates work as in K2XPC; updates look for a file named exactly `K3XPC-x86_64.AppImage` in the newest release.

The game names the Deck's own buttons (A B X Y, L1 R1 L2 R2 L3 R3, VIEW, MENU) when they are what is used, and those of any other controller as on Windows. Gyro aiming with the Deck itself: CONTROLLER page, OFF at first (INPUT_KZ3.md).

Deck OLED (never tried, nobody here has one): its screen runs at 90 Hz and FRAME RATE follows the screen on a first start, but 90 fps are out of reach at 15 W. Set the frame limit in Steam's quick menu (the "..." button, Performance) to 60; Steam then runs the screen at a rate that fits.

## Goal and result

Goal (the user, 30 December 2026): 60 fps at original settings at 1280x800, within the Deck's 15 W, measured at our usual checkpoint (Evacuation Orders, Continue).

Result on an LCD Deck, original settings, 1280x800, in gamescope as in Game Mode with a cap of 60: 59.4 to 60.0 fps on the usual way round the plaza. A cool Deck gives 60.0 (0.1 to 0.4 % of the refreshes without a new picture), one that has been running at full load for hours (processor at 80 to 89 degrees) 59.3 to 59.6
(1 to 2 %). By turns, hot, three rounds each: before the last changes 59.1, 59.0, 58.7 fps, 1 % low 41, GPU 11.5 ms; after them 59.6, 59.4, 59.4 fps, 1 % low 45, GPU 10.1 ms.
Fifteen minutes on end in the heaviest view with the fight going on, packed AppImage, Deck hot (73 degrees): 58.6 fps, 1 % low 41 (55 to 57 in the first two minutes, 59 after that); 51,500 pictures, no crash, memory steady at 1.36 GB, three short gaps in the sound (one right after loading, two at one place).
Without a cap the heaviest view ran at 66 to 69 fps with 15 W used up (short runs).

**The rest of the campaign** (`tour.sh`: 20 sections, 14 seconds each from the section's start, walking, turning and shooting without a pause; no window, cap 60, graphics chip at 1000 MHz). Fps and 1 % low, before and after the last changes (light probes, effects with the card's own
arithmetic, effects at the console's 640x360). The 14 seconds contain the moments right after loading. Differences of 0.3 fps and of a few fps in the 1 % low are scatter.

| Section | before | after | GPU ms | W |
|---|---|---|---|---|
| Evacuation Orders 1 / 3 / 5 | 59.9 (50) / 58.0 (33) / 60.0 (52) | 59.9 (53) / 59.4 (30) / 59.9 (55) | 9.3 / 10.2 / 8.7 | 13 / 13 / 14 |
| Pyrrhus Evac 1 / 2 / 3 | 57.8 (38) / 59.9 (46) / 60.0 (50) | 59.7 (44) / 60.0 (54) / 60.0 (51) | 13.1 / 9.8 / 9.0 | 15 / 13 / 13 |
| Six Months On 1 / 3 / 5 | 60.0 (53) / 59.3 (38) / 57.1 (36) | 60.0 (50) / 59.5 (36) / 58.6 (37) | 9.8 / 9.2 / 9.4 | 11 / 11 / 15 |
| Icy Incursion 1 / 3 / 6 | 48.3 (33) / 57.1 (29) / 59.5 (44) | 54.5 (38) / 58.2 (31) / 60.0 (51) | 12.0 / 9.6 / 12.8 | 15 / 12 / 15 |
| Stahl Arms 2 / 4 | 59.6 (42) / 59.8 (41) | 59.6 (40) / 60.0 (48) | 9.7 / 10.0 | 12 / 8 |
| Scrapyard Shortcut 2 / 4 | 60.0 (49) / 59.9 (50) | 60.0 (50) / 60.0 (51) | 9.0 / 10.6 | 11 / 15 |
| The Reckoning 1 / 3 | 60.0 (48) / 59.9 (41) | 59.9 (50) / 59.9 (41) | 8.7 / 8.7 | 10 / 11 |
| Interception 1 / 3 | 59.9 (51) / 58.7 (37) | 60.0 (49) / 58.6 (40) | 10.3 / 11.4 | 10 / 15 |

Below 60 for good: only the opening of Icy Incursion (the flight over the sea, 118 ms of processor time a frame: 8 threads at 3 GHz are full and the 15 W used up). Its time is spread thinly: the largest single program, skinning (wws55), is 11 % of it.

## Online play

ONLINE on the setup screen, once the game is ready, as on Windows ([ONLINE.md](ONLINE.md)). It is off until a server is chosen there. Everything goes with the Deck's buttons: right and left change between the buttons and a list, and names are typed on a keyboard drawn on the page, or on Steam's (STEAM + X, or STEAM'S KEYBOARD).
An invitation is a copied link or a `.k2invite` file. CHOOSE FOLDER, REBUILD GAME CODE, REMOVE 3D FILMS, the graphics clock and CHECK FOR UPDATES are under TOOLS once the game is ready.

- **A socket has a number that is never used again**, and closing it wakes whoever waits for it. On Linux itself that thread would wait for ever, or read what is for the next socket (`tests/online/test_sockets.cpp`, the same checks on both systems).
- **The player's key** is sealed with a secret of this user, `~/.local/share/K2XPC/online-secret` (the account is the same one in K2XPC), as Linux has nothing like DPAPI that is there in Game Mode. Without that file `player.cfg` cannot be read; a saved account file can.
- Tests: `online_tests` needs no game. `KZ_UI_SIZE=1280x800` sets the size of the page that `KZ_UI_OUT` writes, `KZ_LAUNCHER_CLIP=FILE` stands for the clipboard, `KZ_ONLINE_PUBLIC=FILE` for the list of public servers.
- Not tried on a Deck yet, only on a Linux laptop.

## How it is made

| Part | Where |
|---|---|
| The part of Win32 the runtime uses | `linux/include/winlite`, `linux/src/winlite.cpp` |
| Online play: Winsock, and Windows' cryptography, certificates and TLS, for the shared sources | `linux/src/winsock.cpp`, `linux/src/wincrypt.cpp`; Mbed TLS, `linux/mbedtls` |
| Window, controllers, text, films, Steam's library, setup screen | `linux/src` (as in K2XPC) |
| The graphics clock (1000 MHz while playing) | `linux/src/deck_clock.cpp` |
| Game code in large pages | `linux/src/huge_text.cpp` |
| SPU programs that need not be copied | `linux/src/block_copy.cpp`, `job_tables.inc` (made by `linux/tools/job_tables.py`; again whenever `generated/spu` was made anew) |
| The main thread's waits | `linux/src/waits.cpp` |
| What the game module sees instead of Microsoft's words | `linux/game/prefix.h` |
| Counts for the compilers (game code, runtime) | `tools/pgo/game_linux_k3.profdata`, `tools/pgo/runtime_linux_k3.profdata` |
| Package | `linux/tree.sh`, `linux/pack.sh` |

Rule: neither `runtime/include/kz` nor the recompilers nor the Windows sdk change for Linux, or every Windows player has to build again. What Linux needs differently in the game code goes through `prefix.h` and flags (`linux/targets.py`
for development, `game_build.cpp` for the player's Deck: keep the two alike).

Once before the first build: `bash linux/sources.sh` fetches and checks Mbed TLS 4.1.2, for online play.

Building, on Windows from `port/`: `. ./env.sh; . linux/tc.sh; python linux/ninja.py; ninja -f build/linux/build.ninja build/linux/K3XPC` (also `build/linux/k3xpc_game.so`, `ppurecomp`, `jobrun`, the test programs). With counts: `KZ_PGO_RT=use`.

## Speed: where it went and what was done

The processor sets the pace, not the graphics chip (12 ms of 16.7 at 1000 MHz). The Deck has 4 cores with 8 threads; the game keeps about 11 threads busy. Most of the work is the SPU programs, and what slows them there is not
arithmetic but their size: 32 KB of instructions fit beside a core, a frame runs through 8 million refills from the second cache.

`linux/tools/jobrun.cpp` runs captured SPU jobs again with the code of any game module, `jobcmp.py` compares modules with it, weighted by what a frame of the heavy view needs. Within 0.5 %; comparisons in the game vary by 5 %, because the
number of draws does. All variants compute the same bytes. Cycles against the plain build:

| Change | Gain |
|---|---|
| Counts of the game code, rarely used parts apart (`-fsplit-machine-functions`) | 6.0 % |
| `-mtune=znver2`, no unrolling, no automatic vectors, ext-tsp order, no padding of loops | 1.4 % |
| The two rare float paths keep all registers (`KZ_RARE_KEEPS_ALL`) | 2.4 % |
| Game code in 2 MB pages | 0.6 % |
| All local stores in one 2 MB page | 0.6 % |

`-Os` was worse than counts alone, `-mno-vzeroupper` brought nothing. Five SPUs instead of six: no difference.

**SPU programs are not copied.** Whenever an SPU changes to another job it loads that job's program (up to 120 KB): 2.7 % of all time, besides what it pushes out of the cache. The translation runs instead and never reads the
instructions, so only the header, the jump tables among the instructions and the constants are copied. Checked with rubbish in the instructions' place (`KZ_JOB_TEXT=poison`; `NOTEXT=1` for jobrun): the same results. The first attempt left out
the jump tables too, and that check caught it.

At 60 fps on the usual way round the plaza, before and after these changes (two rounds each, by turns): 85 to 87 ms of processor time a frame before, 77 to 78 after; 1 % low 43.9 before, 48.6 to 51.1 after.

**The light probes** (`runtime/src/probe_search.cpp`, `linux/game/spu_after.h`). The job Gfx.LightProbes (wws15) looks for the four nearest probes of every object in a tree of up to 190 KB. Two things made that dear, most of all in Icy Incursion (22 ms
of processor time a frame in its first section):

- Its float arithmetic always fell into the slow exact form (`ext_fma`): the fourth lane of its vectors is unused and holds a mark that is no number, and the test for the fast form looks at all four lanes. The search is written by hand now, with the same steps
  and the same result, for the case that occurs; anything else is left to the translated code. 53,000 -> 17,200 cycles a job. (The same would help on Windows, in the recompiler: tests that ignore unused lanes. It would change the recompiler's hash, so every player would build again: something for the next time that
  is needed anyway.)
- The tree is loaded into the local store 90 to 155 times a frame, 29 of the 48 MB that all SPUs copied there. The search reads it where it lies in memory and copies only the four nodes it found. A tree is known by its address, length and first and last node, learned at its first search; if another program than wws15
  follows, or a search the short form does not take, the copy is made after all.

`KZ_PROBES=0`: the translated code; `copy`: the tree is always copied; `poison`: rubbish where it would be; `2`: also what the translated code leaves on its stack (to compare whole local stores). Checked: 107 captured jobs of four sections give the same local store and memory as the translated code; `SPARED=1 jobrun`
gives the same with rubbish in the tree's place, for 127 jobs of six sections. Icy Incursion 5/1: 47.8 -> 53.6 fps, 142 -> 120 ms of processor time a frame.

**Left out on purpose.** The runtime built with counts (`KZ_PGO_RT`, `PGO=1` for tree.sh) measured no faster than the plain build. The renderer's waits are 1.3 % of the time.

**The graphics chip.** At a cap of 60 both share 15 W, so what the graphics chip saves the processor gets.

- *Effects at the console's size.* A first start on Windows takes POST PROCESS RESOLUTION from the picture (720 lines here), but "original settings" on a Deck means the PS3's 640x360: the first start there is ORIGINAL (`original_first` in `port_settings.cpp`). That alone was slower at first (16.2 against 15.0 ms), because the exact
  shaders imitated the SPU's rounding with integers. With the card's own arithmetic it is 13.1 ms (POST_KZ3.md, "With the card's own arithmetic").
- *Depth read where it is* (`vk.depth_direct`; RENDERER.md, TK_DEPTH): fog, lights and particles read the depth buffer. AMD has no 24-bit depth, so each read went through a converted copy. RADV reads the 32-bit image itself and the program rounds to 24 bits. 107 reads a frame, 5 conversions left; 42 surfaces of two recordings are the same
  byte for byte either way. The gain is small here, 0.1 ms.
- What is left in the heaviest view (Pyrrhus 3/1): the G-buffer 3.7 ms, MLAA 2.4, conversions of the depth for eight draws that write the depth they read 1.5, lights 1.3.

**The steady clock.** Steam puts its own stored value (1200 MHz) back whenever the charger is plugged in, pulled out or wobbles. The program took that for the player's wish, let go, and the chip stayed at 1200 MHz even after the game had ended. Now the same foreign value is overruled each time (looked at every 5 s); a second, different one is the player's
and is left alone.

## Different on purpose

- **AMD's compilers round `packHalf2x16` toward zero** (RADV: 1,526 of 1,624 fragment programs with values one step too low, 185,852 of 360,234 values). On RADV the shaders convert through real 16-bit floats instead (`vk.real_half`, `pack2()` in `shader_fp.cpp`).
  The conversion must be marked NoContraction: where a value moves from one half register to another, the two XORs with the uniform cancel out and Mesa then drops the conversion to 16 bits and back, which left 18,911 values unrounded. Now 149 programs and 1,407 values differ, the
  very same as on NVIDIA under Windows. `KZ_REAL_HALF=0` switches it off. Speed: no difference. AMD's compiler for Windows (amdllpc of the Radeon GPU Analyzer, gfx11 and gfx12) makes `v_cvt_pk_rtz_f16_f32` of it as well, and `v_cvt_f16_f32` with real 16-bit floats; nothing was changed there.
- **The Deck's own button names**: `pad_deck_prompts()` in `input.cpp`, `KZ_PROMPTS=deck` for tests (INPUT_KZ3.md).
- What K2XPC's docs/STEAMDECK.md lists: `_exit` at the end, one thread for windows and dialogs, FFmpeg's decoder and SDL as libraries of their own.

## Tests on the Deck

Nothing of a test may appear on the player's screen or in their K3XPC folder: a hidden gamescope with its own XDG_RUNTIME_DIR. What has to outlive the SSH connection goes through `systemd-run --user`, or SteamOS ends it with the connection.

| Script (`build/linux` and `build/linux/deck`, copied to `~/K3XPC/dev`, which is deleted after the tests) | What for |
|---|---|
| `gs.sh NAME SECONDS` | the checkpoint with a window in a hidden gamescope: how many refreshes had no new picture |
| `sound.sh NAME SECONDS` | the same with sound into a silent output of its own, recorded and searched for gaps; everything of the game stands still for 20 s in between |
| `ui.sh NAME KEYS SECONDS` | the packed AppImage's setup screen; `uis.sh NAME` fetches the page as a picture |
| `pics.sh NAME STEPS` | pictures of menus and of the game after given button presses |

`tour.sh OUT SECONDS "L/N .."` goes through sections of the campaign (needs `levels.gum`, the test page), `play.sh NAME SECONDS` starts the packed AppImage with `--play` and presses X.

30 December 2026: no gap in the sound while playing, none after the standstill either, and the game went on. Real sleep was not tried (nobody could have woken the Deck). rsx_tests 611 checks (`--no-validate`), spurs_tests 77,179, services_tests by name: store 701, savedata 49, mix 8,210, clock 8, ring 31, system 4,046: no failures (its other parts want Killzone 2's films). gpu_post: 13 of 13 captures the same byte for byte with the card's own arithmetic as with integers.

`build/linux/kz3deck.py` (on the Deck in `~/K3XPC/dev`) starts the checkpoint without a window and walks: ROUTE=2 (default) round the plaza, ROUTE=3 the heaviest view. FPS=60 for the cap. `PERF=5`, then `threads.py`, `parents.py`, `show.py`.
Switches for comparisons: `KZ_JOB_TEXT=copy`, `KZ_LS_ALONE=1`, `KZ_HUGE_TEXT=0`, `KZ_WAITS=0`, `KZ_CLOCK_MHZ`.
