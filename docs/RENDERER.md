# Vulkan renderer

Executes the engine's RSX command stream. `runtime/src/gcm.cpp` reads the queue and hands every method to `rsx_main.cpp`, which
passes it to the chosen back end. Everything else is in `runtime/src/gpu/`.

| File | Job |
|---|---|
| state | registers, draws, clears, reports, conditional rendering, flips. Runs on the queue thread ("front end") |
| transfer | NV0039, NV3062, NV309E, NV308A, NV3089: copies, blits, inline data |
| surface, texture | guest memory as images, in both directions |
| watch | page protection that shows who holds the newest copy of guest memory |
| shader_fp, shader_vp, spirv.h | RSX microcode to SPIR-V. No Vulkan, no guest memory |
| pipeline | programs, pipelines and their disk cache, samplers, texture sets |
| vk | device, memory, batches, recorder thread, swapchain, window |
| glsl/ | helper shaders for clears and surface conversion, compiled at build time |

Needs Vulkan 1.1, BC textures, independent blending and storage buffers of 320 MB. VK_EXT_extended_dynamic_state is used when
present; without it the same state goes into the pipeline key (tested with `KZ_NO_EDS=1`).

## Switches
| Variable | Effect |
|---|---|
| KZ_GPU=null | no renderer; pixel counts are then made up |
| KZ_HEIGHT=360 to 4320 | lines of the picture for this run, 16:9 unless KZ_ASPECT says otherwise (PC_SETTINGS.md, "Aspect ratio"); otherwise `userdata/port_settings.txt` |
| KZ_TIMELINE=flip | records what the queue waited for, GPU batches and SPU jobs for 6 frames (`KZ_TIMELINE_FRAMES`) |
| KZ_ACQUIRE_EARLY=0, KZ_INDEX16=0, KZ_SMALL_TEX=0 | the older ways of 21 December 2026 (see "Speed") |
| KZ_SWAP_IMAGES=n | images of the window (5; 3 where the driver only offers a queue in which each waits its turn) |
| KZ_WARM=n, KZ_WARM_LOG=1, KZ_WARM_TIMES=n | how much of a 120th of a second the card is kept at work on loading screens, per cent (30; 0: not, and never on graphics built into the processor); the log of it; tests: a card n times slower |
| KZ_KNOWN_PIPELINES=file | the list of pipelines beside the player's own (`pipelines_known.bin` next to the program) |
| KZ_PIPE_LOG=1, KZ_SPV_SALT=text, KZ_PIPE_FAST=1 | what each pipeline met in play cost; modules the driver cannot know from before; pipelines without the driver's optimisation |
| KZ_TIMELINE=slow, KZ_TIMELINE_SLOW=ms | everything KZ_TIMELINE records, kept in a ring and written only for frames of play longer than that (two flips before it too); steps of the renderer over 1.5 ms are named ("slow step"). `build/slowview.py LOG FRAME` reads it |
| KZ_VALIDATE=1 | Vulkan validation with synchronisation checks |
| KZ_FULLSCREEN=1 | start on the whole monitor; F11 or Alt+Enter switches |
| KZ_BUGS=dir | F9 writes a picture and a two-frame capture there, every colour surface as the card has it (`_EA_WxH_xSAMPLES.bmp`), and reads all textures back from the card and compares them with the game's memory ("texture check" in the log, what differs in `_textures.bin`). However the game is started, it is `userdata/bug_reports` when nothing else is set (since 23 December 2026) |
| KZ_BUG_FILE=path | with KZ_BUGS: creating that file acts as F9 (checked every 30 flips; the file is deleted). For scripted runs without a window to press keys in |
| KZ_WATCH_LOG=LO,HI | hex addresses: logs when the content of LO..HI changes (at the flip), and which host thread writes a page in it while the renderer has it write-protected (vertex mirror, textures). Found that SPURS workers rewrite Killzone 3's skinned vertex ring every frame |
| KZ_DRAW_LOG=FIRST,LAST | each draw in that range (numbered as `rsxreplay --until` counts them): programs, targets, depth test and function, polygon offset, viewport depth range, depth bounds, stencil, blend, colour mask, and what each texture unit reads; every clear with its targets |
| KZ_DRAW_LOG_FP=DIR | with KZ_DRAW_LOG: the fragment program of each logged draw as DIR/HASH.fp, for `tools/shaders/rsx_fp.py` (`disasm`) |
| KZ_FP_FOLD=0 | constants of fragment programs are left to the driver to round to half precision (before 18 December 2026; see below) |
| KZ_SPV_DUMP=DIR | every shader module that is made, as DIR/HASH.vert.spv and DIR/HASH.frag.spv (the last pipeline of a program wins; `tools/shaders/const_packs.py DIR` checks them) |
| KZ_FP_EVERY_OUTPUT=0 | an enabled colour target gets no output when the fragment program never writes its register (before 17 December 2026; see below) |
| KZ_CHORE_CHECK=1, KZ_SLOW_PIPELINES=ms | was memory changed before a put-off copy read it; a driver that takes so long for each pipeline a draw waits for |
| KZ_NO_WINDOW=1, KZ_FOCUS=1 | no window; or let the window take the focus |
| KZ_SHOT=n, KZ_SHOT_DIR=dir | write every nth frame as a BMP |
| KZ_CAPTURE=file, KZ_CAPTURE_FROM=flip, KZ_CAPTURE_FLIPS=n | record commands and the memory they read |
| KZ_OVERLAP=0 | the queue waits for the post effects at the end of every frame instead of beginning the next (see "Speed") |
| KZ_NO_EDS=1, KZ_D32=1, KZ_NO_CONDITIONAL=1 | behave like a card without dynamic state, D24, or conditional rendering |
| KZ_DEPTH_READ=0, KZ_CROP_LAZY=0 | a depth surface with one sample is converted to texels before a program reads it; a surface that is read while it is drawn to is copied anew after every draw (both as before 20 December 2026, see "Killzone 3 performance") |
| KZ_LAPS=n | the drawing thread's time in `draw()` by stage, with uploads, copies and conversions per frame, every n flips instead of 600 |

`rsxreplay FILE [--validate] [--shot PREFIX] [--surfaces] [--until DRAW] [--surface EA,PITCH,W,H] [--height LINES] [--loop N] [--fast] [--window]` replays a capture without
the engine; `tools/rsxdump.py` lists its methods, `tools/rsxdraws.py` its draws with their state, `tools/rsxstep.py` shows render targets after chosen draws. A capture holds game data: keep it out of source control.

