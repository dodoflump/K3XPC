# The launcher and the package (28 December 2026)

What a player gets is a folder `K3XPC` without anything of the game: `K3XPC.exe` starts the launcher, finds the player's own copy, builds the game code from it and has the graphics driver compile every
shader. It is K2XPC's launcher made over for Killzone 3 1.14: `runtime/src/launcher.cpp` (window), `launcher_data.inc` (finding the copy), `game_build.cpp` (building), `updater.cpp`, `iso.cpp`, `runtime/skip`
(`K3XPC Skip Launcher.exe`: straight into the game). Left out on purpose: the PS3 controller setup. The map packs are optional (see "Map packs" below).

## What it looks for
Folders of any name in `UPDATE AND GAME DATA HERE` (or the one from CHOOSE FOLDER): the disc BCUS98234 (USA), BCES01007 (Europe) or BCAS25008 (Asia; all the same data; a folder with PS3_GAME, or a decrypted .iso), update 1.14 with a decrypted `USRDIR/EBOOT.elf` and both
`patch_data_ps3_sp` and `_mp`, and the update's decrypted `added_data_ps3.psarc` (the update's versions of the multiplayer maps, for BOTZONE; required since 28 December 2026 at the user's wish: `Status::no_added_data`.
The game itself still has its way without it, `k3_without_added_data`, so a file that vanishes later is no crash). Checked before the long build: the EBOOT's segments by SHA-256, the archive by its table (is it the
game's, is it whole). K3XPC only reads these files and decrypts nothing.

## Map packs (DLC), optional
Asked for by the user on 28 December 2026: optional, and their shaders are only compiled when they are there.
- `dlc_1_data_ps3.psarc` to `dlc_3_data_ps3.psarc`, decrypted by the player, anywhere in the data folder. Which pack a file is, is told by its content (`dlc_check`, game_build.cpp: the archive's table, whether it is whole, the name of
  its first level). A row DLC says `none (optional)`, which packs are used, and which are still encrypted or damaged; those are left out and never stop the game. Killzone 2's packs have the same names and are told apart. Cases: `build/dlccases.py`.
- The game asks for `/dev_hdd0/game/<ID>/USRDIR/dlc_N_data_ps3.psarc.edat`; `fs.cpp` gives it the plain file (`KZ_DLC_1` to `KZ_DLC_3`, `-` = none).
- Shaders: `--pack N FILE` for `--prepare-shaders`. The programs of a pack are read into `programs_ahead_dlcN.bin`; `sdk/shaders/pipelines_dlc.k3x` lists 881 pipelines the packs' maps draw (hashes only, `tools/shaders/k3x_minus.py`). Without a pack
  nothing of this runs: 38,170 shaders, as before. With all three: 45,736. `gpu/packs.txt` remembers which packs are done: one added later makes the launcher offer PREPARE SHADERS, which compiles only what is new (12 s on the PC here).
  AMD: the 3,832 modules only the packs bring, and 358 more for cards without D24S8, through AMD's compiler for RDNA 3 and 4 and `spirv-val`: 0 failed.
- BOTZONE: Warzone gets Salamun Market, Stahl Arms, Lente Missile Base and Radec Academy; Guerrilla Warfare gets Blood Gracht and Mobile Factory, and **The Junkyard (MP_09) and Tharsis Depot (MP_16)**, which the game itself leaves out: its data has a list
  for online and one for BOTZONE per pack, and these two are only in the first. `kz3_botzone.cpp` adds them (the user: "a nice bonus feature"; `KZ_BOTZONE_MAPS=0`: as the game has it). The levels hold the same data for bots as the others.
  Matches to the end on both, then on to the next map: no fault. Kills with 8 recruits: The Junkyard 93 in 15 minutes; Tharsis Depot 24 in 6 minutes beside 30 on Blood Gracht and 35 on Mobile Factory, but only 17 in 11 and 12 in 15 in
  two other matches: the bots keep apart there more. Why the game leaves the two out is not known.

## Without the window
For launchers and scripts; without these arguments nothing is different. The player's files by their paths instead of the data folder: `--game=PATH` (the folder with PS3_GAME, or the .iso), `--update=PATH` (the update's folder, or
one that holds it), `--dlc1=FILE` to `--dlc3=FILE` (a map pack each, in any order). What is not given is looked for in the data folder. The checks are the window's.
- `K3XPC.exe --prepare ..`: checks the copy, builds the game code and prepares the shaders, with lines `progress 0.42 Compiling ..` on the console. Ready already: ends at once with 0. It can be ended at any time and started again.
- `K3XPC.exe --play ..`: straight into the game, as the skip launcher.
- `RECOMPLAUNCHER=1` (RecompLauncher sets it; `recomplauncher.json` is its file): no update check, no update button, and `--play` never opens the window: when something is missing it ends with one of these codes.

