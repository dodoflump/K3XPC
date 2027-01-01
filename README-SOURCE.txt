K3XPC source code (1.3.0, 1 January 2027)

What is here: everything written for the port, as it builds.
  runtime/    the runtime, renderer, launcher and input (runtime/src), the game module's side (runtime/game), headers, icon
  linux/      the Linux and Steam Deck version: its side of the runtime, setup screen, build and package scripts
  tools/      the PPU and SPU recompilers, shader tools, package scripts, benchmark and analysis tools
  tests/      the test suites (sound, SPURS, pad, PPU, renderer, post effects, texts)
  docs/       how it works, what was found and measured (STATUS.md, BUILD.md, LAUNCHER.md, ...)
  CMakeLists.txt, env.sh

K3XPC began as a copy of K2XPC, the Killzone 2 port, so some files and names (kz2.exe, k2xpc_game.dll) and some of the notes still
carry Killzone 2's.

To build it: docs/BUILD.md, "From this source to K3XPC.exe". To only play, take K3XPC-1.3.0.zip or K3XPC-x86_64.AppImage instead.

What is not here, on purpose:
  generated/  the code the recompilers translate from your EBOOT: made again from your own copy
  reference/  pictures from the game
  build/      build output, captures of play, and the small scripts for measuring that the notes name as build/...
  play/, userdata/  saves and settings
Nothing of the game is in here. Playing it needs your own copy.