## How a frame flows
1. The front end copies whatever a draw reads (vertices, indices, constants, textures) when it decodes the draw. The engine may then
   reuse that memory at once, so ordinary labels are answered without waiting for the GPU.
2. Commands collect in a batch. The recorder thread turns a batch into command buffers, submits and presents. At most two frames are ahead.
3. Labels and the reference counter that follow a pixel report, or a copy of a surface to the guest, are stored in order once that result
   exists. The queue goes on meanwhile.
4. Surfaces that PPU or SPU code has read twice are copied back by themselves before the next label. This is the path for SPU post effects (`KZ_POST_GPU=0`).
5. A light drawn only if its volume passed the depth test is decided by the GPU (VK_EXT_conditional_rendering).
6. Only these make the queue thread wait: a guest thread touches a surface whose copy is not under way; conditional rendering without
   that extension, or on a count spread over several passes; a texture that does not line up with the surface in its memory.

**Vertices** are read by the vertex shader from raw big-endian data. Static ones come from a mirror of video memory that is updated
page by page; changing ones from a ring. No vertex state is in the pipeline key except the attribute types.

**Surfaces** stay on the GPU. Their guest pages are made inaccessible, so a read or write by PPU or SPU code faults, the surface is
written back, and the thread goes on. Textures are write-protected; pages that change all the time are compared by hash instead.
The engine carves small surfaces out of the G-buffer's memory between passes. Where pitch and texel size agree, the shared part is copied
between the images, so both stay exact without the guest being involved; otherwise it goes through guest memory and waits.

**Shaders.** The plan in GRAPHICS.md section 3 was a cache of precompiled SPIR-V. Translation in C++ turned out to be cheap enough to run inside
the pipeline job, so the disk holds microcode, not SPIR-V: `gamedata/shaders/programs.bin` (which constants are patched, from
`tools/shaders/pack.py`) and `userdata/gpu/pipelines.bin` (every combination ever drawn, prepared in the background at start-up) next to the
driver's own cache. Keys are the microcode with patched constants zeroed. An unknown program puts all its constants in the buffer and is logged.
A draw whose pipeline is not ready makes the recorder wait; it is never skipped.

