# The speed work of 1 January 2027 (after K2XPC's issue 184)

Ash01Live's patches gave K2XPC about 40 %. Killzone 3 is another game and already had much of it (the frame's own work first, threads that do not sleep between jobs, skinning two rounds at once), so each idea was
measured here by itself, old against new by turns, in sections where the processor is the limit (720p, no limit, Core i7-13700KF, RTX 3080). What gained nothing was left out.

## Results (old against finished build, the same section and place; frames a second, 1 % low in brackets)
| Section | 720p before | 720p after | |
|---|---|---|---|
| Icy Incursion 1 | 236 (144) | 269 (156) | +14 % |
| Pyrrhus Evac 1 | 307 (202) | 344 (229) | +12 % |
| Evacuation Orders 4 | 221 (107) | 243 (114) | +10 % |
| Six Months On 2 | 315 (151) | 343 (164) | +9 % |
| The Reckoning 2 | 371 (152) | 399 (152) | +8 % |
| Stahl Arms 3 | 301 (133) | 315 (146) | +5 % |
| Evacuation Orders 1 | 404 (164) | 415 (166) | +3 % |
| Interception 2 (two rounds) | 311 (137) | 313 (142) | the same |

3840x2160 with the effects at 2160 (two rounds): Icy Incursion 1 186 -> 191 fps, 1 % low 129 -> 141; Evacuation Orders 4 209 -> 219, 1 % low 103 -> 130. There the card is the limit most of the time.

## What limits a frame
The main thread waits for one chain of SPU jobs (docs/SPURS.md, "What the jobs are (Killzone 3)"): occlusion, geometry (wws18), lights and shadow, then some 230 skinning jobs with the light probes and particles between
them. In heavy scenes all six workers are busy in that last part: there only less work helps, not more threads for geometry. `build/tlmain.py`, `tlwin.py` read it from a KZ_TIMELINE.

## The way to the graphics card (`runtime/src/gpu`)
- **Pieces as long as they can be** (`vk.cpp` batch_wanted): each piece sent to the card costs a stop of some 25 us at its seam. Draws are collected until the card is about to run out of work, 512 at most and no more than some 0.6 ms of the card's work by what a draw cost lately (`piece_measured`): about 100 on a Steam Deck, 250 to 512 on an RTX 3080. With a fixed 512 (3.5 ms on a Deck) everything that waits for the card waited longer there: frames of 35 to 59 ms where a level begins. `KZ_PIECE=100`: always as many, as before.
- **Pictures known from the draw before** (`state.cpp` KeptPicture): a texture that is a picture the card drew itself is looked up once, as long as no surface came, went or changed hands. `KZ_DRAWN_KEPT=0`.
- **Index and vertex data copied once** for the draws that share them, as long as no label says the game wrote anew. `KZ_INDEX_ONCE=0`, `KZ_VERTEX_ONCE=0`.
- **Labels**: the copies still open are finished when a label is really stored, not already when it is asked for. `KZ_LAZY_LABELS=0`.
- **Descriptor sets** that are no longer used are found by looking at the oldest few, not at all of them (1 ms about once a second while the view turned).

`rsxreplay --still --runs` and `tools/bench/k3cmp.sh` compare recordings: six recordings at 720 and 2160 lines, 280 pictures, no difference, no validation errors.

## The water (`tools/spurecomp/spu_waves.cpp`, `runtime/include/kz/spu_pairs.h`)
The three Fourier transforms of a tile of waves (wws46, up to 120 tiles a frame) are done two columns or rows at a time. The jobs recorded from the game come out the same to the byte.

## The light probes (`runtime/src/probe_search.cpp`)
The Steam Deck's search by hand (docs/STEAMDECK.md) now runs on Windows too. The recompiler writes one line at the start of wws15's function at 42d0 (`SpuContext::probes`).
`KZ_PROBES=0`: the translated code; `2`: the stack too, to compare whole local stores. Ten recorded jobs: the same bytes. Icy Incursion, first section: 233 to 264 fps. That the tree is not copied at all stays a matter of
the Deck: on this PC it gained nothing (269 against 268 fps).

## Geometry on two threads (`runtime/include/kz/spu_halves.h`, `runtime/src/beside.cpp`)
715 of the 760 us of wws18 are one loop over some 640 things to draw (f_08f90). The list is cut in two; each part writes its commands into blocks of its own, and the first ends with a jump to the second. What the
console does between two blocks is done at the cut as well: the state is written in full, a gate counts the skinning jobs that are still to come, the first part keeps the blocks it has begun and the other's are its own.
The helper has a context and a local store of its own; where the list is cut follows from how long the parts took before.
- From 12 processors on, and not while the game's threads wait for a processor. `KZ_HALVES=0`: one thread; `3`: three (gained nothing).
- Worth 1.5 to 3.5 % (six pairs of runs, all the same way).
- Proven on recorded jobs (37 of eight levels, each cut in three places; `build/geocmp.sh`; three more wait for other jobs even when whole): `replay --halves 2 --pb FILE` follows the commands as the card would and writes the whole state at every draw; `tools/bench/pbcmp.py A B` compares. Same draws in the same order, same counts on the gates.

## Tried and dropped
- **A seventh worker** for the graphics jobs: the job manager's queues have places for six numbers (three times two bytes each in the ring's line, 23c8), and with a seventh a list's place counts as free while it is still read. 38 draws instead of 1816.
- **Another order** for the jobs after geometry: the main thread waits for the light probes as well as for the skinning.
- **A core for the queue thread**: the threads are already placed (`placement.cpp`).

## Checked
Random delays (`KZ_CHAIN_STRESS`) in Six Months On 2, Pyrrhus Evac 1, Evacuation Orders 4 in 3D, co-op and a Warzone match: no stop, the picture as with one thread. `KZ_CHORE_CHECK=1`: no copy of vertices or indices was ever late;
some textures are, while the game is still loading them, in the build before as well (the same addresses). `tests/pairs/run.sh`: 120,000 runs, 0 differ.

## Steam Deck (LCD, 1280x800, no limit, 14 s standing where the section begins, two rounds by turns)
There geometry stays on one thread, the probes and the tree were there before; new are the way to the card and the water.

| Section | Before (1.2.4) | After | 1 % low |
|---|---|---|---|
| Evacuation Orders 4 | 49.1, 49.2 | 53.0, 52.3 (+7 %) | 31.0, 34.3 -> 31.2, 30.8 |
| Icy Incursion 1 | 56.0, 55.8 | 56.8, 56.8 (+2 %) | 37.8, 36.8 -> 38.5, 39.5 |
| Pyrrhus Evac 1 | 64.5, 63.7 | 65.4, 65.0 (+2 %) | 46.4, 44.6 -> 48.1, 47.6 |

Eight sections walked through at 60 fps with pictures: no stop. The Deck builds the new game code in 9 min 14 s. `build/linux/deck/turns184.sh` (old against new), `spikes184.py` (the longest frames and when).
