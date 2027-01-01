K3XPC - Killzone 3 on PC, from your own copy

K3XPC contains nothing of the game. It needs your own Killzone 3, put in the folder UPDATE AND GAME DATA HERE (in folders of any name):
  - the disc, USA (BCUS98234), Europe (BCES01007) or Asia (BCAS25008), copied to your PC (the folder holding PS3_GAME), or a decrypted .iso of it.
  - update 1.14 for it, extracted, with its EBOOT decrypted and saved as USRDIR/EBOOT.elf. K3XPC does not decrypt anything.
  - the update's added data (USRDIR/added_data_ps3.psarc.edat), decrypted and saved beside it as USRDIR/added_data_ps3.psarc.
    BOTZONE needs it for the update's versions of the multiplayer maps.
  - optional: the map packs (DLC), dlc_1_data_ps3.psarc to dlc_3_data_ps3.psarc, decrypted. Any of them, or none. Their maps are then in BOTZONE,
    and their shaders are compiled as well.
READ ME - WHAT GOES HERE.txt in that folder shows an example.

You need: Windows 10 or 11 (64-bit), a graphics card with Vulkan and a current driver, a processor with AVX2 (2013 or newer), about 1.5 GB free.
Put this folder somewhere you can write to (not Program Files).

1. Put the game and the update in UPDATE AND GAME DATA HERE.
2. Start K3XPC.exe. It looks through that folder and shows what it found and what is missing (OPEN DATA FOLDER opens it,
   SCAN AGAIN looks again, CHOOSE FOLDER uses another one).
3. The first start builds the game code and has your graphics card's driver compile every shader of the game, on your PC.
   A few minutes, longer on an older PC. THREADS sets how many of your processor's threads it uses: AUTO suits most PCs, fewer leaves
   room for other programs. Each compiler can need 256 MB of memory.
4. PLAY.

ONLINE is for MULTIPLAYER and off by default. It needs a server that somebody runs: a public one if there is one, or one you got a link for.

DESKTOP SHORTCUT in the launcher puts a shortcut on your desktop that starts the game straight away, without the launcher. If something is
missing, it opens the launcher instead. In Steam, add K3XPC.exe and write  --play  in its launch options for the same.
K3XPC up to 1.1.0 had K3XPC Skip Launcher.exe for this. An old one still works; you can delete it.

After a new graphics driver the first start of the game may take a little longer. CLEAR SHADER CACHE in the launcher has all shaders prepared again.

Settings are in the game: PC SETTINGS in the main menu and in the pause menu. LANGUAGE is there too: 20 languages.
Saves, trophies and the logs are in the userdata folder (SAVES in the launcher opens it). The USA, European and Asian games keep their saves apart.
k3xpc.log is the latest run, k3xpc.1.log to k3xpc.4.log the four before it.
Something looks wrong (colours, flicker, missing things)? Press F9 while you see it. The game stands still for a few seconds and writes a
picture and a recording to userdata/bug_reports. Send that folder and the k3xpc logs in userdata to whoever gave you K3XPC.
In the game: keyboard and mouse, Xbox, DualShock 4 and DualSense (PS5) controllers. In the launcher: keyboard, mouse and Xbox controllers.

Windows may say that it does not know K3XPC ("Windows protected your PC"): it is a new program without a paid signature. Nothing in it is
hidden or packed: K3XPC.exe, the translators in tools and the compiler in toolchain (THIRD_PARTY.txt) are all there is.