Exit codes: 20 no game, 21 the .iso, 22 another disc, 23 data_ps3.psarc, 24 no update 1.14, 25 its patches, 26 its added data, 27 no EBOOT.elf, 28 EBOOT encrypted, 29 another EBOOT, 30 a map pack given is of no use (`--prepare` only),
31 not built yet (`--play` only), 32 building failed, 33 preparing the shaders failed, 34 another `--prepare` is running, 35 its folder cannot be written to. What is wrong with a file is said as `wrong-input game|update|dlcN WHY`, too.

## Look
A red hologram on black as the PS3's own menus: list on the left between glowing brackets, scan lines, sparks. Every shape is our own; the picture behind it is the player's PIC1. What moves is worked out on the CPU into
a 320x180 picture (half a millisecond), without gradient brushes (K2XPC's issue 25: their transparency did nothing on a player's PC).

## Building on the player's PC
PPU and SPU recompilers, clang-cl 19.1.5 for 792 files, link to `game/k3xpc_game.dll`, then the shaders. Flags and counts (`sdk/game_k3.profdata`) as in development. The exe and the package's clang are the same version, so
the quick convention between SPU functions (`preserve_none`) stays; `make_package.sh` refuses to go on if they differ. The linker's list is written as UTF-8: before that a folder with an accent could not be built in.

### Faster since the evening of 28 December 2026 (the user: "just make sure nothing breaks")
First launch on the PC here (i7-13700KF, RTX 3080, shaders the driver had never seen, three runs each, `build/firstbuild.sh`): **106.0 to 106.9 s before, 88.0 to 90.8 s now**; until the shaders 67 s before, 54 s now. The shader step (33 s) is
the graphics driver's own work and stays. A PC with little memory gains far more: told of 4.6 GB free, the build here takes 91 s with 13 compilers; the old rule allowed one, which would compile for about 9 minutes (worked out from a sample of 47
files, not from a real 8 GB PC).
What comes out is the same, byte for byte: all 792 objects, `k3xpc_game.dll`, `pipelines_known.bin` and `programs_ahead.bin` against the build before (`build/samebuild.py`; only the times of day the compiler and linker write into them differ).
- **Compilers at once.** AUTO reckoned with 1.5 GB for each. Measured: 239 MB for the one that needs most, half of them under 61 MB. Now 256 MB each, 1 GB stays free. The PC here: 16 instead of 13. A PC with 4.5 GB free: as many as it
  has threads, up to 13, instead of 1.
- **At the same time.** The PPU and SPU recompilers run side by side, compiling begins with the PPU files while the SPU ones are still being written, and the game's archive is read for its shader programs meanwhile (`--read-shaders`). Not with
  THREADS set below the PC's own, nor with less than 3 GB free: then one after the other, as before.
- **The SPU recompiler** compared the texts of its expressions; now it compares the expressions (`pairs.py`, `before`; 320,000 random pairs in `tests/spurecomp/test_before.py`) and takes at most 8 workers: 9.6 to 6.5 s.
- **`spu_ops.h` is compiled once** and shared by the 337 SPU files, as `ppu_funcs.h` was for the PPU files: a seventh less for them.
- Tried and left out, no gain: warnings off (`-w`), the segment heap for clang. A clang of our own, trained on this code, would be an unknown unsigned program on players' PCs: false virus alarms.

**When something goes wrong** (`build/buildcase.py`). A compiler that fails no longer ends the build: a quarter fewer run at once from there on, the file gets a second try, and a third with nothing beside it. CANCEL ends the recompilers too, with
their workers, instead of waiting for them. No box of Windows' waits for a click when one of these programs crashes, and clang leaves no copy of the source
in the temporary folder then. Tests: `KZ_FREE_MB=N` (a PC with less memory), `--build-game .. --cancel-after N`.

## Shaders
`K3XPC.exe --prepare-shaders` (its own process, `gpu/pipeline.cpp`):
1. `sdk/shaders/pipelines.k3x` lists 7,828 pipelines by the hashes of their programs and their render state, no code (`kz2 --make-list`). The programs come from the player's archive and EBOOT, and
   `game/shaders/pipelines_known.bin` is made from both on the PC.
