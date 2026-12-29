# K3XPC: Killzone 3 on PC

**K3XPC runs Killzone 3 natively on Windows, built from your own copy of the game.** It is not an emulator: the game's original PS3 code is translated into native x86-64 code on your PC, and its graphics run on a Vulkan renderer of our own. You get the original game and the original engine, at the resolutions and frame rates of a modern PC.

From the maker of [K2XPC](https://github.com/dodoflump/K2XPC), the Killzone 2 port.

<a href="https://recomplauncher.com/game/k3xpc"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

![Campaign progress: 100 %, beaten from start to finish](assets/campaign_progress.svg)

The whole campaign has been played through on K3XPC, from the first mission to the last.

> The download contains nothing of the game: no code, no data, no pictures, no sound. You need your own copy of Killzone 3 and its update. K3XPC never decrypts anything.

**[Download K3XPC 1.0.5](../../releases/latest)** · **[How to set it up (video)](https://youtu.be/4P264OBBNas)** · **[Showcase (video)](https://youtu.be/_-nyrqvrreQ)**

## Screenshots

All taken on an **RTX 3080 10 GB and i7-13700KF**, rendered at 4K, with the game's own FPS counter on.

![K3XPC at 4K with original settings, 206 fps](assets/screenshot1.jpg)
***206 fps** at 4K with 4K post-processing. Shadows and draw distance as in the original.*

![K3XPC at 4K with everything turned up, 173 fps](assets/screenshot2.jpg)
***173 fps** at 4K with 4K post-processing, the highest shadow resolution and 50 % more draw distance.*

![K3XPC at 4K with everything turned up, 120 fps](assets/screenshot3.jpg)
***A locked 120 fps** with the same settings: 4K, 4K post-processing, the highest shadow resolution and 50 % more draw distance.*

![K3XPC at 4K with everything turned up, 120 fps](assets/screenshot4.jpg)
***A locked 120 fps** again, same settings.*

## Play the campaign in CO-OP

![Split-screen CO-OP, one player on mouse and keyboard and one on a controller, 135 fps](assets/screenshot5.jpg)
***135 fps** in split screen at 4K, with 4K post-processing, the highest shadow resolution and 50 % more draw distance.*

The split-screen CO-OP campaign works with **two controllers**, or with **one player on mouse and keyboard and the other on a controller**. Each player sees the prompts for what they play with.

CO-OP draws the game twice, so it is a little heavier than playing alone. If it runs too slowly, lower the resolution or the shadow quality.

## Built for speed

K3XPC was optimised from the ground up, for big graphics cards and for handhelds.

| PC | Resolution | Post-processing | Shadows | Frame rate |
|---|---|---|---|---|
| RTX 3080 10 GB, i7-13700KF | 4K | 4K | Highest, with 50 % more draw distance | 120 fps locked |
| RX 6700 XT, Ryzen 7 5800X3D | 4K | 4K | High | 120 fps locked |
| RX 6700 XT, Ryzen 7 5800X3D | 1440p | 1440p | Original | 150 to 180 fps, up to 280 to 300 in some scenes |
| ROG Ally (Ryzen Z1 Extreme), plugged in at 25 W | 1080p | Original | Original | 60 to 70 fps in heavy fighting |
| ROG Ally (Ryzen Z1 Extreme), 15 W | 900p | Original | Original | 60 to 70 fps in heavy fighting |

With no frame limit, one busy view in Evacuation Orders on the RTX 3080 and i7-13700KF. Other places run faster or slower.

| Resolution | Post-processing | Average | 1 % low |
|---|---|---|---|
| 1280x720 | Original | 353 fps | 172 fps |
| 3840x2160 | Original | 244 fps | 148 fps |
| 3840x2160 | 4K | 228 fps | 145 fps |

- **Native code**: the game's main code and its SPU programs are translated ahead of time, once, on your PC.
- **Made for many cores**: the work the PS3 gave its SPUs is spread over your processor's cores.
- **Post-processing on the graphics card**, where the PS3 used its SPUs.
- **Shaders are compiled before you play**, so they don't stutter in the middle of a fight.
- **Even frame times**: frames are spaced evenly, also when the frame rate is below your limit.

## Closely compared to a real PS3

- **Side by side**: scenes were compared with footage of the game running on a real PS3, for picture, brightness and sound. When something looked or sounded different, like scenes that were too bright, it was tracked down and fixed.
- **The game's own shaders**, translated from your copy. Nothing is remade or "remastered".
- **Post-processing checked against the PS3's own code**: in our tests at the original resolution, bloom, motion blur, depth of field and the other effects gave exactly the same values. Only the anti-aliasing differed, in about 0.03 % of the pixels.
- **The original is always there**: shadow quality, draw distance and field of view start as on the PS3. Set POST PROCESS RESOLUTION to ORIGINAL for the console's look.

## Bonus features

Graphics, display and controls are in PC SETTINGS, in the main menu and the pause menu.

**Graphics**
- **Shadow quality**: 1024 (the original), 2048, 3072 or 4096, or automatic.
- **Level of detail slider**: 50 % to 300 % of the original draw distance.
- **Post process resolution**: from the original up to 4K.
- **Field of view**: separate sliders for the world, your weapon and aiming. A very wide view can cause visual glitches.
- **A switch for each effect**: motion blur, depth of field, bloom, lens reflections, film grain, color grading, vignette and anti-aliasing.

**Display**
- **Up to 4K**, or 5120x1440 on 32:9. Aspect ratios 16:9, 16:10, 21:9 and 32:9.
- **Frame rate**: 30 to 120, your monitor's own, half of it, or uncapped.
- **Cutscene frame rate**: the original 30 fps, or as high as the game.
- **HDR** for HDR screens, with its own brightness. Off at first.
- **Stereoscopic 3D**, the game's own, for 3D TVs, projectors and headsets: side by side or top and bottom. Off at first; main menu > OPTIONS > SET UP 3D TV.
- **FPS counter**, simple or detailed.
- Window, borderless or fullscreen.

**Controls**
- **Mouse and keyboard, built in**: every key can be changed, with separate sensitivity for looking, aiming and vehicles. Hold or toggle for aim, sprint and crouch. Aim assist is off, and can be turned on.
- **Xbox, DualShock 4 and DualSense controllers**, with vibration. Button prompts match what you play with.
- **Remappable controller**: put actions on the buttons you want, or several on one. With a MODERN layout, five presets of your own, sensitivity, inverted look and swapped sticks. Off at first.

**And more**
- **BOTZONE with the DLC maps**, if you have them, including two the original never offered there.
- **Trophies**, with a list in the main menu and a pop-up when you earn one. They are kept on your PC.
- **20 languages**, also for everything K3XPC adds to the game.
- **Save 16 GB**: a button in the launcher removes the films made only for 3D mode. It asks first, and needs the game as a folder, not an .iso.
- **Skip cutscenes with Enter**, and quit to the desktop from the menu.

## What you need

- Windows 10 or 11 (64-bit), a graphics card with Vulkan and a current driver, a processor with AVX2 (2013 or newer), about 1.5 GB of free space plus your game files.
- Your own Killzone 3 disc: **USA (BCUS98234)**, **Europe (BCES01007)** or **Asia (BCAS25008)**, as a folder with PS3_GAME or a decrypted .iso.
- **Update 1.14**, extracted, with two files decrypted:

| Decrypt this | Save it as |
|---|---|
| `USRDIR\EBOOT.BIN` | `USRDIR\EBOOT.elf` |
| `USRDIR\added_data_ps3.psarc.edat` | `USRDIR\added_data_ps3.psarc` |

K3XPC does not decrypt or install anything. These third-party tools can, from your own files:

- **[PyKG](https://github.com/AphelionWasTaken/PyKG)** extracts the update package (.pkg).
- **[PS3 Binary Decrypter v3](https://www.mediafire.com/file/5nikimokdx3coqb/PS3_Binary_Decrypterv3.rar/file)** decrypts the two files above and the map packs.

### Map packs (DLC), optional

Decrypt any of `dlc_1_data_ps3.psarc.edat` to `dlc_3_data_ps3.psarc.edat` and put them in the same data folder. Their shaders are only compiled if you have them.

- **Warzone**: Salamun Market, Stahl Arms, Lente Missile Base, Radec Academy
- **Guerrilla Warfare**: Blood Gracht, Mobile Factory, The Junkyard, Tharsis Depot

The original game never offered The Junkyard and Tharsis Depot in BOTZONE. K3XPC adds them.

## Setup

**[Watch the setup guide (video)](https://youtu.be/4P264OBBNas)**, or follow these steps:

1. Unzip K3XPC somewhere you can write to (not Program Files).
2. Put the disc and the update in **UPDATE AND GAME DATA HERE**, in folders of any name.
3. Start **K3XPC.exe**. It shows what it found and what is missing, then builds the game and its shaders, once. This takes a few minutes, longer on an older PC.
4. **PLAY**.

Windows may say it doesn't know K3XPC ("Windows protected your PC"). It is a new program without a paid signature.

## Limits

- **No online multiplayer.** BOTZONE works offline.
- **Windows only.** There is no Linux or Steam Deck version.
- **PS3 controllers and PlayStation Move** are not supported.
- **Tested on three PCs**: one with NVIDIA, one with AMD and a ROG Ally. Intel graphics have not been tried.
- **The European and Asian versions** have been tested less than the USA one, and their map packs have not been tried.
- **5.1 and 7.1 sound** is there, but has not been tried on real speakers.

## Something looks wrong?

Press **F9** while you see it, then [open an issue](../../issues) with the picture from `userdata\bug_reports` and the log `userdata\k3xpc.log`. Please don't post the recording beside it: it contains parts of the game.

## Source code

Everything written for the port is in this repository, and as a zip with each release. It holds nothing of the game. How to build it: [docs/BUILD.md](docs/BUILD.md).

---

*Killzone is a trademark of Sony Interactive Entertainment. K3XPC is a fan project, not made or endorsed by Sony Interactive Entertainment or Guerrilla Games. The download contains no part of the game.*
