# K3XPC: Killzone 3 (update 1.14) on PC: status

K3XPC is its own project. This tree started on 20 December 2026 as a copy of K2XPC (Killzone 2), whose own status is kept in `STATUS_KZ2.md`;
K2XPC's folder is only read, never changed. The program and library still carry K2XPC's file names (kz2.exe, k2xpc_game.dll) until they are renamed. Goal: the original
engine recompiled (no rebuild), the picture as on the PS3 (reference: the PS3 walkthrough video next to the game), 60/120 fps and more,
1080p/1440p/2160p.

## The copy
- Disc BCUS98234 (USA, 01.00) in `KILLZONE 3 USA BRAZIL`; update 1.14 in `BCUS98234` with a decrypted `USRDIR/EBOOT.elf`.
- The update's `added_data_ps3.psarc.edat` is NPDRM-encrypted. We never decrypt; the player may put a decrypted copy, `added_data_ps3.psarc`, beside it (22 December), which the port then uses.
  Not opened so far in the boot.

## Recompiled
- PPU: 58,708 functions, 3,703,526 instructions, 417 imports, 0 unhandled instructions (`tools/ppurecomp`, no hooks yet).
- SPU: 92 programs, 825,759 instructions, 0 unhandled (`tools/spurecomp`). Changes to find them: the end of the file (not KZ2's 0xE40000) and the
  PPU ELF's sections bound the images; a section-less SPU ELF (elf14, the EDGE zlib inflate task) takes its code from its segments and its
  identity from its first 16 bytes. Killzone 2 1.29 scans exactly as before.
- **Register optimisation**: the proof that functions restore r14-r31 etc. fails for 32,559 Killzone 3 functions, and the generated code was
  then wrong (first malloc). `KZ_PPU_PLAIN=1` code is used for bring-up; being fixed in `tools/ppurecomp`.

## Runtime changes for Killzone 3
- `KZ_GAME=3` (CMake): K2XPC code made for Killzone 2 addresses is off (the 1.28 data check, the vertical blank tweak, a poll speed-up, the
  menu page additions). The game module exports only `kz_game_link`; the runtime's calls of Killzone 2 functions resolve against
  `runtime/game/kz2_calls.def` (delay-loaded: reached, they stop with an error). K2XPC's 27 hooks are in `hooks_kz2_129.txt`; none of
  them was found again in Killzone 3 by `tools/versions/match.py` except the EDGE animation library's (0x39E1E8 -> 0x9040E0): the
  engine's code differs throughout, so every hook has to be found anew.
- New: `sys_crash_dump_set_user_log_area`, `cellGameDataCheck` / `cellGameCreateGameData` (the update's folder counts as game data, as on a
  console), `cellGameGetBootGameInfo`, `cellFsGetFreeSize`; lock-free queues on a SPURS instance (`spurs | 1`); 40 more import names
  (Move, camera, voice).

## Boot so far (`build/run3.sh`; with menu presses: `KZ_PAD="15:cross,22:cross,29:cross,36:cross"`)
- **First pictures (20 December 2026)**: the SETUP screen (controller mapping), the main menu and CAMPAIGN > SELECT DIFFICULTY render at 1920x1080
  through the Vulkan renderer, 72 fps, ~180 draws a frame; scripted pad presses work (cellPad, no hooks needed).
- Fixed on the way: the EDGE zlib queue (direction 3) and the task module id "TK" at LS 0x1E8 (agent, docs/SPURS.md); `sceNpDrmIsAvailable2`
  (the encrypted added_data_ps3.psarc.edat is "not available", as K2XPC answers; the game goes on without it); trophies' required space;
  PS Eye and Move start with nothing attached; `cellPadPeriphGetInfo`; syscall 324 (memory container, as 341); ready count swap/CAS/add;
  tasksets version 2; task save configurations {area, size, LS pattern} (Bink); every executable section of an SPU ELF (.init, .reload, .fini).
- **Register optimisation**: the recompiler now proves all 58,287 functions (agent; the cause was one SNC function with variable-size stack
  space, address-taken, whose unproven set spread through every indirect call, and a fallback that did not write back saved registers).
  Killzone 2's output is byte-identical. The game is still built with plain code until a run of the fast build is checked.
- **Bink plays** (event flags set from the PPU, agent): the epilepsy warning, the whole intro movie, the KILLZONE 3 title with its attract movie,
  the main menu (Campaign, Co-op, Multiplayer, Botzone, DLC, Options, Credits), Campaign > Select difficulty, START GAME, the level's loading movie.
- The fast register code is used again (the agent's check: same screens and speed as plain).
- Fixed after that: `cellSysCacheClear`; tasks version 2 with join (Havok); 130 functions the game reaches only through code addresses it
  builds itself (lis + addic, then bctrl), now found by the recompiler.
- Havok (agent): version 2 tasksets laid out as the SPU library expects (size 0x2900, two lv2 event flags, task records at 0x1980); SPU-created
  sub-tasks run and are joined. Cooperative threads (agent): Killzone 3's save points (0xC59F4, 0xC5A08), restore through the scheduler and
  the fiber start 0xC5C64 (fiber.cpp, Killzone 3 mode); Killzone 2 byte-identical.
- Fragment opcodes PKG/UPG (0x2C/0x2D) with an INFERRED sRGB curve; 6 more functions reached through built code addresses (window widened).
- The first level loads and the engine draws it. Textures read with gamma whose remap reaches alpha, and B8 / G8B8 with gamma, are uploaded
  remapped into B8G8R8A8 with an sRGB view (agent; rsx_tests 298 checks).
- **Gameplay renders**: the first hall plays for about 9 minutes at 1080p, ~72 fps, and matches the PS3 video side by side (build/runs/k3g/cmp_256.jpg)
  (the first-person rifle was missing until 20 December 2026: a recompiler fault, see the last entry). The visor lines look stronger than on the PS3; likely the PS3's near
  depth of field blurs that corner (INFERRED, not settled).
- Fixed: the halt in elf10 (Havok's SPU task library, creating an elf11 sub-task) at 1CDD0 after ~9 minutes of play: a sub-task that ended before its creator was done was joined by another creator's sweep; the end of a task is now published only once its creator is done (SPURS.md, Version 2 tasksets).
- Testing: live pad control (`KZ_PAD_LIVE`, `build/live.sh`, `build/waitfor.sh`, `build/look.py`); the intro cannot be skipped (about 3 minutes).
- Reference frames: `reference/kz3/` (from `KILLZONE 3PS3.mp4`, 1080p60, 239 minutes).
- **The first-person arms and rifle are animated and seen (20 December 2026)**, in the lower right as on the PS3 at 256 s (build/runs/k3g/cmp_256_fixed.jpg: PS3 above,
  port below). Cause: a fault of the PPU recompiler's register analysis. The arms' representation (vtable 0xF7E640, built by sub_008774C8) keeps two poses and
  swaps them once a frame in sub_00879F28, which the engine calls through a callback list of the manager at [0x13D7C18] (added by sub_00378050, run by
  sub_00378A70). Each entry is called through a thunk (0xCA9C54) whose r3 = 1 means "call me again"; the thunk is reached only through a code address the
  game builds itself (lis + addic, stored, then bctrl), and functions found that way were not counted as called through a pointer, so their r3 was never handed
  back. The manager read 0 and dropped the entry after the first call: the anim job (wws56) wrote every new pose into the buffer that had become "previous",
  and the skinning job (wws55) kept the arms in the pose of their first frame, below the screen. 136 such functions in Killzone 3 (126 callbacks), all fixed in
  `tools/ppurecomp/main.cpp` (they count as "taken" now); test `tests/ppu/built_calls.sh` (an independent scan; with the old recompiler 136 of 136 fail).
  Killzone 2 1.29 has two such functions (0x16190, 0x10AC0): its output now differs in 2 files, only by results handed back (r3 of 0x16190; r4/f1 reloaded
  after the call at 0x41874), which the analysis had found unread by direct callers; the Killzone 2 tree was not regenerated.
  Found with `KZ_JOB_TRACE` (SPURS.md: every transfer of every job for some flips) and the live-process tools in tools/debug (README there).

- **Controllers (20 December 2026, docs/INPUT_KZ3.md)**: PS4, PS5 and Xbox controllers as in K2XPC; valves and charges with the motion sensors (PS4/PS5) or
  LB+RB and the left stick (Xbox), not yet tried at one. Xbox prompts: the button sheet (the same picture as Killzone 2's), menus ([A] SELECT [B] CLOSE seen)
  and the five controller hints in 20 languages (hooks 5B0DF4, 12F468, 82B424, 82B644; `tests/text/run_kz3.sh` 0 wrong). The keyboard's menu keys no longer
  press controller buttons in play. The texts' language comes from the films' subtitle files. Analysis tools in `tools/kz3/`.

- **Black screen after the first level (20 December 2026)**: fixed. A minidump of the user's hang showed the engine's main thread in `cellSpursJoinTask2` from
  Havok's teardown of its taskset (sub_0090C444, reached from the level's unload: 0x1B3254 -> 0x90A104 -> 0x90FD50 -> 0x90FC20), which joins every task number
  from 0 to 127, used or not, and ignores the results. Only number 2 held a task (created on the PPU, ended); our join waited for number 0, which held none,
  for ever. The rest looks like a consequence (INFERRED): the GPU queue sat at a jump-to-itself (IO 0x906D8) that a job of the frames the main thread no longer
  made would have replaced, and all SPU worker threads were asleep. Joins now read the enabled set and the task's record (SRCH for a number without a task, INFERRED code), and
  `cellSpursDestroyTaskset2`, which comes right after and was missing, is implemented (docs/SPURS.md, Version 2 tasksets). Seen working: quit to the main menu
  from the level twice ("taskset ... destroyed, lr 0090C4B8") and loading the level again; the level end itself was not replayed in a test.
  The player then went from the prologue into Flooded Pyrrhus (20 Dec 2026): the level end works.
- When the game exits (closing it, `quit`), its last call before `exit` is system call 988 with (1, 0) (sub_00ABF458). It is a debugging call about the PPU
  exception handler; it is answered OK with one log line, as RPCS3 answers it (imports.cpp). Quitting now ends with status 0.
- Flooded Pyrrhus stopped at "texture unit 0: signed or biased remapping (60011101)": unsigned remap BIASED (address bits 12-15 = 1), which Killzone 2 never
  used. The channels the remap takes from the texture read as 2v - 1, done in the fragment program after the sample (PipeKey/FpOptions::expand, 4 bits per
  unit; Fp::sample). Pipeline lists from before (8 bytes shorter keys) are read with zeros there and rewritten. Two rsx_tests checks. Signed remapping
  (bits 24-27) and biased float or depth formats still stop with a message.
- The same texture then stopped at "signed texture (F2022000)": G8B8, linear layout, texel coordinates (format EB), all four channels signed, with the biased
  remap as well; drawn by a new fragment program of 3344 bytes (75 constants) a few seconds after a Flooded Pyrrhus checkpoint, both times (INFERRED: a water
  ripple normal map). Signed textures are now created as the format's SNORM twin (TexDesc::sign; B8, G8B8, X16, Y16_X16), the same bytes. Signed channels
  are not expanded by the biased remap (INFERRED from RPCS3). Only all four channels signed is done; some of them still stops. Four rsx_tests checks (304).
  Seen in the player's log: the biased draw ("channels F"). Not yet seen in a test run: what makes the game draw it was not found (standing, aiming,
  firing, turning around at the checkpoint did not).
- PC SETTINGS (20 Dec 2026): in the main menu below OPTIONS and last in the pause menu's OPTIONS, with GRAPHICS: RESOLUTION, FRAME RATE, CUTSCENE FRAME RATE
  (port_menu.cpp, Killzone 3 section). The menu pages are plain text in data_ps3.psarc (INTERFACE/MENU/GUM, XML with Lua); update 1.14's patch of a page is
  applied, the page edited and the patch hidden from the game (patch_data_ps3_sp/_mp). PC SETTINGS and GRAPHICS take the place of two pages nothing opens
  (COOP/OLD_CREATEGAME, OLD_JOINGAME). Each row is on the page once per language; the script shows the player's (gPlayerProfile:GetLanguage()) and tells the
  port (PORTL). ceTrace is hooked as in K2XPC (table entry 0xE7DB60; lua_tolstring 0xAA06C, lua_pushstring 0xAA484, lua_pushboolean 0xAA798). Seen working:
  both entries, changes applied at once (2560x1440 shots, 60 and 75 fps held in play), German texts. The archive cache clears only dev_hdd1/<id>/fios now
  (Killzone 3 keeps savegame/ beside it). CUTSCENE FRAME RATE: a "sequence" input mode switches SkipSequence on and off (0x6A7E80, 0x6A7EEC,
  kz3_cutscene.cpp). That turned out to be the death camera, not cut scenes: since 27 Dec 2026 ORIGINAL holds the story's real-time scenes (71CC68) at 30 and leaves deaths alone ("Deaths are no cut scenes", below).
- RESOLUTION has no visible effect yet (20 Dec 2026): the scene is drawn at the chosen size (C1300000 at 2560x1440 for 1440p), but the RSX then copies it to
  main memory (0x21910400, the texture M1310400 of the last 3D draw), where the SPUs finish it at 1280x720: Gfx.Post.Upsample (wws27) lays the 640x360 effects
  (depth of field, motion blur) over the whole frame, Gfx.Post.MLAA (wws30, with Transpose wws31) smooths it in place. The last draw shows that 1280x720 frame
  with bloom (160x90) and the HUD on top. Job trace of three flips: wws27 puts 3.7 MB a flip into the frame, wws30/31 read and write it twice; vignette (wws40),
  wws61 and elf15 only read. KZ_READBACK_LOG=1 names each surface copied to the guest the first time. A higher resolution needs those two stages on the GPU.
- RESOLUTION works (20 Dec 2026): MLAA and the Upsample over the frame run on the GPU at the internal resolution (gpu/post_kz3.cpp, glsl/mlaa_kz3.comp,
  glsl/post_kz3.comp; docs/POST_KZ3.md). Bit for bit against the SPU programs on the dumped frames; in game at 720p (KZ_POST_CHECK) 150-300 pixels a frame differ, the
  console's own races between its jobs. 1440p: 4.2-4.8 ms of GPU time a frame. At 1280x720 the SPUs' picture is shown as before.

- **Keyboard and mouse (21 Dec 2026)**, from K2XPC's latest: raw mouse look that shows in the next frame, K2XPC's keys, Q held opens the weapon display, HOLD/TOGGLE, three sensitivities, the pointer in every
  menu, PC SETTINGS > MOUSE AND KEYBOARD, key and Xbox pictures in Killzone 3's style, films skipped with Enter. docs/INPUT_KZ3.md. Checked in play: Evacuation Orders, Icy Incursion 1, 3 and 5, Stahl Arms 4,
  Interception 4 (`build/section.sh`), HOLD and TOGGLE of all three, aim sensitivity, a rebound key, 18 pauses with the pointer in both memory layouts, power-on to the main menu with Enter alone, replays byte for byte as before (k3cmp 44 of 44), rsx_tests 345, SPURS 929 checks, texts 0 wrong. Open: valves and charges by mouse, films in the middle of a level (MOVIEMENU.GUM) not tried; a gun's view between ticks.

## Performance work (from 20 Dec 2026): targets 240 fps at 3840x2160, ~300 fps at 1280x720
Baseline at the player's checkpoint (Evacuation Orders, RTX 3080, i7-13700KF), uncapped: 720p 94-98 fps (10.4 ms a frame), 2160p 71-75 fps (GPU 7.3-7.6 ms a frame).
- What limits 720p: the SPUs' post-effect chain. After the RSX has copied the scene to main memory, MLAA (wws31/30) runs ~2.7 ms and the rest of the chain
  (blurs, depth of field, motion blur, bloom, Upsample) ~4 ms more; the flip follows its Unlock job. About 23 ms of SPU time a frame on six workers. The next
  frame's scene copy has to wait for it ("needed early: memory transfer"), so the chains of two frames never overlap. KZ_TIMELINE, KZ_JOBSTATS.
- The drawing thread (gpu_queue) is busy 84 % of a frame: ~27 % of that is the upload of the finished frame (3.7 MB from 0x21910400 every frame) and its hash,
  ~20 % its own spin-wait. Main thread ~55 % (half of it a spin-wait), SPU workers 36-50 %.
- GPU at 2160p (KZ_GPU_PASSES): MLAA and Upsample 2.42 ms, scene copy 0.72, G-buffer 0.95 (begun 10.9 times a frame), depth read as colour 0.68 (7 copies and
  5 conversions of the 4K depth), other copies 0.53, the rest under 0.4 each.
- Done: fragment programs that are not in the shipped list (all of Killzone 3's) are remembered as candidates in fprog_get instead of being scanned at every new
  address: "programs" in draw() 1757 -> 466 us a frame. KZ_UPLOAD_LOG=1 lists the textures uploaded again (tests).
- **The whole post chain runs on the GPU (21 Dec 2026, docs/POST_KZ3.md).** The engine's graph (PPU 20C010, 57 nodes a frame) is read each frame and run as compute shaders:
  MLAA and the Upsample over the frame at the internal resolution, the other 53 nodes at the console's sizes in a buffer that mirrors their memory. Every program is bit for
  bit against captures (13 frames, tests/post_kz3/gpu_post); in the running game (KZ_POST_CHECK=1, 9600 frames) the small picture never differed and the frame differed in
  0.03 % of its pixels, MLAA's known quirks. The SPUs' post jobs are gone from the frame (22.0 ms of SPU time a frame before, wws44 Unlock only now); the scene and the
  effects' inputs are no longer copied to memory. Same build, checkpoint, uncapped: 720p 101 fps with KZ_POST_GPU=0, 148-166 fps on the GPU; 2160p 142-149 fps (71-75 before),
  post effects 2.0 ms of 5.5 ms GPU time a frame. A frame with anything not understood is left to the SPUs with a log line ("post effects: left to the SPUs, ...").
- **What limits now (21 Dec 2026, KZ_TIMELINE, KZ_SPU_STACKS, KZ_MAIN_STACKS): one chain of the engine's own work per frame, each step waiting for the one before.**
  At 720p with 1800-2000 draws a frame (6.0-6.6 ms): main thread with the particle jobs beside it (wws06 manager, wws05 updates, wws07 ray casts) ~1.5 ms ->
  occluders and occlusion (wws50, wws19, wws20, wws21, wws52, wws53, wws23) ~1.0 ms -> **wws18 Gfx.PB.Geometry, a single job that writes the geometry's commands,
  2.2-2.9 ms** -> wws22 PB.Lights beside wws48 Scene.KdTree ~0.5 ms -> wws14 Shadow.Infinite (one job) with a burst of skinning ~0.6-0.7 ms -> the main thread
  goes on (it waits in 8B56C for the event these jobs end with). The order is the engine's (job chains with syncs). (Since 27 December 2026 lights and shadow run beside geometry: they never needed what it writes. SPURS.md.)
  wws18 is computation: 80 % of its samples lie in its own translated code, spread over some 40 functions (the largest, f_08f90, is 250 KB of machine code with
  no hot loop), 10 % in DMA. Counts for the game code (PGO) were tried on Killzone 2 without gain (STATUS_KZ2.md). The drawing thread works ~3.5 ms of a frame and
  idles the rest; the GPU at 2160p takes 5.8-5.9 ms a frame at 1800 draws.
- Done on 21 Dec: **the main thread asks again after 3 us where the engine sleeps 100 us between two looks at its jobs** (`game_sleep`, runtime.cpp; `KZ_MAIN_POLL=0`
  for the engine's own): about 147 -> 153 fps at 720p in the same stretch. **Threads placed for the new chain** (placement.cpp: task workers and queue on the
  performance cores; before: job workers, queue, recorder): the same to 4 % faster; the critical single jobs already ran on performance cores, only wws20 and wws53
  ran 30-44 % on efficiency cores. `KZ_PLACE` letters t (task workers fast) and s (job workers slow) are new. KZ_GPU_PASSES now times MLAA's four later stages apart.
- GPU at 2160p, post effects (1780 draws, 5.8 ms of GPU time a frame): MLAA's runs of columns 0.46 and of rows 0.48 ms, applying them 0.34 and 0.30, its first
  stage on the scene 0.15, the graph of the other effects 0.28, the Upsample over the frame 0.13.
- **Tried and taken out again: gathering the starts of MLAA's runs** inside a group of threads (shared list, two barriers) so that the heavy work lies in few
  groups of 32: byte for byte the same result on 13 captures, but slower at every size (0.68 ms a stage with 64 threads a group, 0.55 with 256, 2.2 with 1024,
  against 0.47). The shader is the one before again (same SPIR-V).
- **Not reached: 240 fps at 2160p and ~300 fps at 720p.** The checkpoint, uncapped, final build of 21 Dec (the scene there has 750 to 2000 draws a frame, from run
  to run and while enemies come and go, and the frame rate follows it): 720p 150-156 fps at 1890 draws (94-98 at the start), up to 175-181 at 1650 draws;
  2160p 123-131 fps at 1940 draws, 144 at 1780, 176-183 at 750 (71-75 at the start); GPU time 5.3-5.9 ms a frame at 2160p. Not explained yet: at 1900 draws a
  frame takes 7.8 ms at 2160p against 6.5 at 720p although the GPU is busy for 5.3 of them.
- Checked on the final build: rsx_tests 345 checks, k3cmp 22 + 22 pictures identical, SPU tests 929, built_calls 136, text 133 cases, gpu_post on 13 captures
  (every effect 0 values off, the frame MLAA's quirks only, and the same bytes as before the day's shader experiment); KZ_POST_CHECK at 720p with walking, turning,
  firing and aiming, 5400 frames: the small picture never differs, the frame in 0.048 % of its pixels. One dumped frame with 1041 such pixels: the last column
  (300), the job bands' edges, and runs that begin at the picture's top or left edge (the known quirks, docs/POST_KZ3.md); some ten scattered pixels not placed.
- **The checkpoint's scene is heavy only for a while after loading** (found 21 Dec): 1800-1900 draws a frame from about flip 17400 for 35 s and more (it varies), then
  750-800 draws (270-280 fps at 720p with the build of the morning). All numbers below are from the heavy stretch; `build/runs/opt/heavy.sh HEIGHT` measures it
  (frame rates, GPU time, 8 frames of the timeline with every job's time).
- **The translated SPU code stores and reads back far fewer registers around calls (21 Dec, tools/spurecomp, docs/SPU.md "Registers across calls").** A third of
  PB.Geometry's own time were moves between host registers and the context (11 %) or the stack (24 %): calls in its loop over the draws stored 62 registers and read 75
  back. Three causes, all in what regflow.py took for granted: (1) the start code of every WWS job calls main by hand (`ila $0, K; a $0, $0, $126; brz $81, main;
  stopd; br main; K:`), which as a branch made main part of a procedure that "does not return normally", so every register counted as read at main's return and after
  every call below it: the branch is now translated as the call it is (`find_manual`; that $0 holds K is checked when it runs); (2) a constant that happens to lie in
  the start of the largest function (0x8FE8) was a procedure of its own and kept the saves of $89..$111 there from being seen as saves: such constants are refused
  when code entered there would not return to its caller; (3) where interrupts are switched on or off at a known place, all changed registers were stored, which made
  all of them needed in host variables on every way there: now those that the code needs from there on. Stores and loads in the generated code: 1,483,704 -> 1,161,173
  in all programs, the jobs' about halved (wws18 16,050 + 21,994 -> 8,559 + 14,119). **Measured in the same stretch, A/B with only wws18's files swapped: wws18
  2.6 -> 2.17 ms; wws14 0.70 -> 0.42, wws48 0.44 -> 0.28.** Single quadwords now take the short way of `spu_transfer` too (they went through the runtime: 3 % of
  wws18): 2.05-2.10 ms. A build with `--poison` (garbage in every register taken for dead, checks of the saved ones and of entries in the middle of functions) was
  played at the checkpoint for 7 minutes with walking, turning, firing and a change of weapon: no stop, pictures right. SPU tests 929 checks, 0 failed.
- **Heavy stretch, uncapped, final build of 21 Dec (later): 720p 192-202 fps at 1800-1900 draws (150-156 in the morning, 94-98 at the start); 2160p 150-160 fps
  (123-131, 71-75), GPU 5.5-5.7 ms a frame.** The chain at 720p (4.7-5.0 ms): main thread 0.4-0.6 -> particles 0.55 -> occlusion 0.9 -> wws18 2.05-2.1 -> lights and
  scene tree 0.5 -> shadow 0.42.
- Tried and left out: a narrower convention for calls through pointers (arguments in $3..$12, result in $3) would take another 40 % of the stores and loads. The job
  manager's entry functions (hand-written) read up to $32 before they write them by a simple count (probably saves of their own, not shown), and what they read cannot
  be bounded cheaply, so $0..$31 stays.
- **At 2160p the GPU sets the pace.** Timeline: the frame's last scene batch is done on the GPU 0.1 ms before the flip; the GPU works 5.5-5.9 ms of a 6.4-6.9 ms frame
  (17 batches; the first of a frame, the post effects, 2.3 ms). The engine's user signal delivered at once (`KZ_SIGNAL_NOW=1`) changes nothing. With MLAA's two run
  stages left out (timing only) 164-170 fps instead of 147: 0.1 ms of GPU time is about 2.4 fps there.
- **Tried and taken out: MLAA's runs as a list over the whole picture** (a pass that lists the runs' first positions, then an indirect dispatch with a thread per run):
  the same bytes on the 13 captures, but at 2160p the list costs 0.13 ms and the runs 0.35 ms a stage, 0.48 together against 0.45 before. So it is the runs' own
  work (the SPU's float arithmetic in 64-bit integers, loops along the run), not idle lanes. The shader is the verified one again (same SPIR-V).
- GPU at 2160p now (1900 draws, 5.4 ms): G-buffer 0.93 (begun 9 times), MLAA 0.49 + 0.48 + 0.30 + 0.27 and its first stage 0.15, what lies between passes
  ("copies", 14 times) 0.44, C1E40000 0.33, the effects' graph 0.28, C1300000 0.24 (2 draws), the half-size passes 0.33, shadows 0.24, Upsample 0.13.
- Checked on the final build: rsx_tests 345, k3cmp 22 + 22 pictures identical, SPU tests 929, built_calls 136, text 133 cases; gpu_post needs no new run (same SPIR-V).
- **MLAA on the GPU at 2160p: 1.69 -> 0.90 ms a frame (21 Dec, docs/POST_KZ3.md "The masks").** The run stages walked every run a position at a time in one thread
  and did the SPU's float steps for every corner candidate; now the flags are also kept as bits (32 positions a word, written by the first stage), candidates that
  cannot change the result are skipped, the two float routines have short integer forms, and the apply stages read each pixel once. In the game: runs 0.49 and 0.48
  -> 0.14 and 0.14 ms, apply 0.30 and 0.27 -> 0.23 and 0.21, first stage 0.15 -> 0.18. **The same bytes**: 47 comparisons with the shader before (three 3840x2160
  frames of the game, four scenes at eleven sizes), the 13 captures of gpu_post, eight kinds of garbage in the work buffers, and the short arithmetic against the
  general one for every input it is used for (2^36 pairs, tests/post_kz3/build_arith.sh). KZ_POST_CHECK at 720p, 5700 frames with moving and firing: the small picture
  0 in every frame, the frame 0.046 % of its pixels (0.048 before). In one of four starts the first checked frame differed in 28,333 pixels and the next nine in none;
  not explained: the number is what MLAA changes in a frame, as if the check had read the SPUs' picture before their MLAA was done; three later starts had 0 there.
- **Heavy stretch at 2160p now 167-175 fps, GPU 4.8-5.1 ms a frame** (150-160 and 5.5-5.7 before the masks; 123-131 in the morning; 71-75 at the start).
- Next, in order of what it should bring: (1) at 2160p the apply stages (0.22 ms each, 0.11 of it the plain copy), the first stage (0.18) and the runs (0.14 each: reads
  of the lumas around each corner); (2) what lies between the passes at 2160p (0.44 ms, 14 groups a frame) and the G-buffer's 9 beginnings;
  (3) wws18's transfers: 11 % of it is the copy loop waiting for the game's memory (cache misses on what other cores wrote); (4) the remaining stores and loads
  come from calls into the job manager, which may read $0..$31; (5) the drawing thread once the chain is under 4 ms.
- **1440p without a limit, the user's checkpoint and settings (21 Dec, evening): 225.6 -> 251.4 fps on average, the slowest hundredth 122.8 -> 166.4 fps, 99th percentile
  frame 7.63 -> 5.65 ms, GPU busy 66 % (53..73 % per 5 s) -> 74 % (70..80 %), frames over twice the median 32 -> 1** (`build/perf.sh`: 100 s of the same scripted route on the
  plaza, `tools/bench/route.py`, numbers from `KZ_FRAMES`, which now also holds the GPU's time and the draws of every frame; `tools/bench/frames.py`). What was found, in order:
  - *A frame is two chains.* The jobs: occlusion (wws50, 19, 20, 52, 53, 23) 0.65 ms -> PB.Geometry (wws18) 1.5 -> lights and scene tree 0.3, then the animation and particle
    jobs with 1.5 ms of the main thread's own work between them (4.0-4.2 ms a loop; `tools/bench/chain.py LOG` on a `KZ_TIMELINE` log, which now marks the main thread's waits,
    "mw begin"/"mw was"). And the thread that reads the engine's commands (3.2-3.7 ms of work a frame at 1250 draws, 7 ms in the worst stretches), for which the main thread waits
    at 0x65000 before it goes on. With `KZ_THREAD_STACKS=FROM,SECONDS,NAME,FILE` (new, `tools/bench/tstacks.py`: one thread with call stacks) that thread's time was: 17 % image
    transfers on the CPU, 6 % hashing textures, 6 % copies of buffers and their allocation, 4 % an atomic counter of command words, 3 % comparing fragment programs.
  - *The slow stretches (7-8 ms frames, 15 to 30 in a row, 114 times in 75 s) were the texture pool being tidied.* Killzone 3's streaming moves megabytes of its pool with scaled image
    transfers (NV3089, pixel for pixel, 1024 pixels a row so that source and destination are one block each; 0.7-1.75 MB a frame, 4 MB at a time) whenever the view changes. Here
    each such transfer copied the source and wrote the destination a pixel at a time, and every texture in the block was a new texture at its new address: hashed, uploaded
    (340-380 textures and 3.5-7 MB a frame) and given another image, while the main thread waited for the command thread. Now (1) such a transfer is a `memmove` of rows
    (`transfer.cpp`; the result is that of the loop, which read everything before it wrote), and (2) textures that lie wholly in the moved bytes and whose image holds exactly those
    bytes keep the image at the new address (`textures_moving`/`textures_moved`, `texture.cpp`): about 1 texture and 270 KB a frame follow their bytes, nothing is uploaded.
    Checked with `KZ_TEX_MOVES=check` (the bytes at the new address hashed against the image's: 43,000 moves, 0 wrong) and the read-back of all textures from the card
    (`KZ_BUGS` + `KZ_BUG_FILE`: 1321 textures, 106 MB, 0 differ). `KZ_TEX_MOVES=0` and `KZ_XFER_ROWS=0` switch each off; `KZ_XFER_LOG=1` logs transfers and moves.
  - *Pages that were written six times counted as "always changing" for good* (`watch.cpp`), so after a while every texture of the pool was hashed at each use, 6-9 MB a frame.
    The count now fades (`watch_fade`, every 256 flips), more slowly for a page each time it gets hot again, so that memory really written in every frame (light probes,
    1450 pages) costs a write fault only every few minutes: write faults per frame 0-1 after the first seconds.
  - The command thread's count of words is no atomic any more. Ready counts raised by SPU code or the engine wake one worker, which wakes the next while there is work
    (they woke all sleepers, 96 times a frame): +1.1 % frames and the slowest hundredth +4 % in two runs of alternations (`build/ab.sh`, `tools/bench/ab.py`,
    `KZ_AB_FILE`: a number read into `kz_ab` four times a second for code under test).
  - *Tried and left out:* idle workers that spin longer (3000 turns: -2 %; 800: no difference); the job workers on the performance cores as well ('tqj': 187 against 189 fps);
    a longjmp without unwinding for the main thread's cooperative threads (no difference). The line tables of the runtime (`-Z7` for kz2) stay: profiles name its functions.
  - *Where it stands.* At 1440p the GPU works 3.0 ms of a 4.0 ms frame: the jobs' chain sets the pace, not the GPU and no longer the command thread (0.3 ms added to it in
    every frame changes nothing; the same added to PB.Geometry costs 6.5 %, to the particle manager jobs 7 %). The main thread waits 2.0 of 4.2 ms for that chain; its own
    1.9 ms are spread over 4150 functions. The frames of the engine's logic step are 5.6-6.8 ms and make the slowest hundredth.
- **Further into the campaign (21 Dec, `build/fwd.sh LEVEL NODE`: a later section at 1440p without a limit, 24 s of walking and turning).** Evacuation Orders, fifth section:
  322 fps, the slowest hundredth 105 (a 34 ms frame at its start), GPU 63..72 %, 530-720 draws. Fourth section: 159 fps, the slowest hundredth 99-111, **GPU 40..42 %** at
  1800-2000 draws: the jobs' loop is 6.0-6.4 ms there (occlusion 0.9, PB.Geometry 1.3, lights and tree 0.5, shadow 0.6, then the animation and particle jobs), and the main thread
  waits 1.05 ms a frame at 0x2132BC for Gfx.Water (wws46: 1.9-2.0 ms there, 0.4 on the plaza; on a performance core; 94 % of it in its own arithmetic, already the short float
  forms). The command thread waits for jobs 3.8 of those 6.4 ms. So the GPU's use falls where the engine's own jobs get long; nothing of that was shortened.
- **Two stops found on the way and fixed.** (1) *A volume texture read by texel coordinates* (fourth section of Evacuation Orders, 4 s in: units 5 and 7, 24x18x512 G8B8,
  format register 0xEB) stopped the game ("texel coordinates on a cube or volume texture"). All three coordinates are taken in texels now: inferred from the game's own program
  (EDC7090A36B01C5E reads at {x, y, floor(index) + c}), `shader_fp.cpp` sample_raw, `state.cpp` bind_texture (scale[2] = 1 / depth), logged three times. The pictures there
  look right; they were not compared with the PS3 film. A cube map read that way still stops. (2) *A pipeline that cannot be made poisoned the list of pipelines:* its key
  was written when the draw asked for it, so after such a stop every later start prepared it again and stopped before the menu. The key is now taken out of the list before
  the stop, and a key of the list that cannot be made is left out and logged (`pipeline.cpp`, build/key_forget; the list's lock is held while it is read at the start, a first
  form without that wrote a list of the part read so far). Tested with a list holding one key that cannot be made (a cube map by texel coordinates): "preparing 2248", one
  "left out", the menu comes, the list has the other 2247.
- Checked on the build of 21 Dec 19:40, which is in the play folder (the one before is in `build/snapshots/play_before_perf2`): rsx_tests 345 checks, k3cmp 22 + 22 pictures
  identical, SPU tests 929, built_calls 136, text 133 cases; the route once more: 2248 pipelines prepared, no stalls, 239 fps over its heavier first 40 s (218 before).
- Next for 1440p, in order of what it should bring: (1) the jobs' loop itself, i.e. the translated SPU and PPU code (PB.Geometry 1.3-1.5 ms, the occlusion jobs 0.65-0.9,
  Gfx.Water up to 2.0, the particle manager 0.9, the main thread's 1.5 ms between the jobs); (2) the 160-220 light probes uploaded per frame (0.4-0.65 ms of the command
  thread, which has room now); (3) the first frames after a cut or a fast turn, when images for the probes are made anew (8-13 ms frames, known); (4) the GPU's 3.0 ms
  only once the loop is below that.
- **The chain of a frame at 1440p, second round (21 Dec, night; build of 22:13 in `play/`).** The user's checkpoint and settings, the scripted route, old and new build by turns, the game's window in front
  (`build/beforeafter.sh`):

  | | before (19:40) | now |
  |---|---|---|
  | borderless, two runs each | 242.9 fps, slowest 1 % 165.1, GPU busy 73 % | **275.9 fps, 189.7, 83 %** |
  | fullscreen, one run each | 245.8 fps, 163.5, 74 % | **293.0 fps, 196.1, 89 %** |
  | section 2-4 (`build/fwd.sh 2 4`), one run each | 164.9 fps, 124.5, 42 % | **197.3 fps, 138.8, 51 %** |

  - *The jobs' code is 31 to 33 % faster* (wws18 38 %): numbers and addresses live in ordinary registers, only what is needed of a register is stored, the calls keep nothing (docs/SPU.md, "Scalars").
  - *The command thread*: indices, light probes, taking images back, comparing programs (docs/RENDERER.md, "Speed"); counts from Killzone 3 for the runtime's build (docs/BUILD.md): +0.8 % on average, the slowest
    1 % +7 % in two runs each.
  - *On the route the GPU is now the limit in fullscreen*: 2.75 ms of work and 0.22 ms between its ten batches in a frame of 2.98 ms. Borderless loses another 0.3 ms a frame on average to the Windows compositor.
  - **Not everywhere**: in section 2-4 the main thread sets the pace: of a loop of 4.93 ms the jobs take 2.3, and the main thread's own work until the next loop 2.65 (`build/fwdtl.sh 2 4`).
  - Checked on this build: 729 captured jobs against the reference (728 the same bytes, one the known stack leftover), the same with garbage in every dead register (docs/SPU.md), 23,000 frames of play with such builds,
    rsx_tests 345, k3cmp 22 + 22 pictures identical, SPURS tests 929, built_calls 136, text 133, the window in every mode and size with validation on (`tools/bench/windowmodes.py`: 18 steps, 0 errors), a limit of 60
    (59.9 fps), sections 2-4 and 2-5.
    The instruction tests (tools/spurecomp/tests, by hand in Git Bash: the .ps1 needs scripts to be allowed): 62,475 checks, 0 failures. The scalar forms
    against the proven 16-byte ones (`build/scalartest.sh`): 8,881 forms, 49.7 million comparisons, 0 wrong.
  - Tried and left out: transfers fetched ahead, other page protection (2 %), sharing light probes by contents (a third repeats), and the window's variants (docs/RENDERER.md).
  - Next: (1) the main thread's own work between the jobs (the engine's translated PPU code, 1.5 to 2.6 ms a loop); (2) the GPU's 2.75 ms on the route.

## Prompts follow the device (22 December 2026)
- A menu that was open, or had been laid out, with one device kept its buttons when another took over (PlayStation pictures or [A] [B] with the keyboard, reported by the user at the main menu). Fixed for keyboard, Xbox and PS4/PS5
  controllers in every direction, start screen wording changed: INPUT_KZ3.md. Checked: main menu, settings pages, first-start language page, start screen, pause menu in a level; English, German, Russian, Japanese; 133 text cases.
  Devices were scripted, not real ones. In the play folder; the build before it is in `build/snapshots/play_before_prompts`.
- Seen once in about 30 starts that day, while three test games started at the same time: the engine stops itself at the 7th frame with "FIOS out of memory!" (0xAE2300, its file-reading pool), before any menu. Fixed, see the next section;
  log in `build/runs/crash_start/log.txt`.

## The rare crash at the start, "FIOS out of memory!" (22 December 2026)

- Cause: the file library has a fixed pool, 3424 KB (0x2CB40). The start keeps 1.92 MB of it, and a reading thread takes 798,808 bytes more while it opens the update's largest patch (EA29A419..pspatch, 2.4 MB). When two of the reading threads open that patch at the same moment the library needs 3441 KB, and the engine stops itself. Normally the two are some moments apart (most in use then: 2.86 MB), so it depends on timing.
- Fix (`runtime/src/kz3_fios.cpp`): the pool is 8 MB, at 0x10000000, outside the game's memory budget. At 0xE4000000 every start failed, so it must stay below 0x80000000.
- Tests: `KZ_FIOS_SLOW=2500` makes the two threads meet. Console size (`KZ_FIOS_CONSOLE=1`): stops every time (5 of 5). With the fix: 4 of 4 run, 3441 KB in use. Without the delay 22 starts of 22 run, up to six at once, one of them with an emptied file cache and two as a first start without a profile. Sections 2-4 and 5-3 played for 24 s each; 2-4 gives 195.2 fps with the console's pool and 197.5 with the new one (one run each). `build/startstress.sh N [ENV=..]` starts N games at once.

## Switches for the effects, field of view, PS5 controller, vibration (22 December 2026)
- PC SETTINGS > GRAPHICS (main menu and pause menu) has, besides resolution and frame rates: FIELD OF VIEW, WEAPON FOV, AIMING FOV (bars, by keys, controller or mouse), SET FOV TO DEFAULT, and ON/OFF for MOTION BLUR, DEPTH OF FIELD,
  BLOOM, LENS REFLECTIONS, FILM GRAIN, COLOR GRADING, VIGNETTE and ANTI-ALIASING. New page CONTROLLER with VIBRATION. All in 20 languages, kept in port_settings.txt, everything ON and the console's angles by default.
- How: POST_KZ3.md ("Switches"), INPUT_KZ3.md ("Field of view", "Vibration").
- Checked: each switch by pictures in sections 2-4, 3-2, 6-2 and 8-2 (6-2 and 4-2 moved too much to judge single effects); the 13 recorded effect graphs as before; the angles in 3-2, 7-2, 9-1, 9-3, with a restart from the checkpoint and
  with saved settings; the gun of 5-1 keeps its own view; pages in English, German, Russian, Japanese, Polish; texts 133 cases 0 wrong; pad tests 25,876 checks.
- With a real DualSense on USB: it is found, read (raw reading at rest, `test_pad live`), and every shot and grenade sent its strength to the motors without an error. Nobody pressed its buttons or felt the motors in these tests.
  Not tried: Bluetooth in Killzone 3, a real Xbox controller, telescopic sights, vehicles other than the gun of 5-1 with another angle.
- Speed, 8-2 standing still, 1440p, no limit: before 268 fps (two runs), now 268 and 265 with every effect on, 302 to 304 with ANTI-ALIASING off (two runs). In the play folder; the build before is in `build/snapshots/play_before_fx`.

## 22 December 2026: MULTIPLAYER and DOWNLOADABLE CONTENT no longer hang at "Connecting.."
- Three causes, all in `runtime/src/offline.cpp` with the addresses: the network manager was already "started" (quietly, at start-up, without a network), so the login's start did nothing (hook 85ECC); `sys_net_if_ctl` had no answer; the engine closed a closed session a second time, which made the next login hang (hook 14F1C4).
- Both entries now lead to the game's page CONNECT/NETWORKERROR.GUM (hook 1527D0), with a text of the port in 20 languages: the servers are shut down (`k3_neterror` in port_menu.cpp).
- Checked: each entry, five logins in a row in two games, BOTZONE's page and the campaign afterwards; the page in English, French, Russian, Japanese, Chinese, Portuguese, Turkish; text tests 133 cases, 0 wrong. `build/netmenu.sh`, `build/netstate.py`, `NET=356 build/langs_multi.sh`, `tools/kz3/fn.py` (reads a recompiled function).
- In the play folder; the build before is in `build/snapshots/play_before_net`.

## 22 December 2026: BOTZONE works
- Cause: update 1.14 patches the 17 multiplayer map descriptions (`levels.multi_player.mp_0N.leveldescription_MODE.core`) and adds one thing to each, 113 bytes: a dependency on the package `assets_description.defaultmp_mp_patch_data`. That package is not on the disc or in the readable part of the update, so by elimination it is in the encrypted `added_data_ps3.psarc.edat` (not seen inside). Without it the engine stops loading the map's packages, finds no GameScript and reads address 1C (7CB238).
- Fix (`k3_without_added_data` in port_menu.cpp): when that archive is missing or encrypted, the 17 patches are hidden from the game, which then takes the disc's descriptions. Nothing is decrypted. With a readable archive (does not start with NPD) nothing is hidden; not tried, there is none here.
- Consequence: whatever the update changed in that package (its contents are unknown) is not in BOTZONE.
- Checked: all 14 matches BOTZONE offers (Warzone 6 maps, Guerrilla Warfare 5, Operations 3) load and run; quitting and starting another; the same map lists as the build before; the campaign loads. The game itself offers no bots on map 04 and on map 07 in Guerrilla Warfare. A whole Operations match on Frozen Dam ended and the next map (Akmir Snowdrift) loaded and ran; two others ran 9 minutes without a stop. Not tried: a whole match in the other two modes, a controller.
- Tests: `build/bot.sh`, `build/botmaps.sh`, `build/botfull.sh` (whole match and the next map), `build/botlist.sh`, `build/botlog.py` (maps a run loaded), `build/findlump.py` (word search in the disc's archive with the update applied).
- In the play folder; the build before is in `build/snapshots/play_before_botzone`.
- Looked at the player's folder `NPUA70167` (22 December): the stand-alone "Killzone 3 Multiplayer" 1.01, 26 MB without its main data. Its `added_data_ps3.psarc.edat` is 2,272 bytes, encrypted (NPD) and made for that title; no patch in the folder is for or names `mp_patch_data`. Not usable, not used. The file that would count is the disc version's, content id UP9000-BCUS98234_00-KZ3DISCPATVER188: 7,168,019 bytes once decrypted, starting with PSAR.

## 22 December 2026: the player's decrypted added_data_ps3.psarc is used
- The player decrypted the disc version's archive and put it beside the original in `BCUS98234/USRDIR`: 7,168,019 bytes, PSAR, 119 entries, all unpack. It holds `defaultmp_mp_patch_data.core` (11,111 bytes), which proves the cause of the BOTZONE crash above, further a jetpack pallet, menu pages (store, custom lobby, SimulView) and scripts for the map packs 09-16.
- `fs_added_data()` (fs.cpp): when `added_data_ps3.psarc.edat`, or `added_data_ps3.psarc` beside it, begins with PSAR, the game gets that file under the .edat name, and the update's 17 map descriptions are used. Without it the disc's descriptions as before.
- Checked with it: all 14 BOTZONE matches, MULTIPLAYER and DOWNLOADABLE CONTENT (error page), the campaign's start, a match with controller buttons (test input, not a real pad). Without it (a copy of the update folder): one match.
- In the play folder; the build before is in `build/snapshots/play_before_added`.

## 22 December 2026: a shorter start, and a pause for the films of the start

Asked for: pause the intro as in K2XPC, SKIP locked until the game is loaded, faster loading.

- **Why the screen stayed black.** FIOS keeps a cache of 512 MB on the hard drive (/dev_hdd1). It empties it at every start and then copied 520 MB of the next level into it, with about 1,700 `cellFsFsync`
  calls, 1.5 to 3 ms each on this PC's NVMe drive; the menu's own files waited behind that. The cache is now left out (`runtime/src/kz3_fios.cpp`, hook 2736C: the engine's own way out when the
  cache cannot be made). `KZ_HDD_CACHE=1` brings it back, and then its flushes are not passed on to Windows (`KZ_CACHE_FSYNC=1`: they are). /dev_hdd1 is now mounted when the campaign is entered,
  where the engine keeps savegame/savedata.dat; the game clears the folder then, an old 527 MB cache with it.
- Measured, first picture after the start (one or two runs each, 720p): 5.2 s before, 2.4 s with the cache but without flushes, 2.2 s without the cache. The warning page stands 2 s instead of 5 s (`KZ_SLOW_START=1`: 5 s).
  Logo film from 4.1 s (three games at once: 4.2 s, the old way 8.7 s); title screen possible from about 5 s, before 33 s. Read until the menu: about 75 MB, before 690 MB. Written: nothing, before 521 MB.
- **Not faster:** a level's loading, about 7 s with or without the cache (it runs beside the loading film; decompression is only a third busy). Not looked into further.
- **The pause:** `movie_pause.cpp` as in K2XPC. The pages LOGO, PREINTRO and INTRO report themselves (`k3_intro` in port_menu.cpp, `PORTO`). START or Esc: PAUSED with SKIP; SKIP leads to the title screen
  from each of the three films, also at the very first start, where the game allows no skipping. X or Enter alone no longer skips. SKIP is locked (LOADING) until the archives have been quiet for 0.5 s
  (more than 256 KB in half a second counts as loading; 30 s at most). As everything is loaded before the first film, that is over 0.5 s after the logo begins.
- Checked: pause, resume and skip in all three films, keyboard and simulated controller; the logo's length is the same with two pauses (20.05 s); a held Enter does not pass the title screen; German, Japanese, Polish; an empty
  profile; 18 starts in a row; a checkpoint saved; a BOTZONE match; pause and skip in a level's loading film; text tests 133 cases, 0 wrong. Not checked: a real controller, a slow hard drive.
- Tests: `build/intro.sh` (keys at given moments), `build/startup.sh`, `build/loadtime.sh`, `KZ_FS_READS=1` (every read and write). Scripts that tap X through the films set `KZ_MOVIE_FILTER=0`.

## QUIT TO DESKTOP, and wheel against pointer (23 December 2026)
- QUIT TO DESKTOP is the last entry of the main menu, the campaign's pause menu and BOTZONE's (multiplayer's) pause menu, in the 20 languages. It asks with the game's own "Are you sure?" (No is chosen first) and quits the way closing the window does
  (`k3_quit` in port_menu.cpp, PORTQ).
- Quitting crashed at the very end (read of 0FFFFFFC) since the file library got its larger memory: the engine gives the memory a heap starts at back to its main heap, and that was ours. Hook 000205DC puts the console's address back first. This also
  concerned closing the window.
- The wheel and the pointer no longer pull at the same list: docs/INPUT_KZ3.md, "Wheel and pointer in a scrolled list".
- Checked with simulated input: Yes and No, from all three menus, with keyboard, mouse and controller (exit status 0 each time); GRAPHICS and MOUSE AND KEYBOARD scrolled with a shaking pointer; Russian and German. Not checked: a real mouse in the hand.
  Test: `build/menus.sh RUN "STEPS"`.

## FPS COUNTER, PC SETTINGS in BOTZONE, questions with the mouse (23 December 2026)
- FPS COUNTER (OFF, FPS, DETAILED) is in GRAPHICS below CUTSCENE FRAME RATE: K2XPC's counter as it is there (gpu/counter.cpp). Top right; in a match it goes below the score and the timer (`in_match`, set by CAREER SELECTION and the match's pause page,
  cleared by the main menu). It reads 60 with the 60 fps limit and 146 without one in the campaign's test place at 720p; the main menu reads 30.
- PC SETTINGS is in the pause menu of BOTZONE and multiplayer, above QUIT; the angles of view and the counter were changed during a match and took effect at once. The match goes on meanwhile, as in the game's own options there.
- Yes and No can be pointed at and clicked, in every question of the game: docs/INPUT_KZ3.md. Checked in the main menu, the campaign's pause and BOTZONE's (also the game's own QUIT), with simulated mouse input.
- Tests: `build/winshot.py PID OUT.png` (the window with the counter), `win` in the QUIT list of build/bot.sh.

## The arrow back in PC SETTINGS (23 December 2026)
- With the mouse, the arrow back of a setting went forward: docs/INPUT_KZ3.md, "Arrows of a row of values". It concerned every page with such rows, the game's own as well.
- PC SETTINGS comes back to the entry whose page was open (it was always GRAPHICS): `pc_page`, PORTp in port_menu.cpp.
- Checked with simulated input: all three pages, BOTZONE's page, the campaign's pause menu, BACK and the right button, dragging an angle's bar, English and German.

## QUIT with Enter, and the sound that went away (23 December 2026)
- QUIT in the campaign's pause menu, answered Yes with Enter, went back to the game; mouse and controller were right. Enter was X and START at once: X started the page's fade (FadeDown, 0.25 s, then QuitGame), START closed the page in the same moment, so the
  quit was lost and the sound stayed faded (measured: -17 dB, then -40, then silence after the third time; answering No changes nothing).
- Enter is X alone in menus; O is START, for the pages with OPTIONS on it (CAREER SELECTION says [O] OPTIONS). While the fade runs, circle and START no longer close the page (`k3_campaign_pause`), so a controller cannot do the same.
- Checked: QUIT twice in one session with Enter, with X and START together, RESTART LAST CHECKPOINT with Enter, BOTZONE's QUIT with Enter, the title screen with Enter; 133 text cases, 0 wrong.
- Tests: `build/quitsound.sh RUN yes|no`, `build/loud.py FILE` (loudness of a KZ_AUDIO_DUMP by the second). `build/startkeys.sh` presses only Enter and so waits for the films of the start, which only Esc or START pauses.

## Surround sound and the AUDIO page checked (23 December 2026)
- **K2XPC's two surround mistakes** (its issue 13), looked for here. (1) Only the two front channels mixed: not here; Killzone 3 has another mixer (brb). All starts told 5.1 or 7.1 (about 17, one to five games at once) filled their 6 or 8 channels. (2) 7.1 with sides and backs swapped: was here too, fixed in `mix_down`.
- **Directions** (campaign, effects only, turning on the spot at 36 degrees a second): turning right, a sound goes centre, left, side left, back left, back right, side right, right. Neighbours share their sound: L with channel 4 0.50/0.55, with channel 6 0.05/0.04; 6 with 7 0.47/0.43, 4 with 5 0.01/0.00.
  5.1 the same with its six; stereo left and right opposite. BOTZONE in 7.1 fills all eight. Films fill centre, LFE and surrounds.
- **AUDIO page** (5.1, same scene): MUSIC 0 silences the music's channels, 50 % is 6 dB less; SPEECH and SOUND FX each alone; all three at 0: digital silence; RESET TO DEFAULTS sets them back; values are kept over a restart. SYSTEM MUSIC ON mutes nothing, in the campaign or in BOTZONE.
  HEADSET and HEADSET CHANNEL are for voice chat online, which the port does not have: they are saved and do nothing.
- The number of channels is asked once, at the start: after changing the speaker setup in Windows, start the game again. Until then the sound is folded to what there is.
- Not tested: real 5.1 or 7.1 speakers; this PC has stereo. The game was told otherwise with `KZ_AUDIO_CHANNELS=6` or `8` and the mix recorded before the sound card.
- Tests: `bash tests/audio/run.sh` (every layout of game and Windows; the code of before fails it), `build/volrun.sh`, `build/chans.py`, `build/turn.py`, `build/turnlog.py`. `tests/services` still does not link in this tree (hooks of functions it leaves out).

## The water, and F9 (23 December 2026)
- The user's two F9 recordings (Evacuation Orders, fourth section) showed hard seams, a zigzag edge and black squares in the muddy street. Two mistakes in `bind_texture` (`gpu/state.cpp`): the border colour of signed
  textures, and the third scale of a volume met again (RENDERER.md, "The border of a signed texture").
- Checked: both recordings and a new one replayed with validation at 720 lines, the first two also at 2160: 0 errors; `rsx_tests` 345 checks, 0 failures; a recording without such water (`k3_evacuation.kzc`) byte for byte the same at 720 and 2160.
  In the running game the street is smooth, with the same dark spots in the mud as in the PS3 film at 24:50.
- The ragged black patches on the dry pavement further left are the game's own: a rubble layer whose baked light is 0. The PS3 film shows them at 25:21.
- Not checked: other places with this water (Pyrrhus uses the same program).
- F9 recorded nothing when the game was started with `Play K3XPC.bat`: `KZ_BUGS` was only set by the launcher. `main.cpp` now sets it on every start.

## Lettering of the K2XPC logo, off (23 December 2026)
- `gpu/wip_text.cpp` can lay texts over the window's picture in the lettering of K2XPC's logo (letters as polygons; W, I, B, U, L, D, E, V are new, K, 2, X, P, C the logo's). The user had "WIP BUILD" (top middle) and
  "K2XPC DEV" (bottom left) on for a while, liked them, had them taken off the same day and wants the lettering kept for later. `KZ_WIP=1` shows them; otherwise nothing is drawn or made.
  Texts and sizes are at the top of the file; other letters (a 3 for K3XPC, for one) still have to be drawn.
- On the way: the overlay's render pass was not declared like the one its pipelines are made for (also with the FPS counter alone); it is the shared one now. 0 validation errors with both, in a 1280x720 window.

## Esc sometimes dead during films (23 December 2026)
- The user reported it; their log shows it: a film that follows play said "film: plays" three times without a closing. `kbm_menu_pad` forgot the film's page when play had gone on for 2 s "without a word", counted from the last menu.
  After minutes of play that was at once, so Esc, Enter and Space did nothing until the page happened to report again. Films chosen from a menu never had it, hence "random".
- Now: a film is on as long as the engine plays one (`kz3_film_on`, 0x15FF7B8), also while play still listens; a page is forgotten only with no film and 2 s of play since it came up (the log says so). A tap that is over
  before the game reads the keys (a slow frame while loading) counts as held for 70 ms.
- Checked: `build/filmesc.sh LEVEL NODE HOLD "WAITS"` with `KZ_FILM_PLAY=ms` (play goes on so long after a film opened): the old code dead at every press, the new one right at all 27, and at 7 more without the switch (Evacuation Orders, Pyrrhus; presses of 20, 50 and 150 ms);
  the start's logo film with Esc seven times; Esc, Space and Enter in play. Not checked: a real film at the end of a played section, only that situation made by the switch.

## Talking and subtitles in Evacuation Orders, section 3 (23 December 2026)
- The user missed talking and subtitles after RESTART SECTION ("Clear and open the gate"). No fault found, nothing changed in play/. With a copy of their profile: load, RESTART SECTION twice and RESTART LAST CHECKPOINT all
  gave the same lines with subtitles ("Sergeant Velasquez. Damn, are we glad to see you..." to "Keep pushing for the river"). They start when the player walks forward: whoever stays at the start hears only shouts without subtitles.
- The PS3 film has no subtitle there either from 20:44 (camera flight) to 21:55 ("Rico: Cover him!"). It never shows the Velasquez lines; why is not known. Not tested: the later lines at the gate's wheel.
- Loudness: speech alone and music alone of the HAMR ride (Pyrrhus 1), found in the film's sound: same moments, speech mostly within 0.3 dB, music within 1 dB. Tools: `build/filmwav.cpp` (sound of the film), `build/mixcmp.py`, `build/walktalk.sh`.
  PROFILE.DAT floats: 0x4C music, 0x50 speech, 0x54 effects; byte 0x85 subtitles. `KZ_SPEECH_LOG=1` logs a gate wheel's place and sentences played through gGame:PlaySentence (this level's do not go that way).

## The HAMR's zoom on right mouse, and wrong button prompts (23 December 2026)
- The user: on Senlin Beach right mouse fired the cannon and zoomed at once; prompts wrong (their recording, played with mouse and a PS4 controller).
- Zoom: the HAMR's gun asks for MountedGunFireSecondary (62) for the cannon and for ZoomSwitch (2), the zoom on foot, for the zoom; both hung on right mouse. A mounted gun with two kinds of fire (it asks for 62 or 65) now takes its zoom from VEHICLE ZOOM
  (`v_zoom`, middle mouse, a row of MOUSE AND KEYBOARD that was there), and its hint shows that key. A press zooms in, the next one out, as the engine has it. On foot and in guns with one kind of fire nothing changed; controllers neither.
- Prompts, three faults: (1) with a PS4 or PS5 controller the enlarged button sheet was taken away, so a hint laid out for the keyboard showed a piece of another button; the sheet now stays. (2) A hint kept the picture it was laid out with; now the pictures of a standing
  hint change with the device (hook 81FD20, `HintIcon` in kz3_prompts.cpp), key changes included. (3) A held trigger or resting stick counted as use of the controller at every read, and one count of the mouse as use of the mouse, so the prompts flipped (79 times in the
  user's log). Now a button going down or a stick that moves counts, and while a controller is in use the mouse must move more than 40 counts within 0.3 s; a key or mouse button counts at once. The words of a hint, where the port replaces them, still change only with the next hint.
- Checked in the HAMR ride (`section.sh 3 1`, `KZ_ZOOM_LOG=1`): right mouse 0 zoom changes, middle mouse one per press, both together fire and zoom; v_zoom on G zooms and the hint shows G; hints switched between keys and PlayStation buttons while standing; held trigger and
  slight mouse shake change nothing; on foot right mouse aims; Xbox buttons in Evacuation Orders. Not checked: a real PS4 controller, changing the key through the menu page (the file was used), other two-fire guns.

## The pause menu cost frames (found and fixed 23 December 2026)
- Evacuation Orders 1, RTX 3080, uncapped, same view, play / paused: before 208 / 120 fps at 2160p and 330 / 179 at 720p; now 211-214 / 203 and 336-346 / 337-340. What is left at 2160p is the menu's own drawing (or run to run variation; not looked into).
- Cause: the menu blurs its background (320x180, 4 bytes a texel) in the memory of two shadow maps (1024x1024, 2 bytes a texel; C2980000 and C2DA0000). At each change `surface_prepare` (gpu/surface.cpp) took the picture through guest memory: 4 copies, 4 loads and 6 waits a frame.
- Fix: `common_bytes` and `U_TEXEL_WIDTH` (glsl/texel_width.frag) turn the bytes of one width into the other's on the card. Only for one sample a pixel, the same pitch, B8G8R8A8 colour and 16-bit depth or colour; 24-bit depth still goes through the guest, since it can come out one step off
  (the new test showed it). Above 720p the texels are scaled to the nearest one. `KZ_TEXEL_WIDTH=0` turns it off. Now 0 copies, 0 loads and practically no waits a frame while paused.
- Checked: `rsx_tests scenes`, new scene "shared, other width" against a byte model (350 checks, 0 failed; also with KZ_TEXEL_WIDTH=0, KZ_D32, KZ_NO_EDS); two recordings of the pause menu at 720p and 2160p and `k3_evacuation.kzc` at 720p, all pictures and surfaces byte for byte the same with it on and off,
  no validation errors; 42 presses of Escape in the HAMR section at 1440p. There: play 230 fps, paused 193, with no trip through guest memory; how much it was before was not measured. Only on the RTX 3080: no AMD or Intel card.
- Recording for later comparisons: `build/runs/caps/k3_pause.kzc` (game data, never publish). Backups: `build/snapshots/src_before_pause`, `build/snapshots/play_before_pause`.

## Three fixes from K2XPC: operand limits, lost job, fade pattern (23 December 2026, installed in play/)
At the user's request, without loss of frame rate. Issue numbers are K2XPC's.
- **Issue 80, limits on shader operands** (gpu/shader_fp.cpp `src_prec`, tests/rsx/eval.cpp, tools/shaders/rsx_fp.py): three bits an operand, not two (RENDERER.md). Of the 1,624 fragment programs in the user's list 196 limit an operand, 185 were read
  wrongly; nearly all say "0 to 1", which was lost. **No visible difference found**: 18 recorded moments, most while firing, in 8 levels and 4 frames of the older recordings are the same to the pixel, but for one frame of the pause menu (at most 3 of 255), though such programs draw 114 to 178
  times in each recording counted (levels 2 and 3). In Killzone 2 the smoke had the limit "-1 to 1", which none of these programs has. So Killzone 3's smoke was not too thick because of this, at least where looked.
- **Issue 70, a job wiped out before it runs** (spurs.cpp `list_open`): a job list counts as done only when the lists that add jobs to it are done. Seen in the log: jm_particles adds to jm_gfx and jm_partcl_ray; the first is the pair that froze Killzone 2. The freeze itself
  was never seen in Killzone 3, so this is a precaution. `KZ_FEED_WAIT=0` turns it off. 90 presses of Escape: no stop, never gave up waiting.
- **Issue 44, objects vanish while they fade between levels of detail on Intel** (shader_fp.cpp, stipple): the pattern is read as whole numbers at fixed places. No Intel card here: not tried on one.
- Tests: rsx_tests 591 checks (new: operand limits, an irregular fade pattern), spurs_tests with the new `fed` (Killzone 3's own list functions), and for the first time all of Killzone 3's known programs against the evaluator: 653 vertex and 1,624 fragment programs, none wrong.
  `tools/shaders/keys_pack.py play/userdata/gpu/pipelines.bin build/k3_programs.bin`, then `KZ_PROGRAMS=build/k3_programs.bin rsx_tests programs build/k3_programs.bin`. The evaluator learnt PKG and UPG; their curve is still a guess.
- Speed, RTX 3080, uncapped, before / after: Evacuation Orders 1 at 720p 328.3 / 329.4 fps, paused 330.8 / 334.1; 2160p 211.3 / 211.9, paused 200.4 / 202.0. Interception 3 at 720p 239.1 / 234.6 in separate runs (the same build differs as much from run to run);
  the job protection switched on and off within one run there: 254.3 with, 256.9 without while playing (within the spread), 243.3 and 242.6 paused. GPU time of a recorded frame of it at 2160p: 7.32 / 7.36 ms, medians 7.33 both.
- Backups: `build/snapshots/src_before_three`, `build/snapshots/play_before_three`. `build/fps3.sh` compares two builds (it needs the old one in build/old3).

## Soldiers in the tank's camera flight, Evacuation Orders section 3 (23 December 2026)
- The user saw the ISA soldiers by the rubble in other places than on the PS3, and thought it was new. No fault found, nothing changed. Camera, tank, gunner and the man at the wheel match the PS3 film at a constant offset through the whole flight; only the foot soldiers differ.
- They walk by themselves. After a load or RESTART SECTION they are still running down the rubble; when the player comes through the hall they have already arrived. The user's recordings of 04:35 (older build), 09:41 and 09:45 (restart) show three different arrangements, the PS3 film a fourth.
- Section start, build of 07:13 (`play_before_esc`) twice at 120 fps, current build three times at 120 and twice at 30: same run down the rubble each time, small differences between runs of the same build. A third run at 30 fps landed in another section and was left out.
- **Played from section 2 through the hall (eight flights recorded, waits of 0 to 35 s at the exit door): the places change from run to run.** Three had a soldier in front of the rubble on the left, two nobody by the rubble or column, others further right or nearer the camera. One (10 s wait) has a single soldier by the column in nearly the PS3's place; the same wait a second time put them elsewhere, so it is chance (their AI), not the waiting time alone. The film's second soldier, crouching behind the block, was not seen in that spot. The door does not start the flight, stepping outside does.
  `build/hallrun.sh TAG WAIT OPEN` plays it (several at once), `build/soldps3.py OUT TAG..` compares with the film; KZ_TEST_GOD=1 keeps the player alive, SetGodMode(2) in levelsgod.gum does not. Tools: `build/scene.sh FPS TAG..` (`KZEXE` for another build), `build/soldiers.py`, `build/scenecmp.py`, `build/side.py`.

## RX 580 fog fix taken over from K2XPC (23 December 2026)
- Installed in play/. Works by itself on AMD cards, changes nothing on others. Details and checks: docs/RENDERER.md, last section. Not tried on an AMD card. Backups: build/snapshots/src_before_580, play_before_580.

## ASPECT RATIO and wide screens (26 December 2026, installed in play/)
At the user's request, as in K2XPC: AUTO, 16:9, 16:10, 21:9, 32:9 with the sizes of each. How it works: PC_SETTINGS.md, "Aspect ratio"; the effects: POST_KZ3.md, "Other shapes".
- **16:9 is as before**: 184 surfaces of four recordings at 720p and 1440p are the same byte for byte in the old and the new renderer (`build/same16.sh`). rsx_tests 591 checks, spurs_tests, the text test and replays at 3440x1440, 5120x1440 and
  2560x1600: no failure, no validation error.
- Looked at in the wide and tall shapes: seven sections, menus, GRAPHICS page with a change while it is open, pause menu, films and subtitles, loading, BOTZONE with minimap, marks of the world while turning.
- Two faults found and mended on the way: a green line at both ends of films, and scenery missing in wide pictures, as the engine's detail distances shrank with the width.
- Speed, the user's checkpoint, RTX 3080, no limit, fps and GPU time a frame, old / new: 720p 280.4 / 280.5 (1.99 / 1.98 ms); 1440p 274.1 and 274.5 / 275.9 and 275.2 (2.91 and 2.93 / 2.92 and 2.93 ms); 2160p 208.4 / 206.8 (4.20 / 4.24 ms, measured before
  the detail fix, which does nothing at 16:9; the new build alone later: 199.7 in a view with more draws). New shapes: 2560x1600 275.6 (3.00 ms), 3440x1440 243.5 (3.43 ms: 1.17 times 2560x1440 for 1.34 times the pixels), 5120x1440 201.5 (4.28 ms: 1.47 times for twice the pixels).
- **Not tried**: a real wide screen, the mouse cursor by hand in a wide window, two players on one screen (needs a second controller), AMD and Intel cards.
- Backups: `build/snapshots/src_before_aspect`, `build/snapshots/play_before_aspect`.

## DISPLAY page, SHADOW QUALITY, LEVEL OF DETAIL (26 December 2026)
Installed in play/ (backup: build/snapshots/play_before_display). PC_SETTINGS.md has the design and the costs. Checked: all suites, 20 languages' pages looked at, main menu, mission and BOTZONE pause menus, dragging the bar, settings kept over a restart, two missions and a BOTZONE match at 4096 and 300 % without an error. Not checked: whole missions at 300 %, other graphics cards, two players on one screen. DISPLAY MODE got its row in DISPLAY later that day (backup: build/snapshots/play_before_mode); FULLSCREEN was tried on one NVIDIA card with one monitor only. The first build installed that day hid walls below 100 % detail; replaced the same day. A new hook also needs its lines in runtime/game/exe_exports.txt, k2xpc_game.def and kz2_calls.def, then cmake with env.sh.

## AIM ASSIST and CUSTOM CONTROLS (26 December 2026, installed in play/)
- Both OFF on a first start; details and tests in `docs/INPUT_KZ3.md`. Before it: `build/snapshots/play_before_remap`, sources `build/snapshots/src_before_remap`.
- Checks on the installed build: rsx 596, controller map 57,783, pad 25,876, hints 133 cases (before the last renderer change), 184 pictures the same; 720p at the checkpoint 297.8 and 300.6 fps against 301.0 and 299.7 before.
- Found on the way: a draw could name memory that holds no shader program, which stopped the game (2 of about 50 starts, several games at once). Left out and logged now, cause not known: `docs/RENDERER.md`. Not seen again in 25 starts.
- The crash in Evacuation Orders, section 5, that was open here is fixed: next section.

## The crash in Evacuation Orders, section 5 (26 December 2026, fixed, installed in play/)
- "SPU wws12 (Physics.Character): DMA read of unmapped guest address", about 1 start in 5 with five games at once, older than all recent work. Not special to that section: any level could stop with it.
- **Cause: a race of the engine's own that the slower waking of a thread on Windows opens.** Once per physics step the main thread wakes a worker (1A8CB0 -> C5330) that frees the tree of all bodies (pointer 013B9398) and builds
  a new one (1A9760 -> 1A92E0). The character code waits until the word 01589CE0 is 0 before it sends its job (1A8D68), but the worker sets that word, and only once it runs. Looked at before that, the job went out with the
  old tree, which was freed 0.2 ms later under it. About 5 % of the character jobs were sent in that gap (five games at once); it stopped only when the free fell into the job's few microseconds of reading the tree.
  That the console's worker starts at once is INFERRED (its priorities were not looked at).
- **Fix: `runtime/src/kz3_physics.cpp`.** The main thread sets the word and takes the old tree out of 013B9398 before it wakes the worker, which gets the tree handed over. Nobody waits longer, and the ray jobs (1AA7CC, 1AAE8C,
  1AB7B0, 1AC430), which take the pointer without a check that I found, cannot get the old tree either.
- Tests: `KZ_PHYSICS_LATE=us` lets the worker start up to that much later, `KZ_PHYSICS_GAP=1` is the engine as it was; `build/physrace.sh`, `build/physlevels.sh`. With up to 1 ms: old way 2 of 3 games stopped, fix 0 of 22 starts of
  that section and 0 of 10 other sections (all eight levels); without delay 0 of 7. Play, quit to the main menu and load again three times. rsx 596, spurs 16.4 million, hints 133, pad 25,876 and 57,783: 0 wrong; 184 pictures the same;
  720p at the checkpoint 303.9 and 303.7 fps, before 300.5 and 302.1.
- How it was found: a record of every heap block (who got and freed it, with guest stack), every SPU transfer, and all memory copied with every thread stopped at the fault: `tools/debug/kz3_heaptrace.cpp` (README there).
- Before it: `build/snapshots/play_before_crashfix`, sources `build/snapshots/src_before_crashfix`. The rare "memory that holds no shader program" (above) is not explained by this.

## Frame time spikes and HDR (26 December 2026, installed in play/)
Looked for with `build/spikes.sh` (one game after the other at the user's settings: 4K, 120 fps, post effects at 1080, a copy of the user's own shader folder; walks, turns and shoots) and `build/playspikes.py` (frames more than half as long again as usual). Causes found, largest first:
- **A shader combination drawn for the first time**: the driver needs 19 ms for it (ours 0.2 ms; without its optimisation just as long), in the middle of play. Six Months On, section 3: 15 in 12 s. It happens once per PC and combination. Now `pipelines_known.bin` beside the program lists what was met in all sections and some
  BOTZONE maps (6,538; the user's own list had 3,298), prepared in the background at the start like the player's own. It is game data: never publish it (a release needs K2XPC's way, a list without the programs, `docs/K2XPC.md`). Made by `build/gather.sh`, `build/gather2.sh` (another walk; three or four games at once) and `build/mergelists.py`. The first start with it needs some 15 s of background work on an i7-13700KF if the driver knows none of them (during the opening film), later starts nothing. **What is in no list still costs
  its 20 ms once.** On the way: the driver's cache (90 MB) was written to disk after every such compile and held up the next one; now it is written on loading screens, in menus and at the end. A pipeline that a frame waits for is made at high priority.
- **No free image of the window**: with three, Windows at times kept all of them for 10 to 30 ms. Five now; the newest is shown, so no delay is added.
- **The card asleep after a loading screen**: 210 to 400 MHz instead of 1935, 0.2 s to wake, 10 to 12 frames of 13 to 20 ms at the start of each scene. `gpu/warm.cpp` gives it a little work while a level is read (fewer than 60 draws a frame and the archive read in the last 5 s): in most sections no slow frame after the first any more (27 of 36; 1 to 10 in the others). On an RTX 3080
  135 to 160 W instead of 87 for the seconds of loading (play: 300). Nothing in menus.
- The first frame of a scene still takes 65 to 85 ms (some 300 textures, 20 to 37 MB): the loading screen stands that much longer.
- **Found on the way, two ways in which the game did not end after QUIT** (`kz3_mixer.cpp`): the sound mixer's second thread was never woken (2 of some 28 ends), and its last job was still waiting when its SPU workload was shut down. `build/quittest.sh`; `KZ_MIXER_END=1` forces the first: 4 of 6 hung; with the first fix alone 2 of 30, with both 0 of 80. `build/pstacks.py PID` prints the stacks of a hanging test game.
- **HDR**: `docs/HDR.md`.
- **Measured** (12 s of play in each of the 36 sections, some 47,000 frames; the latest run of each, the list grew between the surveys): 33 sections without a spike, 5 frames in the other three. 6-2: 19.7 and 12.6 ms, 9-3: 29.1 ms, all combinations no list had (added since, not surveyed again); 9-4: 12.6 and 13.2 ms, no
  pipeline, cause not looked for. Before: 8 to 19 in each of the four sections counted. Not surveyed: whole levels from end to end, reloading a checkpoint, BOTZONE, split screen, other cards.
- Speed against the build before, by turns, three runs each (checkpoint, no limit): 720p 288.0 -> 288.2 fps, 4K 203.4 -> 203.0, 1 % lows the same within the runs' scatter. rsx_tests 596, spurs_tests, hints 198/133, pad 25,876 + 57,783: nothing failed; 184 pictures of the recordings the same to the byte with HDR off.
- Note for tests: KZ_HEIGHT, KZ_FPS and the like keep `port_settings.txt` from being written (`build/menus_save.sh` runs without them); `userdata/gpu` is taken from the folder the game is started in.

## Uneven turning with the mouse (26 December 2026, 20:50, installed in play/)
The user still saw slight judder after the frame time spikes were fixed. Their log: 119.9 fps, steady, one frame of 33.7 ms (most likely a shader combination not in the list; the 16 new ones of that session and of the tests were added, 6,554 now).
- **Cause found**: each frame took the mouse at the moment it got there, and frames in which the engine's own step runs (30 a second) get there some 4 ms later. Reads were 8.34 ms apart on average with a spread (sd) of 2.0 to 2.5 ms, so an even turn came out as steps of 160, 60, 80, 100 %, 30 times a second. K2XPC's code for this was taken over as it was.
- **Fix**: `frame_moment()` in `kz3_input.cpp` gives the frames moments as far apart as the blanks (`gcm_blank_ns()`), and `mouse_at()` in `kbm.cpp` says where the mouse was then, evenly between two reports, one report back (1.2 ms with a 1000 Hz mouse, never more than 2.5). UNCAPPED: now, as before. `KZ_MOUSE_EVEN=0` switches the moments off.
- **Measured** (`build/evencam.sh TAG LEVEL SECTION`, `build/evencam.py`; a scripted even turn, 4K, 120 fps): 90 % of the steps within 98 to 102 % of the mean (sections 4-1, 8-1, 2-3); before 54 to 160 %. Turning with a stick and walking were not changed (stick 102 to 117 %; the blend between two engine steps is even, sd 1.2 % of a step).
- **Not the cause, taken out again**: a thread that held frames back until the tick (spread of the blanks 0.44 ms with it, 0.43 without). G-SYNC is really active on this PC, one blank per frame; the timer is right. `KZ_SHOWN_LOG=1` logs the blanks.
- **One crash, not explained**: one start of the test build at 4K ended with an illegal instruction (exit 132) and left nothing in the log. 131 further starts (`build/crashstart.sh`, `build/exeab.sh`) did not repeat it. Whether older builds have it is not known. New: `on_nobodys_fault` in `runtime.cpp` writes the place of any fault nobody handled to the log ("FATAL on thread .. exception ..", offsets for llvm-symbolizer; `KZ_TRAP_TEST=MS` tests it). If a player's log ends so, start there.
- Checks: rsx 596, SPURS, text, pad, 184 pictures identical, 6 quits. Backup of play/: `build/snapshots/play_before_mouse_even`.

## Even frames below the limit (27 December 2026, installed in play/, not yet judged by the user)
The user asked for a smoother frame time graph when the PC does not reach the limit all the time. `runtime/src/pacing.cpp` explains it; `KZ_PACING=0` is the old way, `KZ_PACING=m` measures it.
- **Cause**: the engine moves its world on by the time the last frame took (7C9CF8), and each picture was shown the moment it was done. Below the limit both jitter, not in step with each other. The mouse's moments (`frame_moment()`) went in whole blanks, so at 215 fps under a limit of 240 an even turn came out in steps of 18 to 196 % of the mean.
- **Fix**: the engine's step follows the clock evenly (a filter; exactly one blank while the frames keep up with the limit; it sums up to the real time). Every flip carries the time it shows, one to one through the command queue. The thread `gpu shower` (vk.cpp) waits for the GPU and shows the picture as long after that time as 85 % of the last 48 needed, at most half a frame or 8 ms later than it could. Nobody waits for it. It also asks for the next swapchain image; the recorder doing that itself cost 2 % of the frames. The mouse's moment is the frame's time. With a monitor of fixed refresh that the blanks follow, pictures are not held.
- **The FPS counter** now shows the times at which pictures go to the screen, not the flips.
- **Measured** (checkpoint, `build/pacecheck.sh`, before -> after; "mismatch": how far the time between two pictures and the time the world moved on differ, rms, in % of a frame):
  - 4K, limit 240 (about 221 fps): change from frame to frame 15 -> 5 %, within 10 % of the mean 65 -> 87 %, mismatch 18 -> 6 %; even mouse turn (`build/evencam.sh`): 5 to 95 % of the steps 18..196 -> 95..111 %.
  - two cores with four threads (`KZ_AFFINITY=F00`), limit 120 (about 82 fps): change from frame to frame 20 -> 11 %, mismatch 29 -> 12 %, mouse turn sd 38 -> 21 %. Long frames stay long: 99 % of 20 ms.
  - 4K, 120 held: mismatch 6 -> 3 %, mouse turn 98 to 102 % as before.
- **Price**: from the engine's step to the screen 17.3 -> 17.6 ms at 120, 10.2 -> 10.9 ms at 4K/240, 20.3 -> 23.4 ms on the two cores. Frame rate by turns: 4K/240 224.0 -> 222.7, 4K UNCAPPED 235.6 -> 237.5, 720p UNCAPPED 340 -> 338, two cores 82.6 -> 84.7.
- Checks: rsx 596, SPURS, text 328, pad, 184 pictures identical, quits, F11 / resizing / minimising in play with the Vulkan checker (no message), HDR, pause pages, CO-OP, a match. Not tested: a monitor with a fixed refresh, other cards, whole levels. Backups: `build/snapshots/play_before_pacing`, `src_before_pacing`.

## MODERN and buttons with several actions (27 December 2026, installed in play/)
K2XPC's current state of both, at the user's request; rules, tests and what was not reached: `docs/INPUT_KZ3.md`. Stick acceleration, gyro and input delay stay out, as the user asked on 26 December. CUSTOM CONTROLS is still OFF on a first start; who loaded MODERN before has to load it again.
- Checks: rsx 596, SPURS, text 198/133, pad 25,876 + 57,784 + 2,827,003 (new `tests/pad/test_share.cpp`), 184 pictures identical, 6 quits. Speed against the build before: 720p 291.1 -> 290.9 fps; 4K 203.0, 198.8, 198.1 -> 201.2, 199.2, 199.9.
- Backup of play/: `build/snapshots/play_before_modern`.

## Shader stutter on a first visit (27 December 2026, 03:53, installed in play/)
The user still saw spikes the first time through and not the second. Their log of that run was overwritten, but their own list had 387 pipelines more than `pipelines_known.bin`, all since the build of 26 December 20:50. Later logs: no stalls. All but one of the 387 are pairs of programs in the game's archive; the rules learnt from the shipped list alone would have foreseen both halves of 379.
- **Fix**: `docs/RENDERER.md`, "Shaders ahead of time".
- **Measured with every pipeline new** (`build/halves.sh`, 4K, 120 fps, 20 s of walking, turning, shooting). Section 4-3: 309 long frames before, 3 now, one of them the scene's first frame; 4-1: 1, 6-2: 2, 9-4: 0. Straight into play during the one preparation: 4-3 with some 18 ms four times on this PC; held to 8 threads 47 long frames before, 63 now (30 s, 1080p), so no gain there until it is done.
- **The same picture**: 184 pictures with every pipeline joined the same to the byte, 0 validation errors. rsx 596, SPURS, text 198/133, pad: 0 failed. 6 quits, and 3 in the middle of the preparation.
- Speed old -> new: 720p 287.8, 288.6 -> 287.2, 289.3 fps; 4K 202.5, 203.1 -> 201.0, 203.1.
- `pipelines_known.bin` has the user's 387 too now (6,941).
- Not tried: AMD and Intel cards, multiplayer maps (their lumps are in the scan), split screen. One rough stretch in the user's log is no shader: flip 16200, 95 % 15.8 ms, longest 27.6, as the film of the next scene was opened; cause not looked for.
- Backup of play/: `build/snapshots/play_before_halves`.

## Scenes too bright, and POST PROCESS RESOLUTION (27 December 2026, installed in play/)
The user found a film brighter than on the PS3. Our fault since the effects moved to the graphics card (21 December): the engine's exposure meter was not filled in. Fixed; `docs/POST_KZ3.md`, "The exposure meter".
At the user's request GRAPHICS has POST PROCESS RESOLUTION now (20 languages, ORIGINAL on a first start), and motion blur, depth of field, vignette and the laid-over bloom are really made at that size; same file, "POST PROCESS RESOLUTION".
- Checks: rsx 596, SPURS, text 198/133, pad, the effects against 13 recordings, KZ_POST_CHECK, 184 pictures identical, 6 quits; the row by keyboard and mouse in the pause menu (4K, 1080p) and by mouse in the main menu, saved to the file. Speed with ORIGINAL, old -> new: 720p 287.9 -> 290.9, 4K 203.9 -> 205.7 fps.
- Not tried: other graphics cards, split screen, the row with a controller.
- Backup of play/: `build/snapshots/play_before_exposure`; sources: `src_before_postres`, `src_after_postres`.

## Coarse dots in hair above 720p (27 December 2026, installed in play/)
At the user's request. The pattern that makes soft hair edges was stretched to the console's pixels; now it counts the picture's own. `docs/RENDERER.md`, "Higher resolutions".
- Checks: the recorded film frame (`build/runs/caps/k3_hair.kzc`) at 720p identical (24 pictures), at 1080p, 1440p and 2160p only hair differs (0.2 % of the pixels), its mean brightness the same; the film in the running game at 2160p; 184 pictures of other scenes identical; rsx 596, SPURS, text, pad, 6 quits.
- Speed old -> new: 4K 213.7, 210.6 -> 210.8, 210.4 fps; 720p 294.3 -> 296.2.
- Not tried: AMD and Intel cards. Backup of play/: `build/snapshots/play_before_hair`; sources `src_before_hair`, `src_after_hair`.

## CO-OP with one controller, and TAB (27 December 2026)
- Split screen with keyboard and mouse (player 1) and one controller (player 2), each with its own prompts; TAB opens the objectives, which it never did. `INPUT_KZ3.md`, last section, with what was not tried.

## Enter skips real-time cut scenes; d-pad prompts (27 December 2026, installed in play/)
At the user's request. Enter now reaches the story's real-time scenes, and one quick tap is enough (half were lost, a controller's too). Hints that name the d-pad show keys, or an Xbox d-pad; in CO-OP with a PS4 and an Xbox controller each player keeps his own pictures. `docs/INPUT_KZ3.md`, last section.
- Checks: one tap of 50 to 60 ms of Enter and of cross in the scene of Six Months On 2, with first settings and with the user's; Space does nothing; the pictures with test hints on keyboard, Xbox and in split screen both ways round. rsx 596, SPURS, text 198/308 (new: the d-pad hints of 20 languages), pad, 184 pictures identical, 6 quits. 720p old 259.3, 260.7 -> new 260.4, 258.5 fps.
- Not tried: other scenes than that one, real controllers, the camera key (RELOAD) in the HAMR. The tab on the grenades is one picture for both players.
- Backup of play/: `build/snapshots/play_before_skip_dpad`; sources `src_after_skip_dpad`.

## The warning speaks of the PC; MENU on the start screen (27 December 2026, installed in play/)
At the user's request. The epilepsy warning says "your PC" instead of "your PS3 System", in 20 languages (`warning_says_pc`, port_text.cpp; the page asks PORTW, `k3_notice`); words that are not recognised stay the game's. The start screen says "Press MENU to start" with an Xbox controller.
- Checks: tests/text/run_kz3.sh has the warning of each language from the archive (328 cases); the real game started in all 20 languages, warning and start screen; rsx 596, SPURS, pad, 6 quits. Nothing that runs during play was changed, so no speed was measured.
- Not tried: the very first start of a new player (same page), HEALTHWARNING.GUM (changed the same way, never seen in this version).
- Backup of play/: `build/snapshots/play_before_warning`; sources `src_after_warning`.

## Less GPU and CPU time, second round (27 December 2026, installed in play/)
The user asked for 40-50 % less on both sides, if possible: GPU judged at 4K with 4K effects, CPU at 720p, original settings. The GPU got 37 % less at that setting; the CPU side did not get there.
Old and new build by turns, the checkpoint's first view (RTX 3080, i7-13700KF, about 1,330 draws, uncapped):

| | before | now | GPU time a frame |
|---|---|---|---|
| 4K, effects 2160 | 152-153 fps, 1 % low 101-117 | **228-229, 1 % low 145-153** | 5.96 -> 3.78 ms (-37 %) |
| 4K, effects ORIGINAL | 214, 132 | **244, 148** | 4.09 -> 3.51 ms (-14 %) |
| 720p, ORIGINAL | 302, 157-161 | **353, 172-178** | 1.80 -> 1.36 ms |
| 720p, plaza route, 38 s | 295, 157 | **339, 169** | |

720p at the start of other sections: Evacuation Orders 1: 337 -> 402, Pyrrhus Evac 3: 343 -> 413, Six Months On 2: 280 -> 314, Stahl Arms 3: 269 -> 298, The Reckoning 2: 283 -> 363 (+11 to +28 %).
The day before the same installed build gave 264-273 fps at 720p in that view: the PC itself varies by that much, so only runs by turns count.
- **GPU:** the effects at a higher resolution in one pass and from the pictures themselves (POST_KZ3.md), MLAA only where there are edges, vertices and constants written straight into the card's memory (RENDERER.md).
- **CPU:** lights and shadow beside geometry (SPURS.md, about 8 %), the skinning loops two rounds at a time (SPU.md), the command stream read in runs (RENDERER.md, 2-3 %), the game module built with counts (BUILD.md).
- **What is left at 720p** is one line of work in which each step needs the one before: the main thread 0.8 ms, occlusion 0.75, geometry 0.8 (one job, spread over some 40 functions). With the engine's order kept the floor is
  about 2.5 ms; 40-50 % would need another engine order, and that is not ours to change without risk to the picture.
- **Checks:** 184 surfaces of recordings and 54 of two new recordings equal to the renderer before, byte for byte; effects both ways in the game at 720p, 1080 16:10, 1440p, 21:9, 4K: equal (at 4K the last step into the shown picture rounds
  once less: up to 1 of 255 in some pixels); MLAA 47 comparisons and 10 + 10 frames of the game; the 13 console captures as before; skinning 2.9 million random cases; captured jobs against the reference; paused scenes in both job orders;
  random delays in 12 sections and in CO-OP; rsx 596, SPURS, text 328, pad, 6 quits; validation layer in one section: nothing reported.
- One mistake found by the longer skinning test and fixed before the install: a matrix address that goes round at the end of local store was not seen as touching the output (11 of 240,000 random cases; the game never does that).
- **Not tried:** AMD and Intel cards; a card without Resizable BAR (`KZ_DIRECT=0` does the same: 211 instead of 228 fps at 4K); processors with few cores; a whole level played through by a person.
- Backup of play/: `build/snapshots/play_before_perf3`; sources `src_after_perf3`. Off switches: KZ_CHAIN=0, KZ_RUN=0, KZ_DIRECT=0, KZ_POST_HI=old.

## Trophies as in K2XPC (27 December 2026, installed in play/)
Page and pop-up: docs/PC_SETTINGS.md, "Trophies"; the rules: docs/SERVICES.md. Now the update's set (79) instead of the disc's (52); progress carries over.
Checked: list with keys, wheel and pointer, 16:9, 16:10, 21:9; nine languages (Turkish reads English, the set has no Turkish); completed, kept over a restart, "already", OFF, platinum after the 51 others;
pop-up in menus, a mission with the FPS counter, BOTZONE's start, HDR; validation layer silent. 184 pictures the same as before; 720p 338/337 -> 340 fps, with pop-ups 340; 4K 221 -> 223.
Not checked: a trophy earned by playing (the test word uses the same path behind sceNpTrophyUnlockTrophy; the user's ten were earned through that call), a real controller, CO-OP, 32:9, the other eleven languages.
Backup: build/snapshots/play_before_trophies, src_before_trophies.

## Deaths are no cut scenes; the pointer on the spawn map (27 December 2026, installed in play/)
- **30 fps in BOTZONE.** With CUTSCENE FRAME RATE ORIGINAL the port held 30 while anybody was in the input mode of 6A7E80. That mode is the death camera, and in a match every bot that goes down gets it too (six at once seen), so soon after the first bot went down
  a match stayed at 30. Old build: one switch to 30, never back, in 26 s among bots. New build: none. With UNLOCKED (the default) the frame rate was never touched, but Enter still counted as X meanwhile.
  Now ORIGINAL follows the story's real-time scenes (71CC68), which it had never held: Six Months On 2's opening goes to 30 and back. A campaign death stays at FRAME RATE. `kz3_death_camera` counts only somebody with an action map (+1EC), a player here.
- **"PRESS SPACE TO RESPAWN"**: only Enter did it; the key for jumping does now as well.
- **CAREER SELECTION by mouse** (docs/INPUT_KZ3.md): row SPAWNPOINT, the points of its map, "PRESS .. TO SPAWN". A click on a row with one value no longer spawns.
Checked: three maps, one to four points, 16:9 and 21:9, arrows of the row, death by a grenade, by bots, in the campaign; other pages' pointer (11 of 11 pauses), text 328, pad, rsx 596, quitting. Several points came from a test build that let one side spawn at both sides' places (a hook on
25B6C8, taken out again); a real second point was seen once, held for five seconds only. Not checked: Space at "PRESS SPACE TO RESPAWN" itself (it was seen to arrive as X while the player lay there; X from Enter goes on), CO-OP, a real controller.
Test help: KZ_TEST_WEAK=N (a match: never more health than N). Backup: build/snapshots/play_before_spawnmouse, src_before_death.

## Own icon and name (27 December 2026, installed in play/)
The user's lettering, made into an icon by `tools/icon/k3xpc_icon.py` (`runtime/res/k3xpc.ico`, `k3xpc.rc`): K3 over XPC at every size (the user wants the whole name), without the rust from 40 down. File details say K3XPC, the game window and the text box say Killzone 3 (they still said Killzone 2). The launcher's texts still say K2XPC. File names unchanged. Backup: build/snapshots/play_before_icon, src_before_icon.

## Frame spikes: loading, checkpoints, real-time scenes (27 December 2026, installed in play/)
At the user's request, from the user's log of that afternoon. docs/HITCHES.md has the causes, the numbers and the tools.
- Play stood still for about 620 ms when a part of a level was loaded: 91 to 174 ms now, or nothing where it was announced in time. Single frames of up to 102 ms while texture memory is tidied up: 13. The real-time scene of Icy Incursion after the crash: 80 fps -> 120 to 156 at 4K.
- Checkpoints: saving makes no long frame; going back to one makes one of 18 to 19 ms.
- The log names the cause of any further long frame ("long frame N: ..").
- Checked: rsx 603 (two new tests: shared memory at random, the right choice of a picture), SPURS, text 328, pad, quitting, the surfaces of the recordings (176 equal, 8 no longer listed because nobody uses them), guest memory at 292 places of four recordings, 8,192 unpacked pieces against the SPU's way, level parts old against new, CO-OP and a match started and played for a minute, 4K and 720p speed, 120 fps limit even.
- Left: the first frame after a loading screen or film (56 to 149 ms, at the cut itself), 12 to 15 ms at the first frames of a scene, effects that fill the picture at 4K.
- Not checked: a whole level played by a person, AMD and Intel cards (the video memory now has two views, `KZ_LOCAL_VIEW=0` is the old way), processors with few cores.
- Backup of play/: `build/snapshots/play_before_hitch`; sources `src_before_hitch`, `src_after_hitch`.

## JETPACK has its own key (27 December 2026, installed in play/)
- MOUSE AND KEYBOARD has a row JETPACK, F at first, in 20 languages; Shift is SPRINT only. While the jetpack is on, F does not reach the flashlight. The hint says "Press and Hold F to use Jetpack". Files without the row get F by themselves. Details: docs/INPUT_KZ3.md.
- Checked: play with and without the jetpack, changing the key in the menu (no other row loses its own), text 328 cases, pad 25,876 + 57,784 + 2,827,003 checks, 0 wrong. Not checked: BOTZONE and split screen with a jetpack.
- Backup of play/: `build/snapshots/play_before_jet`; sources `src_before_jet`, `src_after_jet`.

## A skipped scene's sound ends with it (27 December 2026, installed in play/)
At the user's request ("double audio .. after you skip it the audio still plays in the background").
- Cause: a real-time scene starts its speech and score as localized sounds (7160D0 -> 810690). When it stops, the engine only takes the speaker off them (716200 -> 807E40); they run to their end, up to 15 s, under the play and its own speech. The engine's code, so the PS3's as well by reading it; no PS3 was tried.
- Fix (kz3_cutscene.cpp): on a skip only (state 2), what the scene started and still runs is ended with the engine's own stop 807720. A scene that plays out is untouched. The log says "cut scene: skipped at tick N, M of its speeches ended with it". `KZ_SCENE_TAILS=1`: as before.
- Checked against the sound of the PS3 footage (the scene is at 1:37:02): before, 8 of 10 skips left the scene audible (at the other two no speech was running); now 0 of 8, from 3 to 34 s. The scene played in full: same content and level as the PS3's, nothing twice, at the user's settings. Left half way through RESTART LAST CHECKPOINT or the main menu: nothing of the old one in the next. Six Months On 2 skipped too. rsx 603, text 328, pad, SPURS, quitting.
- Not checked: a skip in CO-OP (by reading, the other player's arrives as the same state), a person's ears.
- Found beside it, not changed: with several games at once on the PC the mixer came late and the port's ring was played twice (43 ms). None in a whole scene with one game (`python build/cprep.py RUN`).
- Tools: build/cpsweep.sh (skips at chosen moments), cpleft.py (is the scene still heard), cpleave.sh and cpstart.py (left half way), cpps3b.py (against the PS3). Backup of play/: `build/snapshots/play_before_cutsound`; sources `src_before_cutsound`, `src_after_cutsound`.

## The log can no longer hold up the picture (28 December 2026, installed in play/)

- The user's last sitting had 174 long frames, 25 of them exactly on the frame where the port writes its status lines (every 300 frames; 1 by chance), up to 1.3 s, while a download manager kept the disk busy. `kz_log` wrote and flushed on the calling thread, so the thread that draws waited for the disk.
- Now `kz_log` (runtime/src/runtime.cpp) puts the line in a fixed 1 MB buffer and a thread named "log" writes it. Full buffer: tellers wait as before, nothing is dropped (the user's session: 237 bytes/s, so over an hour of a disk that writes nothing). `kz_log_flush` before every direct write to stderr in fatal paths, `kz_end` for every end of the process by itself.
- Measured (`build/stalltest.sh RUN EXE`, the log through a pipe that is read once in 2 s, for 30 s, 720p, 120 fps): before 14 frames over 500 ms, longest 2.0 s, 117 frames shown; now none over 50 ms, 3532 frames. At the end of the stall the new build had one frame of 3.1 s: the test's extra log lines (36 KB/s) had filled the buffer.
- Crashes on purpose with a slow log (`build/logcrash.sh`, 4 of 4): the report is the last line and all lines before it are whole. Quitting 3 of 3. Suites: rsx 603/0, SPURS 0 failed, text 328/0 wrong, pad 0 wrong.
- Not covered: a program that is killed from outside loses the lines still waiting for the disk. The game's own loading from a busy disk can still make frames long. The list of met pipelines (`key_write`, gpu/pipeline.cpp) is still written by the thread that meets one; rare, left. The real disk was not kept busy in a test, a pipe stood in for it.
- Backup of play/: `build/snapshots/play_before_log`; sources `src_before_log`, `src_after_log`.

## The launcher and the first package, K3XPC 1.0.0 (28 December 2026)
Asked for: the launcher as K2XPC has it, in a Killzone 3 PS3 style, every shader compiled on NVIDIA and AMD, no false virus alarms if possible, a zip for a test on an AMD PC. All of it: `docs/LAUNCHER.md`.
`build/package/K3XPC-1.0.0.zip`, 74.5 MB. Not published anywhere. The updater looks at github.com/dodoflump/K3XPC, which has no release yet (the launcher says so).
- Found on the way and fixed: three vertex programs with a forward branch were never drawn; programs that are in the archive with several sets of names were kept by chance (a few dozen halves came and went); a folder with an accent could not be built in;
  the log could not be read while the game ran; graphics built into the processor now start with at most 1080 lines, as in K2XPC (`gpu_integrated`, `KZ_INTEGRATED=1` to test).
- A shader that stops the driver is found and left out by itself (K2XPC's issue 6).
- Not tested: a real AMD card (the compiler of RDNA 3 and 4 took every shader; RDNA 1, 2 and older have not seen them), a decrypted ISO, the updater with a real release, another PC.

**The decrypted added data is required now** (the user, 28 December 2026: many will try BOTZONE without it). The launcher neither builds nor starts the game until the update's `added_data_ps3.psarc` is there, decrypted and whole; it says whether it is missing, still encrypted or damaged
(`Status::no_added_data`, `build/addcases.py`: five cases). The game's own way without it stays (22 December, "BOTZONE works"), for a file that vanishes later. The README's "extra BOTZONE maps" was wrong: it is the update's versions of the maps. New `K3XPC-1.0.0.zip`.

**The European disc works (28 December 2026).** BCES01007 as a decrypted .iso with its update 1.14: `data_ps3.psarc` byte for byte the USA disc's (`build/isocmp.py`), the decrypted EBOOT.elf and added_data_ps3.psarc too; only PARAM.SFO, PS3_DISC.SFB, LIC.DAT and 21 small
patches of the update differ. Installed from the zip of that day (`python build/fresh.py eu`): 38,170 shaders, start of the first mission with its films, a BOTZONE match, saves as BCES01007-KILLZONE3. The first test of an .iso as well. Supported officially in the zip e7e891af… of the same day (`kGameVersions`), which was installed and played the same way with the EU disc's own files and the (identical) USA data_ps3.psarc by link (`build/eudisc.py`), as the .iso was gone by then; launcher cases EU, USA and both mixed: `build/regioncases.py`.

**Map packs, optional (28 December 2026).** The user's three decrypted USA packs work: all eight maps with bots, two of them (The Junkyard, Tharsis Depot) added to BOTZONE by the port, as the game's own list leaves them out. Launcher, shaders (only compiled with a pack), checks: `docs/LAUNCHER.md`, "Map packs".
Tests: `build/bot.sh` with `. build/dlcenv.sh`, `build/dlccol.sh` (pipeline lists), `build/dlccases.py` (launcher), `build/board.py` (scoreboards). Installed in play/ too (backup `build/snapshots/play_before_dlc`, sources `src_before_dlc`, `src_after_dlc`); zip 47e5f65a…. Speed as before (720p, 240 cap, 2 runs each). Not tested: packs of the European game, a fourth pack (the game asks for one; none is known), online play (there is none in the port).

**A real AMD card (28 December 2026, the user's report).** The zip 47e5f65a… or the one before on a PC with an RX 6700 XT (RDNA 2) and a Ryzen 7 5800X3D: "worked and ran amazing", at 1440p 150 to 180 fps, up to 280 to 300 in some scenes, at 4K a locked 120 fps; settings: 1440p with post process 1440p and shadows ORIGINAL, 4K with post process 4K and shadows HIGH, no log seen. For the GitHub page. This was the first run on AMD hardware.
Next: a ROG Ally (RDNA 3, graphics built into the processor), by the user.

## What a first start has (28 December 2026, asked for by the user; in the zip e25caacf... and in play/)
- MOUSE AND KEYBOARD: SPRINT and CROUCH on TOGGLE, AIM on HOLD, AIM SENSITIVITY 40 %, AIM ASSIST OFF (as before). SET TO DEFAULT gives the same.
- RESOLUTION and FRAME RATE are the monitor's (as before; graphics built into the processor: at most 1080 lines). **POST PROCESS RESOLUTION** goes with RESOLUTION until the player chooses one: `post_process_resolution -1` in port_settings.txt, the largest of 720, 1080, 1440, 2160 that fits (`post_now`).
- SHADOW QUALITY 1024 (ORIGINAL); it was AUTO, which grows with the resolution. LEVEL OF DETAIL 100 %, TROPHIES ON: as before.
- Files that exist keep their values, also `post_process_resolution 0` and `shadows 0`.
- Checked: a start without files here (2560x1440, 240 Hz); told of other screens (1920x1080, 3840x2160, 2560x1600, 1280x800, and 1920x1080 and 2880x1800 with KZ_INTEGRATED=1); the three pages; the arrows on both resolution rows; crouch and sprint in play; the user's own files unchanged; rsx 603, SPURS, text 328, pad.
  A clean install from the zip with a BOTZONE match at 1440p: about 235 fps, no shader wait. Not tried: another real monitor, a real handheld. Before: `build/snapshots/src_before_defaults`, zip `K3XPC-1.0.0_dlc_47e5f65a.zip`.

## The first launch is faster (28 December 2026, evening; in the zip 595891fe...)
Asked for by the user: "can we speed up compiler? just make sure nothing breaks be perfect with it". `docs/LAUNCHER.md`, "Faster since the evening". 106 to 88-91 s on the PC here (three runs each, shaders new to the driver); PCs with little free
memory gain far more, because AUTO reckoned with 1.5 GB for a compiler that needs 239 MB at most.
- The same game code: 792 of 792 objects, the module and the shader lists byte for byte as before, also with 4 threads, with 2.9 GB free, with all three map packs (45,736 shaders), in a folder with accents and spaces.
- Things going wrong, all tried: compilers out of memory (a real limit of 700 MB), a file held by another program for a while and for good, every SPU file failing, CANCEL while translating, compiling and preparing shaders, a shader that stops the
  driver. Each ends with the right module or with a clear message, and nothing keeps running.
- Clean install from the zip with the launcher (62 s; the driver had seen the shaders before) and a BOTZONE match at 1440p: about 235 fps, no shader wait. rsx 603, SPURS 16,064,066, text 328, pad: 0 wrong. Defender: no threats.
- Not tried: a real PC with 8 GB or a hard drive. Before: `build/snapshots/src_before_fastbuild`, zip `K3XPC-1.0.0_defaults_e25caacf.zip`. `play/` is not touched: nothing in the game itself changed.

## The ROG Ally and the opening films (28 December 2026, night; in the zip 7a983328... and in play/)
The user's report of the zip e25caacf... on a ROG Ally: "played fine", but some long frames, the opening films very slow at first (on the RX 6700 XT too), and sound breaking up at 15 W. `docs/HITCHES.md`, "Few or slow processors". The films' cause is
certain, in our own code, and gone; the sound and the stutter were reproduced here with few slow cores and are fixed there (three of them: 28.5 to 19.2 ms a frame, 150 late sound blocks to 0). The longest stalls in that log (150 to 440 ms) could not be made to happen here.
- Checked: rsx 603, SPURS, text 328, pad, spurecomp: 0 wrong; 360 fps at 720p and 240 at 4K as before; a clean install from the zip, BOTZONE matches on all cores and on four slow ones (no late sound). The card still stays awake through loading screens (first frames after it: 1 over 12.5 ms, without it 9).
- Not tried: a real ROG Ally or RX 6700 XT with this build. Before: `build/snapshots/src_before_ally`, `play_before_ally`, zip `K3XPC-1.0.0_fast_595891fe.zip`.

## The echo on the ROG Ally (28 December 2026; in the zip 3848d3aa... and in play/)
The user's report of zip 7a983328...: every sound twice on a ROG Ally. Our fault, not the Ally's: the sound's programs were translated the slow way and one thread could not keep up at 15 W. Cause, fix and figures: HITCHES.md, "The echo on everything".
- Not tried: a real ROG Ally with this build. Before: `build/snapshots/src_before_echo`, `play_before_echo`, zip `K3XPC-1.0.0_ally_7a983328.zip`.
- **One test start crashed, not explained**: inside NVIDIA's shader compiler (`nvoglv64.dll`, address 8, called from `lib_build`) while three games made their 31,000 shader halves at once; not repeated in 12 such starts, 9 of them cold (`build/coldstart.sh`), nor in any single start.
  Not a lack of memory, no hardware error in Windows' log. With the illegal instruction of 26 December the second fault on this PC that never came back.

**On GitHub (28 December 2026).** The page, the source and release v1.0.0 are in dodoflump/K3XPC (private at that time). `tools/package/make_source.py` lays out what is published and refuses game files. The package's programs now build without translated game code (CMakeLists.txt; before, CMake stopped), so
the published source makes K3XPC.exe by itself: built from the export alone in 21 s, installed as a player does, a BOTZONE match, quit: no fault.
Public since the same evening. The launcher against the real release: 1.0.0 says UP TO DATE; told it is 0.9.0 (`KZ_UPDATE_AS`) with two files altered, it downloaded the release, replaced those two of 328, kept userdata and started the new version.

## The crashes on the ROG Ally (28 December 2026, night; K3XPC 1.0.1, in play/ too)
The user's report of 1.0.0: "played fine then kept crashing". Two logs, both in Evacuation Orders: brbClient reading address 100, brbDriver reading address 0. **A flaw of the game's own sound mixer that a late thread brings out**: `runtime/src/kz3_mixer.cpp`,
"A pass with too many jobs". A pass of the mixer has half of a ring of job descriptors per sound group and nothing checks whether it is full; seven blocks in one pass (the thread woke late) times three jobs a block do not fit into 16, and the 17th is written
over the next group. Not the new translation of the sound programs (56,000 altered jobs, old against new: no difference), and not only the Ally: any PC whose processor is busy for 35 ms. Now a job without room gets a descriptor in memory of ours.
- Reproduced: with six groups sorted in between (`KZ_MIXER_ARM=1`) the old way ends 16 of 16 starts, with the Ally's second fault; the new way 0 of 16, with up to 42 jobs where 16 have room. Three jobs a block were also seen without any forcing.
- Checked: four games in Evacuation Orders for 45 s each, one with every job in spare memory (385), one with the worst case; rsx 603, SPURS 16,380,331, text 328, pad, audio, scalar: 0 wrong. 1.0.1 unpacked over an installed 1.0.0: the launcher builds the
  game code again by itself, userdata stays, a BOTZONE match at 1440p: 236 fps as before.
- Test helpers: `KZ_MIXER_TEST/LATE/ARM`, `KZ_FATAL_MEM=FILE,FROM,TO,..` (guest memory at a failure), `build/startcrash.sh`, `build/latetest.sh`, `build/rings.py`, `build/upgrade.py`.
- Confirmed by the user on the ROG Ally: no crashes any more. Before: `build/snapshots/src_before_brb`, `play_before_brb`, `before_1.0.1`.
- **Published** as the release "K3XPC 1.0.1 Hotfix" (v1.0.1) the same night. The released 1.0.0 offers UPDATE TO 1.0.1 and updates itself from the real release: 6 of 328 files new, userdata kept, starts as 1.0.1.

## Issue 3: a BOTZONE match stopped by the renderer (28 December 2026, night; released in 1.0.2)
https://github.com/dodoflump/K3XPC/issues/3, version 1.0.1, RTX 5070, after 553,000 frames: "fragment program: operand limit 6 at quad 0". Our bug: a draw named memory the engine already used for something else, and our check took it for a program. docs/RENDERER.md, "Memory that holds no
fragment program".
- Fixed: such a draw is left out, whatever the memory looks like (`fprog_get`, `fp_check(.., whole)`, `cannot`, `foresee_has`). Only a program of the game's own archive that we cannot make still stops the game. The renderer waited 32 ms each time, which was a visible hitch and never helped; 2 ms at most now.
- The old code stops at the new test "no program drawn" with the player's very words, the new one passes. rsx_tests 611, text 328, pad, audio: 0 wrong; all 3,882 fragment programs of the archive pass the stricter check (`KZ_AHEAD_WHOLE=1`).
- **Not fixed: why the engine does that.** What is left of it: one object missing for one frame, some eleven times in an hour of play.
- **Unexplained, once in about 17 starts:** a test game crashed inside NVIDIA's shader compiler (nvgpucomp64.dll, C0000005, thread "gpu pipelines") while four games prepared all 30,505 halves at once on the i7-13700KF. The other three made the same halves without a fault, so it is not one of our shaders by itself. Memory running out or the
  processor are possible; neither is shown.
- SPURS 0 failed. Four games at once for 100 s with the final build: one real case came up (The Reckoning or its neighbours, put 13008 again), left out, no stop. In `play/` since that night, together with its k2xpc_game.dll (before: `build/snapshots/play_before_issue3`).
- Test helpers: `KZ_QUEUE_BEHIND=MS`, `KZ_AHEAD_WHOLE=1`, `build/progstress.sh`, `build/earlyab.sh`, `build/botmove.sh`. Before: `build/snapshots/src_before_issue3` (gpu folder only).

## Issue 4: the field of view jumped back in cover, melee, with heavy guns and at ammo boxes (29 December 2026; released in 1.0.2)
- Cause: these have camera records of their own, which kept 80 degrees. Now every first person camera gets the player's angle when it begins (kz3_input.cpp, `camera_met`; docs/INPUT_KZ3.md, "Field of view").
- Seen in play at 110, old and new build side by side: cover with the knife and aiming (9-1), ammo box (2-3), heavy gun carried (2-4). New build only: gun on its mount (2-4), HAMR's gun (3-1), dying (5-3), brutal melee (two BOTZONE matches).
- Standard settings: every record 80 and 60 as before. Changed while in cover: 80, 100, 110 and back to exactly 80. Pad, text and audio tests pass.
- Not tried: valves, doors and charges at a wide view, the exoskeleton, split screen.
- Installed in play/ (before: build/snapshots/play_before_issue4). Goes into 1.0.2 with issue 3.

**Stereoscopic 3D, issue 8 (29 December 2026).** The game's own 3D as an option, OFF by default: OPTIONS > SET UP 3D TV, side by side or top and bottom, 20 languages. Details and tests: docs/STEREO3D.md.
- Not tried on a real 3D screen. 2D speed unchanged.
- Installed in play/ (before: build/snapshots/play_before_stereo). Released in 1.0.3.

**The Asian disc works (issue 7, 29 December 2026).** BCAS25008 as a decrypted .iso with its update 1.14: `data_ps3.psarc` byte for byte the USA disc's (`build/isocmp.py`), the decrypted EBOOT.elf and added_data_ps3.psarc too; 28 small patches of the update differ from the USA's (22 from the EU's).
- The public 1.0.2 zip takes it as it is (`python build/fresh.py asia`): built, 38,170 shaders, a BOTZONE match, level 2-1, saves as BCAS25008-KILLZONE3. Its launcher only notes that it was not tested with this disc.
- Listed officially since the same day (`kGameVersions`, launcher and package texts, README draft), checked in the launcher (`build/regioncases.py`). Released in 1.0.3. Asian map packs not tried.

**K3XPC 1.0.3 is public (29 December 2026).** Stereoscopic 3D and the Asian disc. Zip b2984be2…, source zip 854b918d…, commit 0cd7c6f. Tested with that zip: an installed 1.0.2 updated (68 s), 3D switched on in its menu, level 2-1; a fresh install with the Asian copy (83 s) and a BOTZONE match; the public files are the tested ones; a public 1.0.2 launcher updated itself (`build/selfup.py`, `build/insttest.py`).

**Crash with CUSTOM CONTROLS at a gun or in a vehicle (issue 13), fixed 29 December 2026, installed in play/ (before: build/snapshots/play_before_issue13), not released.** Our own code (`gun_reloads`, kz3_input.cpp) looked for a mounted gun's weapons in the soldier who had walked last instead of in the
gun. What it read there was no address: a crash on the main thread, lr 004DC5B0, mostly when Pyrrhus Evac begins after the first level. Needs a controller in use and CUSTOM CONTROLS on. Reproduced with 1.0.3 (two sections one after the
other, `build/twosec.sh`); the gun is now read in its own update (hook 5F6BB4). The second log of that issue is no crash: the window was closed in the menu.

**The Helghast visor of the prologue in wide pictures, fixed 29 December 2026, installed in play/ (before: build/snapshots/play_before_visor), not released.** In 21:9 and 32:9 its red grid was a box with hard edges in the middle; now it reaches the edges as in 16:9. Checked: all three sections of the prologue, 16:9, 16:10, 21:9, 32:9, highest FOV; renderer tests 611 of 611. See PC_SETTINGS.md, "Aspect ratio".

**Issue 12, spawning by mouse in Guerrilla Warfare, fixed 29 December 2026, installed in play/ (before: build/snapshots/play_before_guerrilla), not released.** The row says SPAWN and has no points, so the pointer ignored it; a click on it or on the map spawns now. Checked: three maps, 21:9, after a death, during the countdown (nothing happens, as with Enter), career by mouse, controller, Warzone and Operations as before.

**Issue 10, REMOVE 3D FILMS in the launcher, built 29 December 2026, installed in play/ (before: build/snapshots/play_before_films3d; sources: src_before_films3d), not released.** LAUNCHER.md. Checked on hard-linked copies: 62 files gone, a file in use, ESC and NO, a mounted .iso offers nothing; 2D as before;
3D without them: chapters 2-1 and 4-1 flat with subtitles, on into the level; 3D with them as before. Not seen: the button on the page with PLAY (needs a built package: look at it with the next one), an install in a folder Windows protects. The new hook 8EF5BC needs the game code built again, as any release does.

**K3XPC 1.0.4 is public since 29 December 2026** (commit 7182df7): issues 13, 12, 10 and the ultrawide visor. Checked with the shipped package: fresh install, the page with PLAY, REMOVE 3D FILMS there, the game from PLAY, 1-1 in 21:9, a Guerrilla Warfare spawn by mouse, 3-3 with CUSTOM CONTROLS, 1.0.4 over a built 1.0.3, the launcher's own update. `build/linkinst.py` installs with hard links.

**Launcher of 1.0.4 went backwards, repaired 29 December 2026 (issue 17), not released.** `launcher.cpp` for REMOVE 3D FILMS had been written onto an older copy of the file. Lost, and back now: the texts for a missing, encrypted or damaged `added_data_ps3.psarc` (1.0.4: "optional", an empty STATUS and no build button), the DLC line, the European and Asian discs in the texts, the Killzone 2 disc's message, and handing the map packs to the shader preparation (1.0.4 with packs asks for PREPARE SHADERS at every start). A status without a text no longer compiles (`-Wswitch` as an error). The button now also shows right after PREPARE SHADERS. Checked with the package build: added data missing, encrypted, damaged; three map packs: prepared once, the next start has PLAY, the game starts. `build/linkinst.py` has ADDED=, DLC=1, EXE= for it. Before a release: diff every file with the last release's commit and read the removed lines.

**Black posters and the brightness setting (issue 15), fixed 29 December 2026.** Two causes, both in all versions up to 1.0.4.
- Posters, dirt, tracks: the fragment instruction PKG ("pack four bytes with gamma") applied the curve to three values only. A wall keeps twice the packed brightness of its baked light in the lit picture's alpha; a decal halves and squares it and multiplies by 17, and 17 x (0.0363 + 0.0717 + 0.0096) = 2.0 is the wall's own factor. So the fourth value has the curve too (`shader_fp.cpp`, PKG; UPG, which no program of the game uses, likewise). 1,274 of the 1,624 fragment programs use PKG.
  Found with `build/runs/caps/k3_posters.kzc` (Evacuation Orders, marker M_BURNING_RICO_MELEE_DOOR). A replay's last picture comes from the recorded post effects: look at the surface C1E40000 instead. Five recordings before and after: only decals differ. rsx_tests 611.
- `kShaderTranslator` 1 -> 2: the launcher has the shaders prepared again, once.
- BRIGHTNESS (OPTIONS > DISPLAY) reached `cellVideoOutSetGamma`, but nothing used the value. Now the finished picture is raised to that power (`with_brightness`, state.cpp; 0.80 brightest, 1.20 darkest); at 1.00 nothing is done. Checked in the menu, in the level and after a restart (the game sends the saved value at its start).
- Test tools: `KZ_DRAW_LOG_FP` writes the vertex program, its constants and the first vertices too, `KZ_DRAW_LOG_TEX=DIR` textures, `KZ_SHOT_ALPHA=1` the alpha as grey, `KZ_GAMMA`; `build/drawfind.py` (which draws change a pixel), `build/drive.sh` (steers a running test game).

**K3XPC 1.0.5 is public since 29 December 2026** (commit a73ea4f): issues 15, 16 and 17. Checked with the shipped package: missing, encrypted and damaged added data; 1.0.4 with three map packs updated to 1.0.5, the next start has PLAY; the first level. The posters themselves were seen in the development build.

## Issue 22, second half: the film's music goes on at the title screen (29 December 2026, fixed, released in 1.0.6)
- Our bug. LOGO.GUM starts Menu_Music_1, which is the music of the logo and the story film; PREINTRO.GUM's OnPageOff stops it; INTRO.GUM's OnPageOff starts Menu_Music_2 for the title. Our SKIP goes from the logo or the story straight to the title (`k3_intro`, port_menu.cpp, `leave`) with PlayMusic("Menu_Music_2") and no StopMusic.
- Measured (`build/intro.sh` with KZ_AUDIO_DUMP, `build/imcmp.py`): skipped in the logo or the story, Menu_Music_1 runs on without a break for the 15 s looked at and Menu_Music_2 is not heard; skipped in the intro, only Menu_Music_2, as in the game's scripts.
- Fix: gMenu:StopMusic() before PlayMusic in `leave`. The same three skips again: only Menu_Music_2 from the first half second on, as after the intro.
- Checked with the keyboard; a controller's SKIP runs the same page function. The mouse half is below.
- Backup of play/: `build/snapshots/play_before_skipmusic`; source `src_before_skipmusic`.

## Issue 22, first half: the mouse read just in time (29 December 2026, released in 1.0.6)
- Killzone 3 reads the mouse at the start of a frame and shows that frame a blank or two later. Now the main thread waits before the player's view takes the mouse, until just before the blank that lets the frame go (gcm.cpp, "the mouse read just in time"; `late_turn` in kz3_input.cpp). The picture leaves at the same blank as before.
- Mouse read to picture shown, median, old and new (`build/latab.sh`, 18 s each): 30 fps 69.7 and 14.8 ms; 60 fps 1440p 35.2 and 9.5; 120 fps 1440p 17.1 and 7.2; 120 fps 4K 17.6 and 7.6; 240 fps 1440p 8.8 and 6.3. Frame rate the same; 1 % low the same or better, but 184 against 190 at 240 fps (within the spread).
- Turning at 4K and 120 fps (`build/evencam.sh`): read every 8.34 ms, sd 0.03; steps within 2 to 3 % of each other. Also tried: the exosuit, pause and resume, window, borderless, fullscreen.
- UNCAPPED has no blank to wait for and is as before. In the first 5 s or so of a level the old way applies. KZ_JIT=0 is the old way.

## Issue 24: "the GPU did not finish a picture in 10 s" (29 December 2026, released in 1.0.6)
- A player's 1.0.1 stopped after 21 minutes in the snow level, at 165 fps. **The cause is reasoned from the log and the code, not reproduced**: the GPU itself waited for the display to give an image back, so when one never came, every picture after it stood still, and so did the jobs that wait for the GPU.
- Now the thread that shows pictures waits, with a fence, and an image goes to the GPU's work only when it is free. When none comes back within 2 s that is logged and the swapchain is made anew. `KZ_ACQUIRE_STUCK=N`: the display never gives the N-th image back. Tried so in a window, borderless and fullscreen: a stop of 2 s, then the game goes on. A picture that is not done after 3 s is logged with what it held.
- Minimised, restored, resized, both quickly after each other: `build/winmode.sh MODE FPS` (0 window, 1 borderless, 2 fullscreen).
- UNCAPPED takes them with a fence too (only KZ_PACING=0, a test, uses the semaphore); an earlier note here said otherwise.

**Second log of the same player (29 December 2026, after the comment "still occurs with the latest version"): it is from 1.0.5**, which has no fix (line 6 "1.0.5 is the newest version"; the comment is of 22:17 UTC, 1.0.6 came out at 22:20:59). So it says nothing about 1.0.6. RX 7900 XT, 1920x1080, 165 Hz, MONITOR, borderless; about 12,150 flips in, 165 fps or a little below, GPU 3 ms a frame. What it does show: the fatal line needs a wait that only times out; a card whose work hangs is normally reset by Windows after about 2 s and gives "device lost", which ends with another line. So the GPU most likely waited for something, which fits the cause fixed in 1.0.6. Not proven.

New since then (released in 1.0.7): after 3 s `stuck_told` (vk.cpp) writes for each open batch "not begun, the GPU waits", "begun and not through, the GPU is stuck in it" or "through, but its end was not told", from the time stamps at a batch's start and end. Test: `KZ_GPU_WAITS=FLIP` lets the GPU wait for ever from that flip on; it ends with the player's very line, after "not begun, the GPU waits". The "begun" case is untested on purpose: it would make Windows reset this PC's graphics. Backups: play/ `play_before_stuck2`, sources `src_before_stuck2`.

## Issue 20: water missing at a wide field of view (29 December 2026, released in 1.0.6)
- See PC_SETTINGS.md, "Water at a wide view" (kz3_water.cpp). The warning beside the slider is gone (`PORTA-7`, `txt_warn`).
- Backups for the three: play/ `build/snapshots/play_before_jit`; sources `src_before_jit`, `src_before_stuck`, `src_before_water`.

**K3XPC 1.0.6 is public since 29 December 2026** (commit 702ebd1): issues 20, 22 and 24. Checked with the shipped package: a new install, 1.0.5 updated to 1.0.6 (the game is built again, both end at PLAY), Evacuation Orders 4 at 110 degrees and 1440p at a steady 120 fps with the water fix at work.

## Issue 30: gone within seconds of PLAY, with nothing in the log (29 December 2026, installed in play/, released in 1.0.7)
- A player (Windows 11): the white window for a second, then nothing; with WhatsApp closed it started. **Not proven for that PC** (no log, no memory figures yet), and no crash in 27 starts here. What fits, and is a fault of ours: with too little memory left in Windows (`build/memcap.py SLOT MB SECONDS`, a job with a limit) 1.0.6 ends 0.6 to 5 s after its start with code C0000409 and no reason in the log. The C++ library ends the program itself (abort) and Windows never asks our filter.
- Now memory that cannot be had is told with its size, every other abort with its exception, both with the calls that led there; every failure and every start with the memory the PC has and has left (runtime.cpp, `on_no_memory`, `on_abort`, `memory_told`). The player gets a message in the game's language (`--no-memory LANG`, a K3XPC of its own that starts when this one ends; `build/boxes.py` reads all 20).
- The driver's shader cache (277 MB fresh, 350 MB here) was read whole into memory beside the driver's own copy, right after the window opens, and again when it was written. Both now go through the file seen as memory: peak of a start 2,440 instead of 2,780 MB; the time of a start is the same, and so is the size of the file that is written.
- Tests: `KZ_TRAP_TEST=MSa`, `MSt`, `MSm` (abort, exception, memory), `KZ_MEMORY_BOX=0` (no message), `build/startloop.sh SLOT ROUNDS SECONDS`. Backups: play/ `play_before_memory`, sources `src_before_memory`.

## CHEATS and dead zones (29 December 2026, issues 18 and 26, installed in play/, released in 1.0.7)
- PC_SETTINGS.md, "CHEATS" and "LEFT and RIGHT STICK DEADZONE". Eight new hooks (cheats.cpp). Backups: play/ `play_before_cheats`, sources `src_before_cheats`.

## Issue 24, third log: the game stands still when the display driver hangs (29 December 2026, installed in play/, released in 1.0.7)
- The player's log of 1.0.6 confirms that the display stops giving images back, at about flip 121,800, with the window in front. The new swapchain of 1.0.6 stopped at once too, and after the second one there is no display line any more: a job wait of 10 s, then "window closed", and only then frames again. **The driver did not come back from a call**, and the recorder, which feeds the GPU, had made that call. Holding the second swapchain in a test (`KZ_DISPLAY_DEAD=9000,19,6`) gives the player's lines one for one. Which call it was, and why his display stops, is not known.
- Now the shower makes the swapchains as well (`swap_make`, vk.cpp); the recorder says what it wants (`asked`, `rebuild`), waits at most 250 ms for an image, and not at all while none come. The game goes on, with frames that are not shown.
- Getting the picture back: after 1 s a new swapchain that shows each frame at once until the game ends (it may tear; only when the window is in front), the old one left alone; from the second time on the window is also minimised and brought back. A driver call of more than 1.5 s: the same with the window, every 4 s, five times (`driver_look`, the window's thread). Five tries 1 s apart, five 10 s apart, then only when the window comes to the front or leaves it. The game can be quit even if the driver never comes back.
- The one hang that still stops the game is in vkQueuePresentKHR itself: it holds the queue. The window going away is what ends it (tested; 1.7 s).
- Tests: `build/deaddisp.sh RUN FLIP,SECONDS,WHAT WAIT [KZ_FIFO=1]`; WHAT is a sum: 1 no refresh, 2 no images, 4 the second swapchain hangs until the window went away, 8 for ever, 16 as 4 when showing. 2, 6, 10, 16 and 6 with KZ_FIFO=1 (frames wait for the refresh, as on his driver): the game goes on, the picture comes back as soon as the display does. `winmode.sh` 0, 1, 2; the Vulkan checking layer finds nothing; Evacuation Orders 2, 720p UNCAPPED, old 407.0 and 405.3, new 410.8 and 407.4 fps.
- **Not reproduced with a real driver hang, so not proven for his PC.** Backups: play/ `play_before_display`, sources `src_before_display`.

## SATURATION on DISPLAY (29 December 2026, installed in play/, released in 1.0.7)
- PC_SETTINGS.md, "SATURATION". Measured on the screen's own pictures: colours x 0.00, 0.50, 1.50 and 2.00 at 0, 50, 150 and 200 %, brightness the same within 0.0002 (HDR: 0.505, 1.501, 2.004); 21:9, HDR with and without the FPS counter, 3D side by side; keys, mouse, saved; all 20 languages. Evacuation Orders 2, 720p UNCAPPED: old 411, new 407 and 408, at 150 % 416 fps.
- **Open, seen twice in about 30 runs with the checking layer**: at the first pause of a level, "expects VkImage .. SHADER_READ_ONLY_OPTIMAL, current layout is COLOR_ATTACHMENT_OPTIMAL", once. The first time was with HDR, where SATURATION adds no command of its own, so it is not from this change; the build before did not show it in 9 runs, so that is not proven. Nothing wrong was seen in the picture. `KZ_IMAGE_LOG=1` says which image a number is; `build/pauseloop.sh RUN EXE`.
- Backups: play/ `play_before_saturation`, sources `src_before_saturation`.

**K3XPC 1.0.7 is public since 29 December 2026** (commit 05bf397): CHEATS, dead zones, SATURATION, issue 24 (driver hangs) and issue 30 (low memory). Checked with the shipped package: a new install, 1.0.6 updated to 1.0.7 (the game is built again, both to the end), Evacuation Orders 2 played with infinite ammo and saturation 150 %, and the launcher of 1.0.6 updating itself from the public release.

## Issue 35: black on an Intel Arc 140V (29 December 2026, installed in play/, released in 1.0.8)
- Our bug, 1.0.6 and 1.0.7: since issue 24 an image of the display is asked for with a fence. On that PC no fence ever comes, not even for the first image of a new swapchain, which must be free: 1.0.6 makes one swapchain after the other at 1 fps, 1.0.7 goes on without a picture. Up to 1.0.5, and in K2XPC, which works there, a semaphore is used.
- Now Intel's driver gets the semaphore again (`by_semaphore`, vk.cpp), and so does any driver whose very first fence is not there after 0.5 s. NVIDIA and AMD keep the fence (issue 24). On Intel a display that dies while playing would again end the game after 10 s, as up to 1.0.5.
- **Not tried on a real Intel GPU**, there is none here. Imitated: `KZ_FENCE_NEVER=1` (no fence comes; the build before shows nothing at all, `KZ_DISPLAY_DEAD=1,600,2`), `KZ_ACQUIRE_BY=semaphore` (as Intel): picture, window changes, UNCAPPED, HDR.
- Found on the way, in 1.0.7 too: while a new swapchain was made the recorder could take an image of the old one, which was then shown from the new one (`making`). `KZ_SWAP_SLOW=-40` shows the fault, `40` that it is gone.
- Frames, old against new: Evacuation Orders 2 UNCAPPED 408.0 and 408.2 against 406.3 and 411.4 (with the semaphore 411.5; 1.0.6: 410.6), Scrapyard 2 299.0 against 299.2, 4K with 120: 119.9 each.
- The rare message of the checking layer at the first pause ("SATURATION", above) came a third time, in one of these runs.
- Backups: play/ `play_before_issue35`, vk.cpp `src_before_issue35`.

**K3XPC 1.0.8 Hotfix is public since 29 December 2026** (commit 5addb7e): issue 35. Checked with the shipped package: a new install, 1.0.7 updated to 1.0.8 (the game is built again, both to the end), Evacuation Orders 2 with the fence and with the semaphore, and the launcher of 1.0.7 updating itself from the public release.

## The SPU recompiler without Python (29 December 2026, released in 1.0.9, not in play/)
- A player's Defender took the zip of 1.0.7 for `Script/Sabsik.EN.A!ml` and `Script/Wacatac.H!ml` (issue 2). The package held nine Python scripts of ours and Python itself. Now the SPU recompiler is C++ in `ppurecomp.exe` (`--spu`; SPU.md, "Two forms"), and the package has no script and no Python: 64 instead of 75 MB, unpacked 164 instead of 185.
- **That the scripts were the cause is not proven**; 1.0.7, 1.0.8 and this one all scan clean here (definitions 1.469.20.0).
- What it writes is the same, byte for byte: Killzone 3 and Killzone 2 1.00 and 1.29 with 27 sets of options, with the package's own exe too, and from a folder with Japanese letters. `k3xpc_game.dll` built by 1.0.8 and by the new package: the same, apart from the times in it. `tests/spurecomp/same.sh` compares the two at any time.
- An update takes the scripts and Python's files away by name (`old_scripts`, updater.cpp). Tried on a finished 1.0.8: 52 files gone, two files of the player's own in those folders kept, the game built again. The launcher of 1.0.8 updating itself to the public 1.0.9: done the same night, 44 files gone (nothing had been built in it, so no Python cache files), then "1.0.9 is the newest version".
- A new install, the same in a folder with Japanese and accented letters, and 1.0.8 updated: all three build the game to the end; the new install starts to the main menu.
- The next update builds the game again on every PC once, as every new `ppurecomp.exe` does (issue 36).
- `build/package/K3XPC-1.0.9.zip` (sha256 6f6ceb77..) and `K3XPC-source-1.0.9.zip` were made the same night: scanned, a new install built and started to the main menu. VirusTotal: 1 of 65 (Bkav Pro, `W32.Malware.754B2B97`), Microsoft finds nothing; 1.0.1, which had the scripts, was 1 of 66 with Bkav alone too, so this proves nothing about the Defender alarms.

**K3XPC 1.0.9 is public since 29 December 2026** (commit 3cd55ff): no Python and no scripts in the package. The game is the one of 1.0.8.

## Issue 36: the game built again after every update (29 December 2026, fixed in the packaging, released in 1.1.0)
- True, and our fault. The launcher's stamp covers every byte in `sdk/` and `tools/`, and `ppurecomp.exe` has carried the version number in its details since 1.0.0. The updates to 1.0.2, 1.0.3, 1.0.5 and 1.0.8 changed nothing else there; 1.0.1, 1.0.4, 1.0.6 and 1.0.7 changed hooks, so they had to build. In 1.0.9 the recompiler is new, though what it makes is the same.
- Now `make_package.sh` keeps the file that was shipped, in `build/package/recompiler`, under the hash of its code, and takes a new one only when that code or its options change (LAUNCHER.md, "Package"). The one kept now is 1.0.9's. `make_zip.py` says after each zip whether the version before leads to a new build, and because of which files.
- Tried with a pretended 1.0.10 that differs in the version number alone, over an installed public 1.0.9: PLAY at once, the same module and stamp, the game starts to the main menu. With one line more in `hooks.txt` the launcher asks to build.
- Who is on 1.0.8 or older still builds once.

**K3XPC 1.1.0 is public since 29 December 2026** (commit 2ee0570; the user chose the number, there is no 1.0.10): issue 36, nothing else. Checked with the shipped package: a new install, and a finished 1.0.9 updating itself from the public release: 2 of 284 files new, module and stamp the same, nothing built, the game starts to the main menu.

## DESKTOP SHORTCUT instead of K3XPC Skip Launcher.exe (29 December 2026, RELEASED as 1.1.1 the same day, not in play/)
- As in K2XPC the same night, at the user's wish: LAUNCHER.md, "DESKTOP SHORTCUT". In K2XPC the second program was flagged by 4 of 69 scanners and the package without it by none of 64. For K3XPC the zip of 1.0.9 was 1 of 65 (Bkav Pro); which file in it was not found out. **The new zip is 0 of 65** (scanned by the user on 29 December 2026, Bkav Pro "Undetected"). A release zip is another file (its version number), so it needs a scan of its own.
- The list of the launcher has ten entries now; from ten on its lines stand a little closer.
- Tested with `build/package/K3XPC-1.1.0-shortcut.zip` (sha256 9356f6e1..; says 1.1.0 inside): a new install; the public 1.1.0 updated by it (PLAY at once, nothing built); the button writes the shortcut (into a test folder, not the real desktop), it starts the game without the launcher up to the main menu; with the game module missing it opens the launcher; an old Skip Launcher still works. Defender finds nothing.
- Sources before it: `build/snapshots/src_before_shortcut` (with runtime/skip).
- **K3XPC 1.1.1**, titled "FALSE FLAG GONE" at the user's wish: commit 0342251, zip sha256 f44e44e4.. (only K3XPC.exe differs from the scanned zip, by its version number; the user scanned the release zip itself on VirusTotal right after it went out: 0 of 66, linked in the release notes). New install to the main menu by the shortcut and by --play, FATAL 0; the public 1.1.0 updated itself.
- `build/pkgplay.sh` starts K3XPC.exe with Start-Process now: with an output of its own the program logs there and not into userdata/k3xpc.log, and the check then reads the log of the run before.

## Steam Deck (30 December 2026, released in 1.2.0)
- A native Linux program as one file, `K3XPC-x86_64.AppImage`, asked for by the user: 60 fps at original settings at 1280x800 within 15 W. Everything about it: STEAMDECK.md. At the checkpoint 59.4 to 60.0 fps with a cap of 60 (hot and cool Deck); of 20 further sections of the campaign 15 at 59.5 fps or more while running and shooting, four at 58.2 to 59.4, one (the opening of Icy Incursion) at 54.5.
- Shared sources changed for it, all behind a check of the system or of the driver: `gpu/shader_fp.cpp` (`vk.real_half`), `gpu/surface.cpp` and `gpu/depth_test.cpp` (`vk.depth_direct`), `gpu/post_kz3*` (`vk.cuts`; the integer shader is the same SPIR-V as before), `port_settings.cpp` (first start on a Deck), `input.cpp` and `kz3_prompts.cpp` (the Deck's button names), and the
  places where Windows is asked for something. `runtime/include/kz`, the recompilers and the Windows sdk are untouched: hash 5cb8fb8a3abe9869, nobody builds again.
- `rsxreplay` fell over on its way out in about one run of twenty (old and new alike, after its last line): it ends as the game does now, without taking objects down under running threads.
- Windows before and after, by turns, three runs each (checkpoint, no limit): 313.6 -> 314.4 fps. rsx_tests 611, 13 post effect captures as before, three recordings the same byte for byte.
- `tools/package/make_source.py` takes the `linux` folder along now. The tested AppImage: `build/release/steamdeck/K3XPC-x86_64.AppImage`, sha256 871e7565.., says 1.1.1; it is also in `~/K3XPC` on the user's Deck with the game code built. A release needs a new one with its own version number.

## Issues 43 and 44 (30 December 2026, installed in play/ and on the user's Deck, released in 1.2.0)
- **43, the view jumped after a pause**: our bug. No tick runs while the game is paused, so the first one afterwards got all that the mouse had moved in the menu (600 counts: 30 degrees). `kz3_mouse_for_view()` (kz3_input.cpp): the counters of the view only go on while the game has the controller (`mouse_event`, kbm.cpp); the menus' pointer has its own. Test: `build/issue43.sh RUN` (16.0 degrees before and after two pauses).
- **44, the VC21 Boltgun hurt whoever fired it** (seen by the user too): our bug, from 60 fps on, any controls. A flying bolt (class Spear) leaves its shooter out of its line test for 0.133 s, counted by its own steps of 0.067 s. The physics run before every game step at 30 fps, but in pairs from 60 fps on, and a bolt's second step can come before it has moved at all: the time was over and it hit the shooter's head, 37.5 health. Now the time cannot run out before the bolt has moved (`kz3_physics.cpp`; no new hook for the recompiler, so nobody builds again). Test: `AT="290.1 -69 12.98" build/boltcase.sh RUN SHOTS [KZ_FPS=..] [KZ_BOLT=0]`: 24 shots each at 60 and 120 fps: 0 hits; with KZ_BOLT=0 5 of 24. A blast close by still hurts. Rockets have no such time.
- **REMOVE 3D FILMS on Linux** was in the launcher already (no line is shown when there are none, as on the user's Deck). Tested there on a copy of hard links with 65 made-up films: NO keeps all, YES removes exactly those. Its page says "Linux and Steam Deck" now.
- AppImage now: `build/release/steamdeck/K3XPC-x86_64.AppImage`, sha256 7af1cc2d.., says 1.1.1. Before: build/snapshots/play_before_issue43_44, src_before_issue43.

**K3XPC 1.2.0 is public since 30 December 2026** (commit d41a9af), titled "STEAM DECK NOW SUPPORTED" at the user's wish: the first release with `K3XPC-x86_64.AppImage`, and issues 43 and 44. Zip sha256 dadd9013.., AppImage c73f8337.. (also on the user's Deck), source zip 1fd39565... Checked with the shipped files: a new install on Windows and one on the Deck (9 min 15 s) built and started, a finished 1.1.1 updated without building again. The page links PyKG for Linux and PS3Decrypter-SteamOSv2, both given by the user, neither tried here. Files, notes and page: build/release/1.2.0.

**The zip of 1.2.0 was packed again the same day.** Defender took the public one (dadd9013..) away as `Trojan:Script/Wacatac.C!ml` when a browser finished it, some 70 minutes after it went public; a scan before the release had found nothing. Measured with the check browsers run (IAttachmentExecute): every program in it passes alone, the unpacked package is clean, AppImage, source zip and 1.1.1's zip pass, and the same 284 files, byte for byte, packed with level 6 pass too: the verdict is on that one file. The public zip is 0fa63abe.. now (make_zip.py packs with level 6), it passes when downloaded again, and 1.1.1 updates itself from it. The same happened to K2XPC 1.1.8. It can happen again: check a fresh download some hours after every release.

## Issue 46: water and glass flicker on an Intel Arc 140V (30 December 2026, installed in play/, released in 1.2.1)
- A real fault of ours, found with synchronization validation and `VK_LAYER_SYNCVAL_SHADER_ACCESSES_HEURISTIC=1`; **whether it is what that player sees is not proven**, there is no Intel GPU here. Water, glass and soft particles read the scene's depth while it is attached; every such pass stored the depth again at its end, and nothing made the next one wait for that. Taken by every driver with D24S8 (NVIDIA; Intel Arc by a player's log) and by Mesa on AMD, not by AMD's own driver, which reads copies.
- Now a pass that only reads the depth does not store it (`vk.store_none`, VK_KHR/EXT_load_store_op_none; the stencil is stored as before), and a barrier stands before each such pass (`image_use`). Six recordings: up to 10 errors reported each -> 0, pictures byte for byte the same; rsx_tests 611; speed at 2160 lines by turns the same.
- `KZ_DEPTH_WAIT=0`: as it was; `2`: only the barrier. `KZ_DEPTH_DIRECT=0` (in 1.2.0 too) reads copies: the test for that player.
- On the user's Deck too since the build with SCALE AIM WITH ZOOM. Before: build/snapshots/src_before_issue46, play_before_issue46.

## SCALE AIM WITH ZOOM (30 December 2026, installed in play/ and on the user's Deck, released in 1.2.1)
- Asked for by the user (K3XPC's issue 42, K2XPC's 170): a switch on MOUSE AND KEYBOARD, OFF on a first start, that slows the mouse as much as the sights enlarge. AIM SENSITIVITY keeps a number of its own for each (40 % without, 100 % with it). How and what was measured: INPUT_KZ3.md.
- 20 languages; the page seen in English, German and Dutch. Only the runtime changed, nobody has to build the game code again. Before: build/snapshots/src_before_ads, play_before_ads.
- Deck: measured there as well (16:10). Checkpoint, cap 60, 1.2.0 and this one by turns, three runs each: 59.6 59.8 57.9 against 59.9 59.1 58.3 fps. AppImage `build/release/steamdeck/`, sha256 d35a3043.., still says 1.2.0.

**K3XPC 1.2.1 is PUBLIC since 30 December 2026** (commit 38073a5): SCALE AIM WITH ZOOM and issue 46. Files, notes and page: build/release/1.2.1. Of the package's 284 files only K3XPC.exe differs from 1.2.0. Checked: a new install, 1.2.1 over a finished 1.2.0 (starts without building), both of these on the Deck too (new build 9 min; the 1.2.1 AppImage is on the user's Deck), the browsers' download check on all three files. After publishing: UPDATE from the public 1.2.0 gives exactly 1.2.1 on Windows (9 s) and on the Deck (its first real update), and the three public files pass the browsers' download check. Still to do: that check again some hours later.

## Issues 50 and 41, aiming with the zoom always on (30 December 2026, installed in play/ and on the user's Deck, released in 1.2.2)
- Issue 50, our bug: with CUSTOM CONTROLS a repair held on the left d-pad stopped, because the box leaves the list of usable things as soon as the work begins and the button then counted as let go. What a press was given now stays until the button is released (`given`, pad_share.h). Checks in tests/pad (872 wrong without the fix), and a real broken ammo box repaired in one go in BOTZONE as Engineer.
- Issue 41: two cheats, NO REVIVES and NO AMMO BOXES (PC_SETTINGS.md). The zoom: INPUT_KZ3.md.
- Only the runtime changed, nobody has to build the game code again (seen on the Deck too). Switching the two cheats off in the middle of a level works (`build/cheatsoff.sh`). Not tried: a broken turret, a real controller. Before: build/snapshots/src_before_zoom_always, play_before_zoom_always.

## Issue 46 again: water and glass gone for a third of the time on an Intel Arc 140V (30 December 2026)
- 1.2.1's fix (depth passes, above) was a real fault but not this one: the player still saw it. Their three films (YouTube, linked in the issue), measured picture by picture: a puddle is gone for 9 of every 26 pictures, the glass of rifle magazines for 12 of 36, always as a whole and regular as a clock. A third of the time, about once a second: the upload ring of 192 MB, which a frame uses 2.7 to 3.7 MB of.
- Cause: every draw's constants lay in that ring. Opaque materials have at most 1,072 bytes of fragment constants, the lit see-through ones (water, glass, sights, screens) 1,280 to 2,448. Intel's Windows driver (101.9261) seems to hand small blocks to the program itself and to fetch the rest, and the fetch gives zeros behind the first 128 MB of a buffer. What we did is allowed; the driver's side is INFERRED, there is no Intel GPU here.
- Shown here on an RTX 3080 by writing those zeros ourselves (everything from byte 1,088 on, only behind 128 MB): in four recordings exactly the sight's glass and a vehicle's screen vanish and nothing else changes, and in play they are gone for 24 of 73 frames, the player's 24 of 72.
- Fix: the constants have a ring of their own, 32 MB (`const_alloc`, `cring` in vk.cpp), so no offset comes near 128 MB. Indices stay in the big ring: opaque things use them there and never flickered. All cards take the same way.
- Checked: four recordings, 92 surfaces byte for byte as before; validation 0 errors; rsx_tests 611. Speed by turns, checkpoint, three runs each: 341.0 -> 339.2 fps (the runs of one build differ by as much). On the Deck only started, not measured. Installed in play/ and on the user's Deck, released in 1.2.2. Before: build/snapshots/src_before_issue46b, play_before_issue46b. K2XPC's renderer has the same ring (not looked into, not changed).

## Pull request 56, issue 57: no start on a plain Wayland desktop (30 December 2026, merged on GitHub as c80acac, in our source, released in 1.2.2)
- By Cainam-git: Wayland leaves the surface's size open (currentExtent FFFFFFFF), swap_create passed that on and RADV refused it. Now the window's own size in pixels. Windows and X11 always say a size.
- Our tests had only gamescope and X11. `build/linux/deck/kwin.sh` runs the unpacked AppImage in a hidden KWin (virtual screen, SC= scaling): the crash was there with our build and gone with the patch, borderless and in a window at 150 %. Not tried: HDR, resizing in play. Credit the author in the release notes. The builds in play/ and on the user's Deck are from before.

**K3XPC 1.2.2 is PUBLIC since 30 December 2026** (commit def054f): issues 46 (second fix), 50, 41 and 57 (pull request 56 by Cainam-git, credited in the notes), aiming always with the zoom. Files, notes and page: build/release/1.2.2. Of the package's 284 files only K3XPC.exe differs from 1.2.1. Checked: new installs on Windows and the Deck (built, main menu or opening), 1.2.2 over a finished 1.2.1 on both (nothing built), the final AppImage on a hidden KWin Wayland desktop, the browsers' download check before and after, UPDATE from the public 1.2.1 on both. On the user's Deck and in play/. Still to do: the download check again some hours later.

## 30 December 2026, evening: the mouse in the exoskeleton
K2XPC's issue 177 for Killzone 3: the view, cockpit and guns follow the mouse at once instead of trailing by up to 25 degrees and losing part of a flick; new slider VEHICLE VERTICAL (70 %). Released in 1.2.3; the user played it: works great. Details: `INPUT_KZ3.md`.

**K3XPC 1.2.3 is PUBLIC since 30 December 2026** (commit e4741cb): the mouse in the exoskeleton, VEHICLE VERTICAL; 3941701 credited in the notes. Files, notes and page: build/release/1.2.3. Of the package's 284 files only K3XPC.exe differs from 1.2.2. Checked: new installs on Windows and the Deck, 1.2.3 over a finished 1.2.2 on both (nothing built), the browsers' download check before and after, the launcher's update from the public 1.2.2 on both. On the user's Deck and in play/.

## Issue 60: data_ps3.psarc in pieces (30 December 2026, released in 1.2.4)
A player's copy had data_ps3.psarc.66600 to .66609: PS3 tools split it for FAT32. Not our bug (their update 1.14 was missing too), but the launcher only said the file is missing. Now both launchers find the pieces (`split_find`: numbers, sizes, the archive's own table against the sum), say exactly what is wrong when some are missing or cut off, and else offer JOIN GAME FILES (`split_join`): a new data_ps3.psarc beside them, under another name until it is whole, with progress and CANCEL. The pieces are never changed; a note says when they can be deleted. Tested on Windows and the Deck with ten pieces of 1 GB: byte for byte the original; cancel, a killed join, a missing first, middle and last piece, a short piece. Not tested: a FAT32 drive, a full drive. `build/splitinst.py` makes the test copy.

**K3XPC 1.2.4 is PUBLIC since 30 December 2026** (commit b81ee5c): JOIN GAME FILES, issue 60. Files, notes and page: build/release/1.2.4. Only K3XPC.exe and the data folder's note differ from 1.2.3. Before the release the browsers' check took the first zip away (`Trojan:Script/Wacatac.B!ml`, FastPath: the cloud's verdict), while every program in it, the unpacked package, the source zip, the AppImage and 1.2.3's zip passed. At the user's word the same 284 files were packed once more (level 9 now, sha256 c04e28fc..), which passes, also downloaded from GitHub. Checked: new installs and 1.2.4 over 1.2.3 on Windows and the Deck (nothing built), UPDATE from the public 1.2.3 on both. In play/ and on the user's Deck.

**Issue 62, "False flag is Back! 1.2.4" (30 December 2026): not reproduced.** The report names no program and no alarm. The public zip (c04e28fc..) passes with the definitions of that evening (1.469.49): checked as a browser does, with GitHub's address too, saved as a download manager does, unpacked by Explorer, its programs started; VirusTotal shows 0. Details of what the alarm depends on: LAUNCHER.md, "False virus alarms". Proposed, not built: the compiler (58 of 64 MB) out of the zip, fetched once by the launcher. Never let a browser download the blocked test file: Internet Download Manager catches it and Defender's pop-ups look like alarms about the release.

**Issue 61: the update beside the chosen game folder (30 December 2026, installed in play/ and on the user's Deck, NOT released).** True: CHOOSE FOLDER looked only inside the picked folder, so whoever picked the game's own folder (or PS3_GAME, a USRDIR, the update's folder) had to put the update into it. Now `whole`, `beside` and `find_beside` (launcher_data.inc, both launchers) look two folders deep beside it too, for the update, the added data, the map packs and the game; what is inside comes first, and when game and update are both inside nothing changes. K3XPC's own data folder is searched as before. Tested: `build/foldertest.py EXE_FOLDER` (eleven choices, old and new), other PS3 games beside it (left alone), a new install with only the game folder chosen built and started to the main menu, five choices on the Deck. Draft notes: build/release/next/notes.md.

**Issue 69, "mouse response still feels a little off" (31 December 2026): closed for us, no change.** The turning is exact and 120 fps held shows the mouse after 6.8 ms. Reading it later UNCAPPED and below the limit was begun and taken out again the same day at the user's word, unfinished; the sources are as before. Do not start it again unasked.

## The speed work after K2XPC's issue 184 (1 January 2027, NOT released)
At 720p 0 to 14 % more frames a second, most in Icy Incursion, Pyrrhus Evac and the fights of Evacuation Orders; at 4K 3 to 5 %, 1 % low 9 to 26 %. A shorter way to the graphics card, water two columns at a time, the Deck's probe search on Windows, geometry on two threads. The picture is the same. Details, switches, what was dropped: `SPEED.md`. Every player's game code is built once more after the update. Credit: Ash01Live. Steam Deck the same day: 2 to 7 % more (Evacuation Orders 4 from 49 to 53). The first build made long frames there where a level begins (pieces of 512 draws); a piece is now limited by time. Installed in play/ and on the user's Deck (before: build/snapshots/play_before_184, deck_before_184).

## Issues 71, 67, 70, 66, 65 and 76 (1 January 2027, NOT released)
- **71, more damage than on the PS3: our bug.** The engine makes the campaign harder or easier by itself from how long a part took. Its clock only ran while the controller was used, so with mouse and keyboard a player looked far faster than they were and got the hardest setting. Now mouse, keys and gyro count as playing (`HOOK(004DC190)`, kz3_input.cpp). Not a matter of the frame rate. Test: `tools/kz3/difficulty.py`, `build/dmg.sh`, `KZ_DIFFICULTY_LOG=1`.
- **67, split screen left part of the screen empty** in every shape but 16:9 and its HUD was off: the two views now fill the screen in all shapes (kz3_aspect.cpp `HOOK(00811938)`, state.cpp). `KZ_SPLIT_OLD=1` is the old way. Not looked at: valves and jetpacks in split screen.
- **70, freezing on an RX 7900 XT: real, and the driver's.** It stops giving pictures back and then hangs in its own calls; the recovery of 1.0.7 was already at work in the log (about 3 s each). Now a hanging call is given 0.7 s instead of 1.5 right after such a failure and looked at four times a second. Tested with faked faults only (`build/deaddisp.sh`). Why that driver stops is not known. INVERT MOUSE X and Y were asked for with it.
- **66 gyro aiming** (INPUT_KZ3.md), **65 soft shadows** for sun and lamps (RENDERER.md), **76 HDR in AUTO**: white uniforms at five times white; now at most twice (HDR.md). K2XPC has the same rule of five times.
- 280 pictures of the recordings are the same to the byte with the new options off.
- No speed lost against the morning's build, by turns: PC 720p Evacuation Orders 4 243 to 241 fps, Pyrrhus 1 341 to 343; 2160p 220 to 220, Icy Incursion 1 194 to 193; Deck 49.2 to 49.2, 52.2 to 53.0, 60.7 to 61.2.
- HDR looked at in the prologue with white 200: the uniforms' brightest 1000 nits before, 402 now. SHADOW QUALITY switched in play. Installed in play/ (`build/snapshots/play_before_201`) and on the user's Deck the same day (`deck_before_201`); there the installed build against the morning's: 53.4 and 54.0 fps.

## Pull request 63, TRIGGER THRESHOLD (1 January 2027, merged on GitHub and into our source, NOT released; in play/ and on the user's Deck)
By rckrz6. The game takes L2 and R2 as pressed from 150 of 255 (59 %); now from the chosen 8 to 60 %, 15 % at first, 60 % as the original. Tested with a scripted trigger (`tl/N tr/N` in KZ_PAD_LIVE, `build/trig.sh`, `KZ_TRIGGER_LOG=1`; `KZ_TRIGGER_OLD=1` leaves the game's 150): at 15 % pressed from 39, let go at 28; at 60 % 153 and 140; the game's own 151. Page looked at in English, Spanish and Russian, both sliders dragged (`build/dragtrig.sh`), saved and read back. Linux builds. On the Deck the same 39 and 28, 52 to 54 fps in Evacuation Orders 4 as before. Not tried: a real controller here. Builds before: `play_before_pr63`, `deck_before_pr63`. Sources before: `build/snapshots/src_before_pr63`.

## Pull request 68, online play (1 January 2027, merged on GitHub (c621dfa) and into our source, installed in play/ and on the user's Deck the same day, NOT released)
By tin0-lin0 and Palamartchuk, the same way as in K2XPC: MULTIPLAYER over a server that fans run (kz3.kxpc.online, first in `online/server.txt`), ONLINE in the launcher, off until somebody joins a server. Details: `ONLINE.md`. No new hook: no game code is built again because of it.
- Ours on top of it: at most 100 friends are handed to the game, the console's limit, those who are on first (kz3_people.cpp); the tunnel sends under its lock, as K2XPC does (tunnel.cpp); INVITATION, PRESS INVITES and NO NEW INVITATION in 20 languages (port_text.cpp, INVITES in the words of the game's own menu); INVITES without an invitation no longer shows an empty box (trophies.cpp).
- Checked: `tests/online/run.sh` 7951 checks, text 328 cases, Windows and Linux builds; with online off MULTIPLAYER says and logs what it did before; 720p by turns against the same source without it: 5-1 260 and 267, 2-4 240 and 241 fps. The launcher found the public server; nobody was signed in.
- **Not tried by us: a match**, an account, the Deck with it, invitations. Voice is silent; it is to come as a pull request of its own.
- Builds made in another folder are slower: the runtime's profile knows 292 of its 753 functions by the folder's path. Compare speed only between builds of the same folder, or with a control built in another one too.
- The user also has a launcher install on this PC since the same day: `K3XPC/` (game files as hard links, a copy of the save), as `play/` has no launcher and so no ONLINE.

## K3XPC 1.3.0 (1 January 2027)
Everything since 1.2.4: issue 61, the speed work, issues 71, 67, 70, 66, 65 and 76, pull requests 63 and 68. Players build the game code once more.
- Windows and Linux built twice from nothing with few threads: the same but for the link date. `linux/tree.sh` keeps the translator that was made first from the same code, as the Windows package does: a build number in it changed from one build to the next, and the launcher would have built the game again.
- Not tried before the release: a match online with this build, gyro and triggers with real controllers, the AMD recovery on an affected card.