2. All of them, and the 30,343 halves of every program in the archive (RENDERER.md), are compiled into the driver's cache: 25 s on an RTX 3080 with 16 threads.
3. **A shader that stops the driver** must not keep a player from the game (K2XPC's issue 6: one bad entry and the game never started again). The process notes what each thread is compiling in `compiling.bin`; when it dies
   in the middle, it is started again and tries the suspects one at a time; the culprit goes into `userdata/gpu/refused.txt` and is left out from then on, in the game too (a draw that needs it is skipped and logged). Another driver version
   starts with an empty list. Test: `KZ_TEST_CRASH=ID`.

### Checked for every shader
| What | How | Result |
|---|---|---|
| The programs do what the RSX does | `tools/shaders/ahead_pack.py`, `rsx_tests programs`: all 1,402 vertex and 3,880 of 3,882 fragment programs against the reference evaluator (it follows no loops or conditions: two are left out) | 0 wrong |
| Valid SPIR-V | `KZ_SPV_DUMP=DIR`, `spirv-val`: 22,740 different modules, and the 308 others that cards without D24S8 (AMD) get | 0 invalid |
| NVIDIA | the whole preparation, RTX 3080 | 38,170 of 38,170 |
| AMD RDNA 3 and RDNA 4 | `tools/shaders/check_amd.py`: AMD's own compiler (amdllpc, Radeon GPU Analyzer 2.15.1), the same 23,048 modules; `check_own.py`: the port's 22 own shaders in 399 variants (RDNA 3) | 0 failed |

This found a gap: **three vertex programs have a forward branch (BRI)**, which was not translated, so what they draw was left out. Now both ways are worked out and each vertex keeps the results of its own.

A second gap: some programs are in the archive more than once with the same code and other names, and only the one found first by any of the reading threads was kept, so a few dozen halves came and went from run to run. All are kept now, in a fixed order: two runs give the same set.

## Package
`bash tools/package/make_package.sh` (toolchain from `get_toolchain.sh`) lays out `build/package/K3XPC` from `build/pkg`. Never in it: `pipelines_known.bin`, `pipelines.bin`, `programs_ahead.bin`, `generated/`.
**False virus alarms** (K2XPC 1.1.2 had one, `Wacatac.B!ml`, a guess of a learning model): what honest means can do is done. Every program of ours has version details and a manifest (never administrator rights), nothing is packed or hidden,
scripts that are not needed are not there. Defender finds nothing in the folder or the zip. Without a paid signature nobody can promise that a model never guesses wrong; such an alarm is reported at microsoft.com/wdsi/filesubmission.

## Tests
`KZ_LAUNCHER_SHOTS=DIR` draws off-screen, a PNG every two seconds; `KZ_LAUNCHER_KEYS="5:enter,330:esc"` presses keys; `KZ_SDK_ROOT`, `KZ_NO_UPDATE=1`, `KZ_KEEP_BUILD=1`, `KZ_LAUNCHER_COST=1`; for the updater `KZ_UPDATE_LIST`, `KZ_UPDATE_AS`, `KZ_UPDATE_FAIL_AT`.

`build/pkgplay.sh INSTALL RUN` starts an installed package as a player does (Skip Launcher) up to the main menu; `build/cases.py` shows the launcher with a missing update, encrypted files and another game.
- 1.0.2, 29 December 2026: the launcher of 1.0.1 updated itself from the public release (3 of 328 files new, all equal to the zip).
- 1.0.3, 29 December 2026: the launcher of 1.0.2 updated itself from the public release. The note in the data folder stays the old one: the updater leaves that folder alone.

## REMOVE 3D FILMS (issue 10, 29 December 2026)
The disc has 62 films for the 3D mode only (`MOVIES/STEREO`, `MOVIES/TABOO/STEREO`, 16.0 GB as Explorer counts, 17.2 billion bytes). The launcher offers to delete them in the player's folder when the game is there (states "ready" and "needs build"),
never for an .iso or a read-only volume. It asks first ("NO, KEEP THEM" is chosen), deletes for good and says what came of it. `films3d.h`: only files `<name>_3D.BIK` right in a folder STEREO whose normal film `<name>.BIK` is there; each one is looked at again before it goes.
In 3D the game then plays the normal film flat (`kz3_films.cpp`, hook 8EF5BC): before, it skipped the film. The rest of `TABOO` holds normal films and stays.
Tests: `build/films3d_test.cpp` (24 checks on made-up folders). Test the button only on a copy made of hard links, never on a junction to the real disc folder.


- 1.0.4, 29 December 2026: the launcher of 1.0.3 updated itself from the public release.
