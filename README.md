# MealKit Contract

The contract between the [MealKit](https://github.com/MealKit-Engine/MealKit) engine, its editor, [MkManager](https://github.com/MealKit-Engine/MkManager)
and MealKit tools such as [MkAudio](https://github.com/MealKit-Engine/MkAudio): the spec ([docs/CONTRACT.md](docs/CONTRACT.md)) and its C++ implementation `mkcontract`. Free, MIT.

> **Beta (v0.x).** MealKit is under active development: APIs and file formats may change between versions, and projects are moved forward with the upgrade tool. Feedback and bug reports are welcome.

They share files and a local HTTP connection only, so each one ships on its own schedule. `mkcontract` is the one place those rules live:

| Header | What |
|---|---|
| `mkcontract/Text.h` | `@format <kind> <N>` lines, `key value` lines, line splitting |
| `mkcontract/Files.h` | UTF-8 paths, list files, `readKey`, folder comparison |
| `mkcontract/User.h` | the per-user `MealKit` folder: recent/favorite projects, added engines, editor settings |
| `mkcontract/Project.h` | `mealkit.project`: name, icon, engine; the user's known projects; the built editor of an engine |
| `mkcontract/Tool.h` | `mealkit-tool.txt` manifests and finding tools |
| `mkcontract/Live.h`, `Json.h` | live connection info files (`build/live/<kind>-<pid>.json`), `live::kProtocol`, small JSON |
| `mkcontract/Client.h` | live connection client (separate target `mkcontract_client`, sockets) |
| `mkcontract/Preview.h`, `Events.h` | unsaved edits of a tool in the running games of a project, and the event stream of one; both wait for a game and connect again (in `mkcontract_client`) |
| `mkcontract/Modules.h` | the `module.ps1 search -Tsv` lines |
| `mkcontract/Write.h` | `--write` and `--undo-write` of the tools: a text file of assets changed after the tool's check, with a preview and undo; `--check-files`: the same check over what is there |
| `mkcontract/Formats.h` | the files a project is made of ([docs/FORMATS.md](docs/FORMATS.md) writes them down), and what is wrong with one whatever its lines mean |
| `mkcontract/Fuzz.h` | readers run on broken input, as a test or with libFuzzer |
| `mkcontract/References.h` | `--uses`, `--rename-asset` and `--undo-rename` of the tools: every place in a project that names an asset, and renaming it in all of them |
| `mkcontract/Coedit.h`, `CoeditSession.h` | co-edit ops on scene text and the ordering server's session (`CoeditSession.h` has its own `kProtocol` 2) |
| `mkcontract/CoeditPaint.h` | what the brush strokes of a session made of the heightmaps, splat maps and scatter layers |
| `mkcontract/CoeditNet.h` | co-edit TCP transport (in `mkcontract_client`); `tools/CoeditServer.cpp` builds `mkcoedit_server`, a session without an editor that saves the scene, the painted files and the tables |

```cpp
for (const mkcontract::live::Instance& in : mkcontract::live::findInstances(projectFolder))
    if (in.protocol == mkcontract::live::kProtocol) mkcontract::live::request(in, "POST", "audio/reload");
```

C++20 and the standard library only (plus Winsock/BSD sockets in `mkcontract_client`). No MealKit headers. `third_party/stb` is for `mkcoedit_server` and the tests, and is not copied by `vendor.ps1`.

## Use it

Copy a tag into your repository and add it with CMake:

```
powershell -ExecutionPolicy Bypass -File tools/vendor.ps1 -To <your repo>/third_party/mkcontract [-Ref v0.1.0]
```

```cmake
add_subdirectory(third_party/mkcontract)
target_link_libraries(my_tool PRIVATE mkcontract_client)   # or mkcontract without the client
```

The MealKit engine pulls it with its own `tools\update_mkcontract.ps1` (which also updates its third-party notices) and builds against a checkout with `-DMEALKIT_MKCONTRACT_DIR=<folder>`.

## Build and test

Windows (Visual Studio 2022, CMake 3.25+, Ninja): `build.bat`. Elsewhere:

```
cmake -S . -B build/linux -G Ninja -DCMAKE_BUILD_TYPE=Release   # build/<os>: windows, linux, macos
cmake --build build/linux
ctest --test-dir build/linux --output-on-failure
```

CI builds and tests on Windows, Linux and macOS.

## Changing the contract

Change `docs/CONTRACT.md`, the code and `tests/ContractTests.cpp` together. Bump `live::kProtocol` when a live connection path or response shape changes,
and a format's `@format` version when a file format changes. Then tag a release and update the users (engine, Manager, tools).