## Shaders ahead of time (27 December 2026, Killzone 3)
A driver needs some 20 ms for a pipeline it does not know. The lists (`pipelines.bin`, `pipelines_known.bin`) help only with what was drawn before, somewhere. Now (`gpu/foresee.cpp`, `gpu/pipeline.cpp`):
1. **Which programs**: the archive (`data_ps3.psarc`) holds each fragment program right behind the vertex program it is drawn with (SHO v8, `tools/shaders/sho.py`): 1,402 vertex and 3,882 fragment programs in 4,298 pairs. Read once in the background (5 to 9 s here), kept in `userdata/gpu/programs_ahead.bin` (belongs to the archive's size and date).
2. **Which state**: vertex formats, kinds of texture and targets follow from the names of a program's inputs and textures. What goes with which name is learnt at each start from the lists. A program without a like is guessed (some 150). Both with and without the pattern of a fade between levels of detail.
3. **Halves**: whole pipelines would be 78,000. So vertex and fragment halves are made (VK_EXT_graphics_pipeline_library; some 30,700) and put into the driver's cache only: all loaded they took 1.2 GB. `ahead_ready.bin` names those the cache file has; another driver or another build of the program goes through them again (36 to 44 s of the worker threads when the driver knows none, 4 s when it does).
4. **At a draw** whose pipeline is new: both halves from the cache (0.5 to 1.8 ms on average), joined (0.01 ms). The pipeline made as a whole follows in the background and takes its place. Nothing is ever left out. A half that is missing is made then, as long as a whole pipeline took before.

Cards or drivers without the extension, or without quick joining, work as before. Without any list there is nothing to learn from: the package has one without programs, filled in from the player's copy (LAUNCHER.md; `pipelines_known.bin` must not be published). `driver_cache.bin` grows from some 100 to 300 MB.
Tests: `KZ_HALVES=0` off, `KZ_HALVES=always` every pipeline is joined and stays so, `KZ_FORESEE=0` no archive, `KZ_LEARN_ONLY=1` the lists teach only and each pipeline is met for the first time, `KZ_PIPE_LOG=1` what each cost; `build/halves.sh`.

## Higher resolutions
Every surface is `res_num / res_den` times as large as the engine asked for (3/2, 2, 3), shadow maps included. Loads and flushes convert at the border to guest memory.
- Samples read as texels: the light programs address the two samples of a pixel as neighbouring texels at a fixed distance from WPOS. At another scale that distance means another pixel. Such
  units get `TK_SAMPLES`: the distance is taken from the fragment's own place, and the same choice is made among the texels that the target pixel covers (`Fp::samples`). All such reads found in the recordings are covered; others are logged.
- The slope part of the polygon offset is per pixel, so it grows with the scale.
- **Hair (Killzone 3, 27 December 2026)**: six fragment programs, all for characters' hair, draw soft edges without blending: they read a 4x4 pattern at a quarter of WPOS and leave pixels out by it (KIL). WPOS counts the console's pixels, so
  each dot was a block of up to 3x3 pixels at 2160p. `Fp::dots` (shader_fp.cpp) recognises that one read (a literal 0.25 on both axes, a 2D texture, a program with KIL; no other of the game's 3,882 fragment programs has it) and lets it count the
  target's own pixels. The share of pixels left out stays, the rest of the program keeps its WPOS, and at 720p exactly 0 is added. The 32x32 pattern of the fades between levels of detail (stipple) still counts the console's pixels. `KZ_HAIR_DOTS=0`: as before.
- Changing the resolution gives all surfaces back to the guest and starts over (`surfaces_reset`).

**MSAA (GRAPHICS > MSAA, 16 December 2026).** ORIGINAL: the console's two samples and its quincunx filter, unchanged. 2X: the same samples, their plain mean (sharper). 4X, 8X: the engine's two-sample surfaces get
four or eight samples (`ms_n`, `ms_of`). OFF: one of the two samples is shown; as fast as 2X, because the lights need both.
- Half of the samples stand for each of the engine's two (`half_of` in glsl/common.glsl; 4X {0 2} {1 3}, 8X {0 3 4 5} {1 2 6 7}). Where a surface has to become texels again, colours are averaged over a half,
  depth and normals (two fp16 in four bytes) take the sample nearest to the engine's (`rep`, `Surface::pick`).
- **Lights**: the engine's programs read both samples of a pixel and write one result to both. Into a target with more than two samples they run once for every two samples (sample shading at 1/2) and read exactly those two
  (`Fp::pair`, from gl_SampleMaskIn), so each sample gets the light of what it shows. Position and interpolated values are taken in the middle of the pixel, as the programs expect.
- Grading works on the two halves, then the picture is their mean (TK_BOX) instead of the filter. Pixel counts are divided by n / 2. Sample masks are widened (`raised_mask`).
- Pipelines: the key carries SAMPLES_RAISED / SAMPLES_MORE; `pipelines.bin` keeps the plain form only, and a change prepares the others in the background (`pipelines_for`, some 3,100).
- Checked: ORIGINAL 80 pictures of 20 recordings at 720p and 1440p identical to the reference; 4X and 8X without validation errors; against a supersampled picture (2160p with 8X, scaled to 720p) the mean error at
  edges is 20.4 ORIGINAL, 18.9 OFF, 14.9 2X, 14.8 4X, 14.6 8X of 255. `KZ_MSAA=0,1,2,4,8` overrides.

**Four-sample surfaces** are drawn as surfaces of twice the size with one sample. The engine draws half-resolution particles alternately as 320x180 with four samples and as 640x360, into the same texels; converting
between both cost 50 passes and up to 9 ms of GPU time per frame at 2160p. Shading runs per sample, with the mip level of a pixel. Recorded frames changed by at most 8 of 255.

**The user interrupt** waits like a label until pictures drawn before it have reached the guest: its handler starts the post effect jobs, which read them.

## Speed
- Images are recycled. The engine writes up to 500 light probes of 8x8 texels per frame at new addresses; creating images for them caused most frames above 20 ms.
- Batches are submitted by how busy the card is (100 to 512 draws, docs/SPEED.md; `KZ_PIECE=100`: always so many), also inside a pass, so that the GPU works while the rest of the frame is read. Up to 32 are in flight.
- Command packets are handed over whole (`backend_methods`); fragment programs copied to new addresses are found by their first instruction; texture units remember what they were set to as long as no page has changed hands.
- A surface whose first or last page is shared with a buffer the engine writes is not loaded again for that: the bytes of those pages are compared (`unchanged`).
- While it waits for jobs the queue thread stays awake for up to 6 ms if there are 12 or more logical processors.
- Everything that decides how draws come out is exchanged between the two parts (`swap_context`), conditional rendering decided by the GPU (`predicate`) included: without it the vignette went missing in single frames.
- **The end of a frame is set aside** (gcm.cpp and state.cpp, "the end of a frame, set aside"). The last wait of a frame is for the post-effect jobs; behind it stand one draw that blends their
  result over the picture, the HUD, the flip, and then the whole next frame (some 70,000 command words, already written). The queue copies the commands up to the flip, lets them change only the
  registers (a second register set keeps theirs), and goes on with the next frame; they run with their own registers as soon as the job has replaced its jump word. The wait is recognised by the return
  that follows the jump word; other jobs write what follows their word themselves, so there it holds leftovers of an earlier frame. What the game can see keeps its order: labels, reports, the user
  interrupt and the read position (GET) of the next frame stay behind a gate until the part set aside has run, so the engine cannot reuse memory it reads. The part set aside runs first when the next
  frame draws into main memory (the jobs read it; the copy for the next post effects comes there every frame), touches a surface or texture that part uses, writes guest memory by a transfer, or needs a
  pixel count. An immediate flip waits for it too, and F9 captures do not start inside it. Corinth Sands without a limit: 1440p 120.4 -> 126 to 128 fps, 2160p 95.6 -> 108.7, 720p 126.4 -> 130.7.
  Now the queue waits about 3.15 ms per frame (1440p) for the job at C4DC that writes the commands of the second drawing pass, and the GPU's own work is 4.2 ms at 1440p.
  **The light probes are not what it waits for** (measured 2026-12-15): wws05 Gfx.LightProbes is 166 jobs of 3.4 us per frame, 1.0 ms from first to last, spread over all six task
  workers with 0.7 us between jobs; in the last 0.5 ms before C4DC is done they take 0.4 worker-ms. The wait is a serial chain: wws02 Particles.UpdateJob, then wws23 Anim.Skinning,
  wws04 Physics.Raycast and wws01 Particles.VertexJob, with 1 to 2.5 of the six workers busy (`KZ_TASK_WORKERS` 6, 8 and 10 measured the same). At 2160p the GPU is busy 95 % of
  the frame (8.8 of 9.3 ms), so there the limit is the GPU's own work. The next gains are in the generated code of those jobs (wws23 f_054c0, wws04 f_0c9c8 and f_06c58, wws01
  f_050f8 lead the task workers' profile) and in the GPU's passes, not in the light probes.
- **Constants are rounded to half precision by the translator** (18 December 2026). A write to a half register is rounded as `unpackHalf2x16(packHalf2x16(v))`. Where both values of a pair were constants the driver worked that out when it compiled, and the compiler of AMD's driver 26.12.1 (RX 6700 XT) lost the first value of the pair: a backdrop's constant colour (0.366, 0.345, 0.304) was drawn as (0, 0.345, 0), flat green. Most constant pairs begin with 0 (1,743 of 2,176 fragment modules have one), which hid it; 74 modules had one that does not, white (1, 1) among them. Now `to_half` and `from_half` in shader_fp.cpp round constants (to the nearest, ties to even: all pictures stay the same on NVIDIA), also through an operand's sign and absolute value and an instruction's scale and saturation, and a value that is worked out from constants in another way is packed behind the uniform that is always 0 (`guard`), so that no driver can evaluate the pack beforehand. `const_packs.py` finds none left with a first value other than 0. 1,802 fragment modules changed, so the driver's cache is of no use: `kShaderTranslator` (game_build.h) is written to `gpu/translator.txt` and the launcher has the shaders prepared again when it differs (17 s on an RTX 3080).
- **Every enabled colour target is written** (17 December 2026). RSX writes a target's output register (R0/H0, R2/H4, R3/H6, R4/H8) whenever the target is enabled and its colour mask is on, also when the program never writes that register; such a register reads 0. The sky of the G-buffer pass writes targets 1 to 3 only, so target 0, the albedo, gets 0 there each frame, and alpha 0 is what the stencil pass after it (`KIL` where albedo alpha <= 0.004) uses to leave the sky out of the lights. Without it the albedo of the sky kept whatever stood there earlier, which the lights then lit: pale striped buildings in the sky (Cableway Rooftops). In 52 recordings only that sky program is concerned. Pipeline lists from before get the missing target when they are read. `rsxreplay --seed EA,FILE` puts raw bytes into guest memory first, to replay with a surface as the live game had it.
- **Samples are read from the multisampled image** (`TK_MS`, `TK_MSD`; `KZ_MS_READ=0`: from a converted copy, as before). The light programs read the two samples of a pixel as neighbouring texels; where the place decides alone which
  sample that is (`TK_SAMPLES`), the shader fetches it from the surface itself. Depth comes as the three bytes the programs expect, rounded as a texture unit would. While shaders read it the depth image stays in the layout
  DEPTH_READ_ONLY_STENCIL_ATTACHMENT (the lights write only the stencil), until a draw changes it. Programs that use the stencil byte, filter, or run at 720p still get the converted image. At 2160p the conversions took 1.2 ms.
- **Changes are tracked by channel** (`Surface::channels`): decals read the alpha of the surface whose colours they blend over; it was converted again for each of them (0.5 ms).
- **Surfaces that share memory** hand over their texels in one step and only the shared rectangle (`surface_prepare`, `KZ_STRAIGHT=0`: through the texel image).
- The post effects are in POST.md. With them on the GPU the end of a frame is not set aside any more: nothing waits for jobs there.
- **Depth and stencil apart**: a depth surface read as colours is converted to texels first. The lights change only its stencil, dozens of times a frame; the conversion is repeated for that only if the program uses the
  stencil byte (`FpInfo::tex_used`, found backwards from the outputs). `KZ_STENCIL_LAZY=0`: always. Otherwise only the changed rectangle is converted.
- **Uploads do not wait**: a texture that a batch in flight may read gets another image, so a batch begins without a barrier against earlier pixels.
- **The frame label comes early** (`early_label`): it only says that memory may be used again, and all of it has been copied by then. Pixel counts wait for themselves (`report_wait`, hook 4FAA0). At most one frame ahead of the GPU.
- Indices are read in one AVX2 pass (byte order, restart index, range) and written to the ring in another: 0.65 -> 0.29 ms per frame. `draw()` per frame at 1440p is printed every 600 flips.
- **The next window image is asked for right after a frame has been shown** (`early_acquire`, 21 December 2026; `KZ_ACQUIRE_EARLY=0` as before). The display frees an image 0.4 to 2.6 ms after it was
  asked for, and the GPU's batch with the picture's copy waited that long. +1.3 % frames in one run's alternations at 1440p. Only without a frame limit; the image is given back unused when the window changes.
- **16-bit indices go straight from the game's memory to the ring** in one pass over them for the range and one for the bytes (`KZ_INDEX16=0`: through the 32-bit list as before).
- **Textures of up to 1024 bytes are not write-protected** (`KZ_SMALL_TEX`): the light probes (8x8 texels, 60 to 330 new ones a frame) are compared at each use, which costs less than a protected page;
  they are converted at once, not as a chore of their own. Only a third of them repeat earlier contents, so sharing images by content is not worth it.
- **Images are taken back 64 at a time** (`reclaim`; 512 at once held the command thread up for half a millisecond every third frame).
- Fragment programs at a new address are compared with a mask, 32 bytes at a time, and found through a table of 4096 entries; samplers and image views have such short ways too.
- **What the window costs** (KZ_TIMELINE's "gpu gap": time between two batches on the GPU's own clock). Borderless pictures go through the Windows compositor: every second frame the GPU stands still for
  0.6 ms after the present. Behind another window, fullscreen too: the compositor draws all the time (`dwm`, 30 % of the GPU), and every gap between batches is 60 to 75 us instead of 22 (245 against 295 fps).
  So compare only runs with the game in front; `build/perf.sh` prints how much of the time it was.
- Tried and left out for the window: a queue of its own for the copy and the present (the gap moves in front of the picture's batch), the copy as a submission of its own (the gap moves behind it), six
  swapchain images (the slowest 1 % at 70 fps), and batches that grow while the GPU has others to work on (+1.8 % on average, but the slowest 1 % 16 to 19 % slower, borderless and fullscreen).

### Straight into the card's memory, and commands in runs (27 December 2026)
- Where the processor can write to all of the card's memory (Resizable BAR, or built-in graphics), vertices, constants and indices are written there: no copy before a batch, and the shaders do not fetch constants over the bus. Decided at the start
  (`direct_memory`, vk.cpp; log line "gpu: vertices ..."); other cards as before. `KZ_DIRECT=0` off, `1` vertices only. 4K with 4K effects 211 -> 228 fps, 720p the same frame rate with a quarter less GPU time.
- The queue reader hands whole stretches of the command buffer to `backend_run` (state.cpp), one loop that sets plain registers eight at a time and stops before everything the reader handles itself. `KZ_RUN=0`: word by word.

## Tests: `tests/rsx/run.sh`
Validation layers on. Results on an RTX 3080, driver 621.24:
- 15 scenes sent as command streams, 281 comparisons of guest memory with values worked out by hand, 0 failures. Repeated without
  dynamic state, without conditional rendering and with D32F depth: 0 failures.
- All 905 vertex and 2,724 fragment programs run on the GPU with random inputs and constants, compared with an independent evaluator
  (`tests/rsx/eval.cpp`): 843,307 components, 0 wrong. 5,393 components were undefined (NaN or infinity) and skipped.
- The comparison can fail: after flipping the sign of one operand it noticed 251 of 304 fragment and 162 of 181 vertex programs. The
  rest do not depend on that operand for the inputs tried.
- Six kinds of unsupported input stop the program.

What the tests found: NVIDIA's compiler removes `unpackHalf2x16(packHalf2x16(x))` and a conversion to fp16 and back, so half registers
were not rounded and 2,569 programs were wrong. The packed bits now pass through an XOR with a uniform that is always zero.

## In the game (validation on: 0 errors over 2,460 frames)
Menus, intro film, loading screen and the first level up to player control render. Compared with KILLZONE2_PS3.mp4 in the opening cutscene:
brightness correlation 0.94 to 0.995, mean colour within 5% in every channel, and within 3 levels of 255 in most 213x180 cells.
Open: the sheen on the soldier's back near 279.9 s is weaker than on the PS3 (42 49 53 against 56 65 71).

Cost: about 2 us of queue-thread time per draw in the game, 0.5 us in the synthetic benchmark. The queue thread idles about 80% of the time.
A quiet run of the cutscene gives 25 to 30 fps against the engine's 30, with 5% of frames above 50 to 70 ms. The null renderer shows the same dips
(24.7 fps in its worst 300 frames), so they come from the engine's PPU and SPU side, not from drawing.

`KZ_GPU_TRACE=1` logs transfers between surfaces and the guest; `KZ_GPU_PROFILE=seconds` samples the queue thread for ten seconds.

## Findings from the real command stream
- SHADER_WINDOW bit 12 set means the window position counts y from the bottom: the light programs compute 720 - y. Reversed, every light reads a
  mirrored G-buffer.
- Texture gamma applies after the remap. Light probes are stored as R, G, B, A bytes and remapped; decoding the stored channels leaves red linear
  and tints every dynamic object red. Where an sRGB view cannot express the result (a decoded channel moved to alpha, as with Killzone 3's B8
  masks read with remap AAFF; or B8 and G8B8, which have no sRGB twin) the texels are uploaded with the remap applied as B8G8R8A8 and read
  through a B8G8R8A8_SRGB view (`TexDesc::ordered`, texture.cpp). RPCS3 agrees: gamma is applied after readout, is not remapped, and B8 and
  G8B8 support it. The decode happens before filtering, as for every sRGB view here (INFERRED for the RSX, unchanged from Killzone 2).
- A depth range with clip limits 0 to 0.1 is used for the weapon.
- Killzone 3 (20 December 2026): the first-person arms and rifle are the first draws of the G-buffer pass, right after its clear (colour, depth 1.0, stencil): ten draws, depth range and clip 0 to 0.1, depth test
  LEQUAL with writes, vertices skinned by SPURS jobs into a ring in video memory that alternates per frame (0xB00000 / 0xC00000, stride 32: F3 position, SF3 normal, two CMP, SF2 uv, SF3). The Helghast visor and the HUD
  are drawn later into the lit picture (0x1300000), also with depth range 0 to 0.1, test off. In the first level the port draws these weapon draws as submitted, but the skinned pose they carry lies wholly below the
  screen (NDC y -1.14 to -12) and is bit-identical in every frame, while walking, aiming and across runs, so the rifle is not seen: a game or SPU side cause (animation of the first-person model), not the renderer. Found 20 December 2026: the PPU recompiler did not hand back r3 of the manager's callback thunk, so the arms' pose swap ran once (STATUS.md).
- The G-buffer word is `y << 16 | x` in fp16: the programs swap red and blue on export, which fits A8R8G8B8 targets.
- Method 1FEC (shader packer) turns the colour output into sRGB before blending. The menu uses it, also with 32-bit outputs, and matches the PS3 recording.
- INFERRED: with a 32-bit output and blending off nothing is encoded. Only the movies, the pause backdrop and the held picture during loading are drawn that way.
  The recording proves it for the movies; it contains no pause screen.
- A volume texture with unnormalised coordinates (format bit 0x40) takes all three coordinates in texels (confirmed 23 December 2026: with that rule neighbouring ripple tiles meet at their edges, with others not). Killzone 3 reads 24x18x512 volumes of G8B8 that way
  (Evacuation Orders, fourth section; fragment program EDC7090A36B01C5E builds the third coordinate as floor(index) + constant, which a normalised coordinate would make
  pointless). A cube map with that bit stops the game when a program samples it.
- A jump to itself in the queue is a fence that a job overwrites later. The queue must go on serving page faults meanwhile.

## Assumptions not proven against hardware
| What | Used here |
|---|---|
| Sample order in memory, two-sample mode | texel 2x is the top left sample |
| Quincunx filter | 1/2 the centre sample, 1/8 each of the four corner samples around it |
| Polygon offset units | steps of 2^-24 |
| Normalised 16-bit and 11:11:10 vertices | divided by 32767 and 1023/511 |
| Rounding to fp16 | to nearest even (NVIDIA; AMD truncates in this instruction) |
| `0 * x = 0` | vertex programs only; tested where an operand can be infinite, not for infinite inputs |
| Colour varyings | not clamped |
| Polygon stipple | row y mod 32 from the top, highest bit leftmost. Read as whole numbers at fixed places (K2XPC's issue 44, Intel) |
| Operand limits (fragment programs) | word 2 from bit 19, three bits an operand: 0 none, 1 half, 2 -2..2, 3 -1..1, 4 0..1, 5 (only on MAX x, 0) none; after the absolute value, before the sign |
| Clears | ignore the stencil write mask |
| Gamma on alpha, or on a remapped format other than A8R8G8B8 | stops with a message |
| X8 colour formats | alpha is not written |

## The border of a signed texture (Killzone 3's water)
The water (fragment program EDC7090A36B01C5E, seen in Evacuation Orders, fourth section) adds three levels of ripples from footsteps to its waves. Each level has an index map,
one byte per block, and a 24x18x512 volume of signed G8B8 slopes; the program reads layer `index - 1`. Index 0 means "no ripples here" and lands exactly
outside the volume, on the border colour, register 80808080. Two mistakes made the empty blocks steep, with hard seams, a zigzag edge and black squares:
- 80808080 was taken for the nearest plain border colour, white: the steepest slope there is. On a signed texture (`sgn` in `bind_texture`) 80808080 and 7F7F7F7F are now 0.
  INFERRED: that the PS3 gives 0 there; its picture is smooth in those places.
- A volume met again in a later draw took its third scale from the height of the picture on the remembered path, so it read wrong layers. It now keeps its own.

## Not implemented (stops with a message)
B8 and G8B8 render targets, float depth, 16-bit YUV-style textures, texture borders, alpha kill, gamma on
formats without an sRGB twin other than B8 and G8B8, gamma other than red, green and blue together, gaussian filter, mirror-once wrap modes, vertex textures, flat shading, two-sided colours, user clip planes,
line stipple and smoothing, point size attenuation, window offset and clip, fog input, branches in vertex programs, CAL/RET and bump-map opcodes.
State that is recorded without effect is listed when the program ends.

## Known risks
- **Scale above 1 with two-sample surfaces is wrong**: the deferred shaders address the two samples as neighbouring texels with fixed
  offsets, which no longer line up. Needs per-program handling.
- The command reader may touch data in the same page as a surface (logged as "next to a surface in the same page"); the page is then open until the next tick.
- While a surface is written back, its pages are briefly open; another thread reading the same surface in that moment could see old data.
- Memory mapped at two addresses is compared by hash, not protected. A surface there would be protected at one address only.
- A surface that reuses memory with another pitch or texel size forces a copy through guest memory and a wait. It is logged and counted.
- Surfaces are never freed. The engine uses a few dozen shapes; a game that kept inventing new ones would run out of video memory.
- A border colour other than black, transparent black or white becomes the nearest of them, with a log line; on a signed texture the middle grey is 0 (below).
- Only tested on one NVIDIA card.

`pipelines.bin`: version word, then records {marker, sizes, checksum, key, programs}. Opened so that only one running game writes it; damaged records are skipped and the file is rewritten. `KZ_GPU_CACHE=dir` uses another folder (tests do). `gpu/icons.cpp` replaces one HUD texture while keyboard and mouse are in use (INPUT.md).

## Draws with data at unmapped addresses
Reported 14 Dec 2026, about six seconds after RESTART SECTION from the floodgate checkpoint (Corinth River, Stahl Arms Warehouse), 2160p: "vertex array at unmapped IO offset 7FF19980". The register held `FFF19980`, which is what the engine's own
address calculation gives for main memory that is not mapped (page FFFF of the table, shifted), for example for data of a buffer that does not exist any more. It did not come again in repeated restarts, so which object it was is **not known**.
`draw()` now leaves out a draw whose vertices, indices, texture or program are not mapped and logs it ("draw left out") with all its arrays; the first dozen are described, then every thousandth. Look for that line when something is missing in the
picture. Clears, surfaces and transfers with such addresses still stop the game. A vertex array may start outside the mapped memory as long as the vertices that are used exist. Both are covered by the scene "bad addresses" in `tests/rsx`.

### Memory that holds no fragment program (Killzone 3, 26 December 2026)
Twice in about 50 test runs, with four or five games at once, a draw named an address in main memory where no program stood: 16 bytes beginning AC3C205F (The Reckoning, section 2) and 464 bytes beginning with opcode 3F, which
the chip does not have (Icy Incursion, section 3). The game stopped with "modifier on a pack instruction" and "opcode 3F". Real programs come to the same addresses all the time (the engine writes patched copies there).
Now such memory is told from a program (`fp_check`: cannot be translated, and writes no output or has an opcode that does not exist), looked at again for up to 32 ms, and only then is the draw left out, as above. A real
program that lacks support still stops the game. The log says which it was: `no program at .. : the engine wrote it late` or `nothing came within 32 ms`. **Why it happens is not known.** Search: `build/garbage.sh ROUNDS`.

**29 December 2026 (K3XPC's issue 3, a BOTZONE match, version 1.0.1, RTX 5070): it stopped the game after all.** In 553,000 frames eleven draws were left out as above; the twelfth address held 64 bytes that wrote an output, so `fp_check` took
them for a program, and making the pipeline failed: "operand limit 6 at quad 0", which ended the game. The same bytes in `tests/rsx` ("no program drawn") stop the old code with the same words. Now
- a program the renderer has not met is worked on in one copy (before, it was looked at, checked and copied one after the other, while the engine could write there);
- it must be translatable as a whole (`fp_check(.., whole)`). All programs of the archive are, so what is not is none of them; the draw is left out;
- what is translatable but cannot be made into a pipeline stops the game only if it is a program of the archive (`foresee_has`), a real gap. Anything else is left out and logged (`cannot` in pipeline.cpp; `pipeline_wait` gives nothing, `vk.cpp` skips the draw).
What the log of that player says about the reason: in all 8 cases where the memory changed during the 32 ms, more rubbish followed, never a program. So the queue does not come too early; the memory belongs to something else by then
(16-bit floats: vertices). And each case was a frame of 25 to 59 ms, which was our waiting. It is 2 ms at most now.
The log has a second line for each case: how many draws had the same address before it, where the queue is, how far the engine has written, and the first 128 bytes. Two cases caught with it (The Reckoning, section 2, four games at
once, no fps limit): the queue is near the end of a frame's commands, the engine has just begun to write the next frame's (put 10008 and 13008, at the start of the ring), and vertices of the new frame lie where the program was. All eleven of the player's draws are
of one kind, target 02200000 with format 148, late in the frame. INFERRED: the engine gives a late job of the old frame memory that already belongs to the new one, a race that the console's slower pace hides. Not found in the engine's code.
It is not the early "frame done" label or a queue that is behind: `KZ_QUEUE_BEHIND=60` (the queue stands still for 60 ms at one draw in 4000) brought none in 16,000 frames, with and without `KZ_EARLY_LABEL=0`. Searches: `build/progstress.sh SECONDS`, `build/earlyab.sh SECONDS ENV_A ENV_B`.

## Killzone 3 performance (20 December 2026)
Measured on the level "Evacuation Orders" (Continue), RTX 3080 and i7-13700KF. That machine is not a modest one: its graphics card has room where an older one has none, and its fast cores hide
what the drawing thread costs. Numbers from it are upper bounds for what others will see.

**How to measure the same scene twice.** The game is not the same from run to run: the level's first minutes are scripted, a frame has 300 to 1,960 draws depending on the moment. So changes to the
renderer are compared on a recording: F9 (or `KZ_BUGS=dir KZ_BUG_FILE=path` and creating that file) writes two frames, and
- `rsxreplay FILE --height H --surfaces --validate --shot PREFIX` writes the picture and every colour surface of both frames; before and after a change they must be the same byte for byte (at 720 and at 2160 lines);
- `rsxreplay FILE --height 2160 --fast --loop 400` with `KZ_GPU_PASSES=1.5,4,FILE` gives the card's time per pass for the same two frames, over and over. `--fast` leaves out, from the second round on,
  memory that already holds what the recording writes (otherwise a round takes 45 ms of copying and the card clocks down: its times then vary by a quarter from run to run). `KZ_LAPS=n` prints the
  drawing thread's time in `draw()` by stage every n flips, with uploads, copies and conversions per frame. The texture stage is not the game's there (no new light probes), so that one is measured in the game.
- `tools/bench/k3cmp.sh` does the first for `build/runs/caps/k3_evacuation.kzc` (two frames of the level, 1,962 draws each) against `build/ref/rsxreplay.exe`, the build from before these changes;
  `tools/bench/k3passes.sh NAME [ENV=VALUE]` the second, and `tools/bench/k3passcmp.py A B` puts two of its files side by side. In the game itself `KZ_GPU_PASSES` at the same second of two runs
  measured 411, 557 and 893 draws a frame: those numbers say how fast the game is, not what a change did.

**Depth with one sample is read where it is** (`TK_DEPTH`, `KZ_DEPTH_READ=0`: converted, as before). Killzone 3's surfaces have one sample; its lights, fog and particles read the depth buffer as a colour
texture (format E5, remap AA93, nearest texel) while it is the depth attachment. That was a conversion of the whole depth image to texels each time a draw had changed it. Now the unit gets the depth
image itself, in the layout DEPTH_READ_ONLY_STENCIL_ATTACHMENT, and the program makes the three bytes with the arithmetic of `TK_MSD` (`Fp::depth_bytes`): same image size, same coordinates, same sampler,
so the same texel. Not for programs that use the stencil byte, that filter, that read a part of the surface, on cards without D24S8, or for a draw that writes the depth it reads: those get the converted
texels as before. In the recorded frames 105 texture units a frame read the depth this way; conversions 5 -> 2 a frame (the two left are draws that write the depth they read).

**Copies of a surface that is read while it is drawn to are kept while they are good enough** (`Surface::Crop`, `KZ_CROP_LAZY=0`: a new copy after every draw). The decals blend over the lit picture
and read its alpha, which they do not write; each of them got a new copy of the whole surface (eleven a frame, 33 MB each at 2160 lines). A copy now knows which components and which pixels have changed
since it was made (`surface_written`), is left alone when the program uses none of them (`FpInfo::tex_used`), and otherwise only the changed rectangle is copied. 11 -> 2 copies a frame.

GPU time per frame for the recorded frames at 2160 lines (`--fast`, three runs each): 5.39 -> 4.92, 4.96 and 4.70 ms, of which 0.82 ms are a pass of the post effects; "copy C1E40000" 0.68 -> 0.16 ms, depth conversions 0.30 -> 0.14 ms,
the lights' pass begun 19 -> 14 times. What is left is drawing: the G-buffer pass 1.1 ms (800 draws into four targets; half of that does not depend on the resolution), the lights 0.42, and 0.5 ms of
"copies": about 9 MB a frame go to the card (4.5 MB of vertices that change, the picture of the SPU post effects, the vertex mirror).

**Pipelines.** A unit that reads the depth this way has another kind in the pipeline key (`TK_DEPTH`), so the programs concerned are compiled anew: 20 pipelines in the level measured, 10 ms each when they
are first drawn. Lists from before (`KEY_BEFORE_DEPTH`; the key's layout is unchanged) therefore have every unit that reads texels by their place prepared once in that form as well, in the background at
start-up: 177 more for the 2,128 of the list tried. With that list the level ran without a single wait for a pipeline. The list is then written with the new version and holds what was really drawn.

**Where the time goes now** (profile of 12 s in the level at 720 lines, 98 fps): the frame waits for jobs. The main thread waits 7.7 of 10.3 ms, the drawing thread spins for commands half of the time
and spends another quarter on the picture the SPU post effects hand back (`copy_texels`, hashing, the upload); its own work on 1,100 to 1,960 draws is 1.3 to 2.2 ms a frame, spread thin (indices,
programs, texture units, method decoding: none above 1.5 %). The recorder thread waits 91 % of the time. Neither is what limits the frame rate until the post effects have left the SPUs.
At 2160 lines the card then has some 2.8 ms of post effects and 3.3 to 3.5 ms of everything else a frame: about 160 frames a second at most on an RTX 3080.

**Not done, in order of what they would bring at 2160 lines:**
- The card's time for the 1,960 draws themselves: half of the G-buffer pass and all of the shadow passes do not depend on the resolution (0.4 to 0.6 us a draw, 1.55 million indices). Each draw rebinds its
  uniform offsets; one buffer indexed through the draw's first instance would remove that state change, at the price of every constant becoming a read from a storage buffer. A large change to both translators.
- 9 MB a frame cross to the card, 4.5 MB of them vertices that the mirror does not hold. Measured on the recording (second round; what stood here about skinned vertices was a guess and wrong):
  all 4.5 MB lie in main memory (20790400 to 34A83F78), which the mirror does not cover at all; 869 spans a frame; 1.9 MB are a span copied before in the same frame (other passes over the same
  mesh) and 0.4 MB lie inside one; the 2.2 MB of first copies had the bytes they had the last time that address was drawn, in every one of 50 frames: level geometry that does not change.
  Only 1.5 MB of the 4.5 are below 30000000. Above it memory is mapped at several addresses and `watch` never protects it (`shared()` in watch.cpp), so whether 3 MB a frame have changed can only
  be told by reading them: a hash of 3 MB costs the drawing thread 0.2 to 0.3 ms to save the card 0.15. What can be had exactly and cheaply is a cache of spans below 30000000, checked by page
  generations as textures are (1.5 MB), and spans repeated before the engine sends commands again (`guest_tick`; not measured how many of the 1.9 MB): together some 0.1 ms of the card's 0.5.
  Not built for that. The whole 4.5 MB would need those shared pages protected at every address they are mapped at (runtime.cpp, `section_map`).
- Two copies of the lit picture and two conversions of the depth are left each frame (0.27 ms): draws that read what they write in the same components. VK_EXT_attachment_feedback_loop_layout
  would let the decals read the target itself.
- Surfaces carved out of one another (the quarter-size particle target lies in the lower left of C16C0000) cost four copies of a quarter picture a frame (0.12 ms).
- (Done, second round: `fprog_get` keeps what it saw at an address in a table of 65,536 places instead of a map that only grew; `KZ_FP_SEEN=map` is the map. A forgotten address is found again by
  comparison, as a new one is. Same pictures, same time in the program stage: 284 and 292 -> 282 and 286 us a frame on the recording.)
- 150 to 430 light probes of 8x8 texels are uploaded each frame at new addresses; a third to a half have contents seen before (measured on the recording). A cache by contents would save those uploads
  and their texture sets; they cost the drawing thread 0.2 to 0.4 ms, the card nothing measurable.

**The G-buffer and light passes at 2160 lines, looked at again** (second round; nothing changed for it). Pass restarts cost the card nothing that can be measured: with `KZ_PIECE=400` the G-buffer pass
is begun 8 times instead of 14 and takes 1.105 against 1.121 ms; with 1000, 1.20 (the card clocks down). Every attachment is loaded and stored at each restart, which a desktop card does not pay for.
The same frames at 720 lines, with the card's slower clock there taken out by the "copies" entry (the same bytes at both sizes: 0.96 against 0.55 ms): G-buffer 0.51 of 1.1 ms and lights 0.16 of 0.41 ms
do not depend on the number of pixels. Killzone 3's surfaces have one sample, so nothing of the two-sample paths runs (no resolve, no sample shading, no `TK_MS`). Not looked at: how many of the
G-buffer's programs discard pixels (alpha test, KIL) and so lose the early depth test.

## RX 580: the copy of the depth read with its channels mixed up (from K2XPC, 23 December 2026)
- K2XPC's GitHub issue 30 (fixed there in 1.0.7): an RX 580 reads the colour copy of the depth wrongly through a view that changes the order of its channels (remap AA93), where the depth is nearly flat. Fog, beams and glows get holes.
- Killzone 3 has the same copy and the same remap. NVIDIA cards mostly do not make it (TK_DEPTH reads the D24 image itself); AMD has no D24S8, so there every read of the depth goes through it. All 1-sample here.
- Since 30 December 2026 Mesa's driver for AMD (Linux, the Steam Deck) reads it where it is too (`vk.depth_direct`, STEAMDECK.md): the card's 32-bit depth is fetched and the program rounds it to 24 bits as the conversion did. AMD's driver for Windows is unchanged.
- The way round: `vk.depth_ordered`, `surface_ordered` (surface.cpp) keeps a second copy in the order the programs read, and the view keeps the image's own order. RX 460 to 590 and their generation get it always, other AMD cards with
  the maker's driver after a test at the start (`gpu/depth_test.cpp`, log "depth test: ..."). Other makers' cards: nothing changes.
- **Trap, not in K2XPC:** `surface_written` keeps the version of a copy level with the surface's and marks it `touched`. Asking for the version alone gives old depth (8 failures in "depth read").
- `KZ_DEPTH_ORDER=0|1` by hand, `KZ_DEPTH_TEST=0|1`, `KZ_DEPTH_FAULT=3` imitates the fault; on NVIDIA with `KZ_D32=1`. `KZ_ORDER_LOG=1` lists in which order each drawn picture is read: in 5 levels the depth is the only one read in another order.
- Checked on an RTX 3080 only: rsx_tests 591 checks, 0 failed, plain, with KZ_D32, with the fix, and with fault and fix (9 fail with the fault alone); 4 recordings, 92 pictures: same with the fix, 15 spoiled by the fault, same again with both;
  0 validation errors; levels 3-2, 4-2, 6-2, 9-2 run with fault and fix. Frame rate old against new: 720p 238 and 239, 4K 183 and 183 fps. Cost where it is on: within the variation of the replay (1080p +1 %, 4K +0.6 %).
- **Not tried on an AMD card.**

## Soft shadows (SHADOW QUALITY 4096 SOFT, 1 January 2027)
Issue 65, as in K2XPC, the sun and the lamps from the start: sharp where a shadow begins, softer with the distance from what throws it. OFF unless chosen; every other step draws the same picture to the byte (280 pictures).
- The programs: 38 of the archive read the unit `g_ShadowMap`, 10 rows for the sun and 25 for lamps in `sun_programs` (pipeline.cpp), found by `build/soft5.py`, which follows each program's arithmetic back to its constants. Each fits exactly one row; the archive was asked, not only what tests had drawn (29).
- Killzone 3's programs hold one sum of samples, Killzone 2's two (one for each of the console's two samples), so it costs about half as much for the sun. `soft_shadow` (shader_fp.cpp) works the sum out as a whole: 8 looks for what stands before the light, then 12 samples; the sun's radius on the ground is at most 5 cm, a lamp's between 0.8 of the console's blur and the whole of it (or 5 cm where that is more).
- What is different from K2XPC: the console's blur is taken from all offsets together (the first is not the widest here); under lamps the 12 samples are always taken (skipping them where nothing was found made dots on cloth); and **up to 30 cm from the eye the blur is held at the console's** and its pattern not turned: the player's weapon is drawn into a small part of the depth, so the whole of it reads the map at nearly one place and jumped from light to dark.
- Cost, RTX 3080, passes into the light buffer: sun +0.1 to 0.3 ms at 2160p; a close-up under many lamps +0.6 to 0.8 ms at 2160p, +0.5 to 0.6 at 1440p. Steam Deck at 800p: 4096 takes the GPU about 8 ms a frame more than 1024, SOFT another 0.3. 0 validation errors. The key has `KEY_SOFT` in `stipple`, only in memory; `pipelines_for` prepares such pipelines ahead (39 in the test).
- Looked at: prologue, Evacuation Orders 4, Icy Incursion 2, Stahl Arms 1, Six Months On 4, six recordings. Not on AMD or Intel under Windows. Tools: `build/softsurf.sh`, `build/look/softlook.py`, `build/look/crop.py`, `build/softcost.sh`, `build/softlevels.sh`.

## Shadow maps of their own size (26 December 2026)
A shadow map is a square 16-bit depth surface (`shadow_map`, gpu/memory.h). With SHADOW QUALITY it gets its own scale (`shadow_scale`) in place of the picture's; `Targets::factor()` uses that scale for the slope offset. AUTO, or a size equal to the picture's scale, changes nothing (`build/same16.sh`: 184 pictures, 0 differ). The smoke's depth shares the first map's memory (C2980000), so another scale means a second surface there and one copy a frame. Replays with 1024 to 4096 at 360 to 2160 lines and two wide sizes: 0 validation errors.
