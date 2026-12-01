# SexLab Simple Gaze — source

An SKSE plugin that lets you choose where each actor in a SexLab scene is looking: at the camera, at another actor in the scene, or nowhere in particular. Head and eyes are set separately.

This repository holds only the source code. **To use the mod, download the release from [LoversLab](https://www.loverslab.com/files/file/53071-sexlab-simple-gaze/)**, not from here. The release has the DLL and the INI with all settings and their defaults.

## Source layout

| Path | What it does |
|---|---|
| `main.cpp` | Plugin entry point: logging, config load, hook install and SKSE message handling |
| `PCH.h` | Precompiled header: CommonLibSSE-NG, spdlog and standard headers |
| `Core.h` | Game-independent logic (cycling, eye angles, pulse curve, key names), testable outside Skyrim |
| `Game.h` | Small game helpers: corner notifications and "is a menu open" |
| `Config.*` | Setting definitions, defaults, and INI reading and writing |
| `Menu.*` | SKSE Menu Framework settings page |
| `Input.*` | Gameplay key handler and key capture for the settings page |
| `Hooks.*` | Per-frame main-thread hook and the ProcessTracking hooks |
| `GazeController.*` | Selection, each actor's head and eye gaze, scene checks and cleanup |
| `HeadTrack.*` | Drives the engine's head tracking toward a point and restores it on release |
| `EyeTrack.*` | MinHook detour on the face update that writes the eye angles |
| `Pulse.*` | White selection flash on the selected actor |
| `SexLab/` | Scene providers: reads SexLab and SexLab P+ threads, actors and events |

## Building

This repo doesn't include build files. Set up your own SKSE plugin project (for example from a CommonLibSSE-NG template), add the files in `src`, and use `PCH.h` as the precompiled header.

Dependencies:

- [CommonLibSSE-NG](https://github.com/CharmedBaryon/CommonLibSSE-NG)
- [SimpleIni](https://github.com/brofield/simpleini)
- [spdlog](https://github.com/gabime/spdlog)
- [MinHook](https://github.com/TsudaKageyu/minhook)
- `SKSEMenuFramework.h` from [SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352)

All except the menu framework header are available through vcpkg. Build for x64 with MSVC and C++20 or newer. The result is a single DLL that works on SE 1.5.97 and every AE runtime through the Address Library.

## Credits

- CommonLibSSE-NG, by the CommonLib contributors
- SKSE Menu Framework, by Thiago099
- MinHook, by Tsuda Kageyu
- SexLab Framework (Ashal) and SexLab P+ (Scrab and contributors)

## License

Public domain under [the Unlicense](LICENSE). Do whatever you want with the code; no credit needed.
