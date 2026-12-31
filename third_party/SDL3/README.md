# SDL 3.5.2 (preview), Windows x64

Unmodified x64 runtime DLL and license from the official
https://github.com/libsdl-org/SDL/releases/download/preview-3.5.2/SDL3-devel-3.5.2-VC.zip
development archive.

Archive SHA-256: fe42d9765e9951c4e44045828847aa943db4bf2c9a3f55831592117e018484a9
DLL SHA-256: 8696294431be61b2e91ccfc3dda9378f50415f10a961c21dfa25b1a580566dbf

CMake retrieves the matching headers at developer configure time (see
docs/BUILD.md). The release packages this DLL and license with the executable;
players do not need the SDK or any separate download. The application uses
runtime symbol loading, not SDL3.lib. Linux retains its upstream SDL path.
