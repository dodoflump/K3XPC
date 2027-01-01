# HDR (Killzone 3, 26 December 2026)

PC SETTINGS > DISPLAY: **HDR** (OFF on a first start), **HDR BRIGHTNESS** (white in nits; AUTO: the "SDR content brightness" of that screen in Windows), **HDR HIGHLIGHTS** (the brightest light in nits; AUTO: what the screen says it can, at most twice white; until 1.2.4 five times, which made white uniforms in strong light shine like lamps: 600 to 1000 nits in the prologue, issue 76). NOT AVAILABLE: switched on, but the screen shows no HDR now (Windows' own HDR switch is off, or it has none); the picture is then as without. Taken over from K2XPC (`docs/HDR.md` there), same curve, same rows.

## What there is to show

The game's finished picture has 8 bits and nothing above white; there is no hidden HDR picture in it, and K3XPC does not pretend so. What it does:

- up to a medium brightness (`KNEE` 0.6 of the picture's own values, 0.33 of white) everything stays exactly as bright as it is: gamma 2.2, white at the desktop's white;
- what is brighter in the scene goes on along a smooth curve to the screen's peak: sun, fire, muzzle flashes, lamps. All three colours by one factor, so no hue changes. Half a step of noise there keeps bright skies free of bands;
- HUD, menus, films, loading screens, subtitles and the FPS counter stay at normal white.

## How the scene is told from the HUD

Killzone 3 ends its scene with one draw that reads the frame the SPU effects made (`kz3_post_frame()` in post_kz3.cpp says where that is; fragment program `370BDC488BD2A6FE` in the levels looked at), without blending and without depth. The HUD follows as blended draws into the same surface. `state.cpp` recognises the draw by what it reads, not by its program. `hdr_blend` changes only what happens to alpha: that draw leaves 0, HUD draws leave how far they cover the scene, draws that only darken or tint leave it. A frame without that draw (menus, films) is no scene, and nothing in it is made brighter.

## Output

`runtime/src/gpu/hdr.cpp`, `glsl/hdr.frag`: a swapchain in HDR10 (A2B10G10R10, ST 2084, BT.2020), one pass over the picture in the place of the blit. With something laid over it (the counter) both are put together at 8 bits first. The screen is looked at once a second on a thread of its own, only while HDR is on.

Tests: `KZ_HDR=WHITE,PEAK` (on, whatever screen and settings say), `KZ_SCREEN_SHOT=PREFIX` with `KZ_SCREEN_EVERY=N` (what goes to the screen, raw; `build/hdrview.py` reads it).

## Measured (26 December 2026, RTX 3080, a screen with white at 240 and a peak of 455 nits)

- Highlights reach 444 to 457 nits, 0.1 to 0.3 % of the picture in the two sections looked at (4-1, 2-3); HUD, subtitles, menus and films nothing above white. No validation message.
- With HDR off the 184 pictures of the recordings are the same to the byte as with the renderer before.
- Cost at 4K at the checkpoint, by turns: off 219.8 / 218.7 fps, on 219.0 / 220.4: none to be measured.
- DISPLAY page by keyboard and mouse, in 20 languages; the choice is saved and there again after a restart. OFF by default. Not tried: other screens, AMD and Intel, a second monitor. What was read are the values sent to the screen; how it looks is for eyes to judge.
