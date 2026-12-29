// K3XPC's launcher: the window that opens when the exe starts without arguments (docs/LAUNCHER.md). The player points it at their
// own copy of the game; it shows the version found and the one required, checks the EBOOT, builds the game module on first launch,
// and returns the EBOOT to start. RecompLauncher and scripts need no window: --prepare, --play and the paths of the player's files (docs/LAUNCHER.md, "Without the window").
#pragma once
#include <filesystem>

struct LaunchChoice { bool play = false; std::filesystem::path eboot, user, disc, added, dlc[10]; int code = 0; }; // code: without play, what the program ends with; eboot: update 1.14's; disc: the folder holding PS3_GAME; added: the update's added data decrypted by the player, empty when there is none; dlc: map packs 1 to 3, empty when not there
LaunchChoice launcher_run(bool direct = false); // direct: K3XPC.exe --play (the skip-launcher exe): no window when everything is ready
struct LauncherArgs { bool any = false, play = false, prepare = false; };
LauncherArgs launcher_args(int argc, wchar_t** argv); // --play, --prepare, --game=PATH, --update=PATH, --dlc1=FILE to --dlc3=FILE; any: the first argument is one of them
int launcher_prepare();                         // --prepare: what the first start does (check, build, shaders), without a window; the exit code
bool under_recomplauncher();                    // RECOMPLAUNCHER=1: it installs and updates K3XPC, and says itself what a start ended with
