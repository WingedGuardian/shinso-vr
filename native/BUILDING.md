# ShinsoNative 6.8 (PluginInfo 22, GetVersion 4)

ShinsoNative is distributed under GPL-3.0-or-later. See LICENSE.txt, COPYING.txt and licenses/. Third-party code keeps its original notices. The PLANCK and HIGGS API declarations are adapted from adamhynek's published interfaces; their implementations are not included. No Skyrim executable, game data, address database, audio or saves are included.

Requires Windows x64, the Visual Studio 2022 C++ tools, a Windows 10/11 SDK with FXC, CMake 3.25+ and Python 3.10+, installed separately. Every library source needed for this VR-only build (no REX, no Xbyak, no patch-safety fetch) is bundled under vendor/. The build uses no vcpkg installation and no network access.

From this directory:

```
python build.py --cmake "C:/path/to/cmake.exe" --jobs 4
```

Run it from a normal Command Prompt in a short folder such as C:\ShinsoNative (not under Temp; long paths break the MSVC compiler checks).

This builds and installs fmt, spdlog, DirectXMath and DirectXTK into build-deps/install, supplies rapidcsv's header, builds the bundled CommonLibSSE NG source VR-only, then builds ShinsoNative and its 19 offline test suites. Output: build/Release/ShinsoNative.dll. The SDK's default patch-safety fetch is disabled to match the released build.

After one successful dependency build, `--from-step sdk` or `--from-step plugin` reuses the earlier steps. Nothing here installs into Skyrim, starts the game, or touches saves, plugins or settings. To try a modified DLL, close Skyrim first and install it with your mod manager, keeping a backup.

The src/ and tests/ folders are the exact inputs of the released 6.8 DLL. CMakeLists.original.txt is the original workspace build file; the portable CMakeLists.txt changes only the SDK source and library paths. DEPENDENCIES.json and SOURCE-MANIFEST.json record versions and file hashes, and RELEASE-REFERENCE.json identifies the released DLL. A rebuild with a different compiler, SDK, paths or dependency settings need not produce identical DLL bytes.

The license covers ShinsoNative's native code and adapters only, not the mod's plugin, BSA, audio or any other mod.
