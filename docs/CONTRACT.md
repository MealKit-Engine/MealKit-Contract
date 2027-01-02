# The MealKit tool contract

How the MealKit engine, its editor, MkManager and MealKit tools (separate repositories, separate release cycles) find and talk to each other.
They share **files and a local HTTP connection only**: no tool links the engine, and one tool build works with every engine that speaks the same contract version.

This page is the spec. `mkcontract` (this repository) is its implementation in C++; anything else (a script, a tool in another language) follows this page.
Changing the contract means changing this page, the code and the tests in one commit, and bumping a version where the section says so.

| Section | Version that changes | Code |
|---|---|---|
| [Text files](#text-files) | each format's own `@format <kind> <N>` | `mkcontract/Text.h`, `Files.h` |
| [User folder](#user-folder) | none (new files only) | `mkcontract/User.h` |
| [Tool manifest](#tool-manifest) | `@format tool <N>` | `mkcontract/Tool.h` |
| [Live connection](#live-connection) | `live::kProtocol` | `mkcontract/Live.h`, `Client.h`, `Json.h` |
| [Module list](#module-list) | none yet (new columns are appended) | `mkcontract/Modules.h` |
| [Co-edit ops](#co-edit-ops), [Co-edit session](#co-edit-session) | session `kProtocol` (currently 2, separate from `live::kProtocol`) | `mkcontract/Coedit.h`, `CoeditSession.h`, `CoeditPaint.h`, `CoeditNet.h`, `tools/CoeditServer.cpp` |
| [Writing asset files](#writing-asset-files), [Checking files](#checking-files) | none | `mkcontract/Write.h`, `Formats.h` |
| [Fuzzing](#fuzzing) | none | `mkcontract/Fuzz.h` |
| [Asset references](#asset-references) | none | `mkcontract/References.h` |
| [Object kinds](#object-kinds) | `@format object-kinds <N>` | none (the engine writes it, MkRender reads it) |
| [Composition systems](#composition-systems) | `@format systems <N>` | none (the engine writes it, MkRender reads it) |

## Text files

Every MealKit text format (engine, editor and tool formats alike):

- UTF-8, `\n` line ends (readers also accept `\r\n` and a leading BOM). Lines are trimmed; empty lines are skipped.
- `#` starts a comment line. Files usually start with a comment saying what the file is and what edits it.
- The **format line** `@format <kind> <N>` is the first line after the comments. `<kind>` names the format (`project`, `tuning`, `settings`, `table`,
  `scene`, `effect`, `ui`, `strings`, `tool`, `desync`, and tool-defined kinds such as `audio-events`), `<N>` is a whole number from 1.
  - No format line means version 1.
  - A different kind, or a version newer than the reader knows: warn, then read the keys it knows.
  - A line starting with `@` that isn't a valid format line: warn and ignore it.
  - Writers always write the latest version. When a format changes, `N` is bumped and readers migrate older versions.
- Settings-like files are `key value` lines: the key ends at the first space, tab or `=`, the value is the rest of the line (trimmed).
  Keys may repeat where a format says so (`toolPath`).
- **List files** hold one item per line (no comments, no format line).

Key names never start with `@`, so the format line can't collide with a key. Line-based files with a fixed key order merge in git.

What is in each of them is written down in [FORMATS.md](FORMATS.md).

## Writing asset files

A tool changes one text file of its own kinds for a script or an AI agent (MealKit-MCP) through the same command line in every tool:

```
<tool> --write <file under assets> --from <text file> --project <folder> [--base <text file>] [--dry-run]
<tool> --undo-write <file under assets> --project <folder> [--dry-run]
```

| Tool | Files |
|---|---|
| MkRender | `.scene`, `.prefab` |
| MkUI | `.ui` |
| MkFx | `.fx` |
| MkAudio | `sounds.events` |
| MkEditor | `.table` (checked with the game code built for the editor; without a build only the lines are). From engine 0.9.82 also `.bindings`, `.feedback`, `.anim`, `.cutscene` and `.compose`, with the readers of the game |
| MkQA | `.scenario`: these are in the project's `tests` folder, so `<file under assets>` is one under `tests` there |

- `--from` holds the whole new text. The tool reads it as the game would: an **error** the file didn't have before stops the change, a warning is only said.
- `--base` holds the text the change was made from. When the file in the project says something else by now, nothing is written.
- `--dry-run` checks and shows the difference, and writes nothing.
- A file that isn't there is made. The path uses `/`, stays inside `assets` (MkQA: `tests`; links too) and has an ending the tool writes. Line ends stay as the file has them.
- Every write is kept in `<project>/build/undo-write/<file>/` (the last 20 of a file). `--undo-write` takes the newest one back, as long as the file is still what that
  write made of it; a file the write made is removed.
- It prints `WRITE ok|preview|same|FAIL <file>...`, then `  error|warning [line N]: ...` lines, then the difference (`@@`, ` `, `-`, `+` lines). Exit code 1 on `FAIL`.

## Checking files

The check of `--write` over what is in a project already, writing nothing:

```
<tool> --check-files --project <folder>
<tool> --check-file <file under assets> ... --project <folder>
```

- `--check-files` takes every file with an ending the tool writes, below `assets` (MkQA: `tests`) and below `modules/<name>/assets`. `--check-file` takes only the named ones, and can be repeated.
- For each file it prints `CHECK ok|FAIL <file from the project folder>` and `  error|warning [line N]: ...` lines, and at the end `CHECKED <n> file(s), <n> error(s), <n> warning(s)`. Without
  that last line the tool didn't come to its end. Exit code 1 when there is an error; warnings don't change it.
- A tool that has it says `checks 1` in its [manifest](#tool-manifest). A caller asks this first: a tool without it would open its window.
- All tools and all formats at once: `MkQA --check --project <folder>` ([FORMATS.md](FORMATS.md#checking-a-project)).

## Fuzzing

Everything that reads a file or a message is run on broken input. `mkcontract/Fuzz.h` is a header for that: a program lists its readers as targets, each with a few good inputs, and the
header changes them at random. It needs no other compiler or library, so the same program is a test everywhere; built with `MKCONTRACT_LIBFUZZER` on Clang it is a libFuzzer target.

```
<name>_fuzz [--fuzz-runs <n>] [--fuzz-seconds <n>] [--fuzz-only <target>] [--fuzz-seed <n>] [--fuzz-file <file>]
```

- Without options it runs a fixed number of inputs, the same ones each time: that is the test. Longer runs are for after a change to a reader, best in a build with the address and
  undefined behavior sanitizers.
- An input that crashes stays in `fuzz-crash-<target>.bin`, and `--fuzz-file` runs it again. Fix the reader, and add the input to the reader's tests when it shows something new.
- A target also checks what must always hold: what was read, written and read again is the same.

## Asset references

Files name an asset by its path under `assets` (`models/tree.glb`), one of a source module as `modules/<module>/ui/x.ui`. Every tool finds these places and renames an
asset in all of them through the same call and command line:

```
<tool> --uses <asset> --project <folder>
<tool> --rename-asset <asset> --to <new path> --project <folder> [--dry-run] [--anyway]
<tool> --undo-rename --project <folder> [--dry-run]
```

MkRender, MkUI, MkFx, MkAudio and MkEditor have it, all for assets of any kind (manifest: `references 1`). The asset may be a folder.

**Where it looks**: every text file below `assets`, whatever its format; `mealkit.project`; and in the rest of the project code, shaders, `.scenario`, `.values`, `.md`, `.txt`
and scripts. Not in `build`, `export`, `third_party` and folders that start with a dot. In exported models (`.glb`) it reads the names of files and surface shaders.

| Kind of use | What | A rename |
|---|---|---|
| path | the whole path, between characters that can't be part of one. `assets/` or `../` may stand before it, `\` counts as `/` | changes it |
| name | the short name of the asset, only where nothing else can be meant (table below) | changes it |
| comment | its path in a comment or a `.md` file | changes it, but it isn't counted as a use |
| maybe | the same word in quotes in code, or as a value in a table, tuning, scene or prefab; in code also the start of a path that is put together there | leaves it and lists it |

| Asset | Its short name is read in |
|---|---|
| `effects/<name>.fx` | `effect` in `.feedback`, `effect <seconds> <name>` in `.cutscene`, `base` in `.fx`, a field called `effect` or `...Effect` in tables, tuning, scenes and prefabs |
| `cutscenes/<name>.cutscene` | a field called `cutscene` or `...Cutscene` in the same files |
| `fonts/<name>.ttf`, `.otf`, `.ttc` | `font` in `.ui` |
| `shaders/<name>.particle.hlsl` | `shader` in `.fx` |
| `shaders/<name>.surface.hlsl` | `mealkit_surface` in models |
| `strings/<name>.txt` | `language` in `mealkit.project` |

Names relative to their own file are followed too: `uri` in `.gltf`, and `#include "x.hlsl"` in the project's shaders. They are written anew when either of the two files moves.

**What moves together**: the files of a folder; a voice in every language (events name `voices/guard/hurt.wav`, the files are `voices/<language>/guard/hurt.wav`; both can be given);
a surface shader and the material graph it is made from; the files of a screen in `art/ui`.

- A use that can't be changed (an exported model, a file of an installed module) **stops the rename**, and is listed. `--anyway` renames and leaves it.
- The new path keeps the ending, and stays in the folder of its kind when the game finds the asset by its short name. What the engine opens by a fixed name (files directly in
  `assets`, `ui/theme.ui`, `tables/ik.table`, ...) and the folders of the kinds (`models`) keep their names. Files of modules are changed in the module's own repository.
- All or nothing: when a file can't be written, everything is put back. The last 20 renames are kept in `<project>/build/undo-rename/`; `--undo-rename` takes the newest one back,
  as long as the files it changed are still what it made of them. Editors with unsaved work save it before a rename, and read their files again after it.
- It prints `USES ok|FAIL`, `RENAME ok|preview|FAIL` or `UNDO ok|preview|FAIL`, then `  <file>:<line>: <the line>` for each use, with `comment` or `maybe` before the file where that is
  what it is, and the ones to change by hand below a `by hand, <why>:` line. Exit code 1 on `FAIL`.

## User folder

One folder per user, shared by the editor, MkManager and tools:

| OS | Folder |
|---|---|
| Windows | `%LOCALAPPDATA%\MealKit` |
| macOS | `~/Library/Application Support/MealKit` |
| Linux and others | `$XDG_DATA_HOME/MealKit`, else `~/.local/share/MealKit` |

The environment variable `MEALKIT_USER_DIR` replaces the whole folder (tests).

| File | Kind | What |
|---|---|---|
| `recent_projects.txt` | list | project folders, most recently opened first, at most 100 |
| `favorite_projects.txt` | list | project folders |
| `engines.txt` | list | engine folders added by hand in MkManager |
| `editor_settings.txt` | `key value` | editor settings. Others read `language` (`ko`, `en`, the code of any language file; no line: the system's language, English when a program has no file for it) and `toolPath <folder>` (repeatable); MkManager also writes `language` (one line replaced, the rest kept) |
| `tools/<tool>/` | folder | installed tools, each with a [manifest](#tool-manifest) |
| `languages/<code>.txt` | folder of files | installed language packs for the editor and the suite tools: the same file format as the engine's `engine/res/strings/<code>.txt` (`#name = <name in that language>` and `#version = <x.y.z>` header lines, then `source = translation` lines; `\n`, `\t`, `\\`, and `\=` for an equals sign after a space in the source). MkManager installs and removes them from its release index's `languages` list; the editor and the tools read them at start after their own. In the editor a code the engine already has stays the engine's; a tool takes only the lines its own file lacks, and leaves out a line whose printf formats differ from the source |
| `available_tools.txt` | `@format available-tools 1`, then `name<TAB>version<TAB>summary<TAB>icon` lines | tools MkManager can install on this PC (its release index, filtered to the installed engines and this protocol). Rewritten by the Manager when it reads the index; other hosts list the names they don't find installed and send people to the Manager (`MkManager --tools`) |
| `manager/MkManager.exe` | file | installed MkManager (`installedManager()`). The editor starts it for new projects, engines and tools |

Folders in lists are absolute, with the OS's separators and no trailing separator. Two entries are the same folder if they are equal after
resolving `.`/`..` and symbolic links, ignoring case on Windows. Writers remove the old entry of the same folder before adding one.

## Project file

A game project is a folder with `mealkit.project` (`@format project 1`, `key value` lines). The engine owns the file; hosts and tools read
these keys through `mkcontract/Project.h` so every start screen and project list shows the same thing:

| Key | What |
|---|---|
| `name` | the game's name (without it the folder isn't a project) |
| `engine` | engine folder, absolute or relative **to the project folder**. Blank: the nearest engine at or above the folder |
| `engineVersion`, `created` | the engine that made or upgraded it, and the day it was made |
| `icon` | PNG relative to the project folder. Blank: `icon.png`; no file: the MealKit logo |

A tool that opens a project adds it to `recent_projects.txt`, like the editor and MkManager do.

## Tool manifest

A MealKit tool is a folder with `mealkit-tool.txt`:

```text
# MealKit tool manifest
@format tool 1
name Audio
exe MealKitAudio.exe
version 0.2.0
protocol 1
opens .events .wav
```

| Key | Required | What |
|---|---|---|
| `name` | yes | shown in menus; also the identity (the first tool found with a name wins) |
| `exe` | yes | the executable, relative to the manifest folder or absolute |
| `protocol` | yes | the [live connection](#live-connection) version the tool speaks. Hosts warn and don't open a tool whose version differs from theirs |
| `version` | no | the tool's own version, shown only |
| `opens` | no | file extensions the tool opens, space-separated |
| `writes` | no | endings of the files the tool changes with [`--write`](#writing-asset-files), space-separated. A caller asks this first: a tool without it would open its window |
| `checks` | no | `1`: the tool takes [`--check-files`](#checking-files). A caller asks this first, as with `writes` |
| `references` | no | `1`: the tool takes [`--uses`, `--rename-asset` and `--undo-rename`](#asset-references). A caller asks this first, as with `writes` |
| `summary` | no | one line hosts show under the name (MkManager's Tools page) |
| `icon` | no | one keyword hosts pick a picture for (`audio`, `ui`, `render`, ...), like [module icons](#module-icons) |
| `kind` | no | `app` (when missing): a program with a window, which hosts open. `mcp`: an MCP server that an AI client starts, so hosts leave it out of their Open menus (`findTools` returns it only with `all`). A kind the reader doesn't know is not opened either |
| `runtime` | no | the program that runs `exe`, looked for in `PATH` (`node`): the command is `<runtime> "<exe>" --project "<project folder>"` |

Unknown keys are reported and ignored.

**Finding tools**, in this order: folders given on the command line (`--tool-path`), `<user folder>/tools`, then each `toolPath` of the editor settings.
A folder that has a manifest is one tool; otherwise each folder directly under it that has a manifest is one (in name order).
Tools are listed by name.

**Opening a tool**: `"<exe>" --project "<project folder>"`, working folder = the manifest folder.
To open one file in a tool whose `opens` lists its extension, hosts add `--file "<asset path>"` (relative to `assets/`, `/` separators, such as `ui/menu.ui`). A tool that takes no file ignores it.

## Live connection

Dev builds of the editor and games (not shipping builds) run a small HTTP/1.1 server on `127.0.0.1`.

**Finding it**: each running server writes `<project>/build/live/<kind>-<pid>.json` and deletes it on exit (`kind` is `editor` or `game`):

```json
{"protocol":1,"kind":"editor","pid":1234,"port":27220,"token":"…32 hex…","project":"sandbox","engine":"0.7.6","url":"http://127.0.0.1:27220/…/"}
```

A file whose process is gone may remain (a crash); a failed connection means the instance is gone. Servers delete stale files of processes that no longer exist when they start.
Several instances of one project (an editor plus game windows) each have their own file.

**Requests**: `http://127.0.0.1:<port>/<token>/<path>`. The random per-run token is only in the info file, so other programs on the machine can't call the server.

| Path | What |
|---|---|
| `GET api/hello` | `{"protocol","kind","project","engine","pid","services":[…],"topics":[…]}` |
| `GET api/events?topics=a,b` | Server-Sent Events: `event: <topic>` + `data: <JSON>` blocks for the listed topics, kept open |
| `* <service>/…` | a feature the host added (`audio/` and `ui/` in games and the editor, `penpot/` in the editor, `assets/`, `scene/` and `agent/` below) |

- Request bodies are forms (`application/x-www-form-urlencoded`) unless a service says otherwise; responses are JSON (`{"error":"…"}` with a 4xx/5xx status).
- Requests with an `Origin` header (browsers) are refused unless the service allows that origin, so web pages can't call the local server.
- The host handles requests on its main thread between frames: keep them short.
- A game that is closed and started again is another instance: a new file, port and token. `mkcontract/Events.h` (the event stream) and `mkcontract/Preview.h` (unsaved edits) follow a project instead of an instance, and connect again by themselves.

`live::kProtocol` (currently **1**) is bumped when a path or response shape changes in a way that breaks a tool that knows the old one. An added path, query or field doesn't bump it: tools ignore fields they don't know, and take a missing one (or a 404 on the path) as an older engine. Tools say which version they speak in their manifest.

### Assets service

One way for every tool to show edits that aren't saved yet, in games and in the editor (engine 0.9.76). The game shows the text instead of the file; nothing is written. `mkcontract::live::Preview` does all of this for a tool.

| Path | Query / body | What |
|---|---|---|
| `POST assets/preview` | query: `path` (under `assets/`, `ui/menu.ui`), `session` (a random word the tool makes at each start), optional `keep=1`; body: the whole text of the file as it is, not a form | shows the text. An empty body goes back to the file (only what this session shows). `keep=1` with an empty body: the text it has is still wanted |
| `GET assets/previews` | | `{"extensions":[".fx",".ui"],"previews":[{"path":"ui/menu.ui","session":"5f0c9a1e","seconds":3.2}]}`: what can be shown, and what is shown now with the seconds until it ends |

| Answer | When |
|---|---|
| 200 `{"ok":true}` | shown, kept, or back to the file |
| 400 `{"ok":false,"error":"line 3: ..."}` | no `path` or `session`, or the text has errors: what was shown before stays |
| 409 `{"ok":false,"taken":true,"error":"..."}` | `keep=1`, and another session shows its text of this file. Without `taken`: nothing is shown any more, the tool sends the whole text again |
| 415 `{"ok":false,"error":"..."}` | this engine can't show such files |
| 503 `{"ok":false,"error":"..."}` | nothing there uses such files now (a screen in an editor that isn't playing); try again later |
| 404 `{"error":"not found"}` | an engine before 0.9.76. Effects can still be shown with `effects/preview?name=<effect>` (0.9.65) |

- A preview ends 5 seconds after its last request (send one every 1 to 2 seconds). An update of the game counts as 0.25 seconds at most, so a loading screen doesn't end it.
- When two sessions send a text of the same file, the last one is shown.
- Sound events have their own preview with mute and solo (`audio/preview` below).

### Scene service

The editor adds `scene/` so the MkRender scene editor can use the editor's play view (the editor plays; MkRender only edits files). Requests act on the **saved** scene file: the tool saves first.

| Path | Body | What |
|---|---|---|
| `GET scene/state` | | `{"mode":"edit"\|"play","scene":"scenes/x.scene","dirty":bool,"game":bool,"players":n}` (`scene` relative to `assets/`, `dirty` is always `false` now: the editor no longer edits scenes, the field stays for the protocol; `game` = game code loaded) |
| `POST scene/play` | `file`, optional `from=1`, `x`, `y`, `z`, `yaw` (radians, the editor camera's), `spawn` (object id) | opens or reloads `file` (relative to `assets/`) and plays it; `from=1` plays from that camera (solo only): a `spawn` that is a spawn point is used as is, otherwise spawn points move to the floor under the camera |
| `POST scene/stop` | | stops play, or ends a look-through/cutscene preview |
| `POST scene/look` | `file`, `camera` (virtual camera id) or `cutscene` (name) | in edit mode: the editor's view looks through that virtual camera, or previews the cutscene |

Errors are `{"ok":false,"error":"…"}` with 409 (`play` and `look` while the editor is playing, game code not loaded, the scene file is missing or cannot be opened) or 404 (no such virtual camera or cutscene).

### Audio service

Games and the editor add `audio/` for MkAudio and the MCP bridge: what the sound is doing, and hearing an event in the game. It never touches the simulation. Without audio every path answers 503 `{"ok":false,"error":"no audio"}`.

| Path | Query / body | What |
|---|---|---|
| `GET audio/state` | `since` (a drop number), `notices` (a notice number) | the state below |
| `POST audio/play` | `event`, `p.<name>=<number>` or `p.<name>=<state>` for each parameter | plays the event at the listener; 404 `{"ok":false,"error":"…"}` when the loaded events file has no such event, or its parameter has states and the value is neither one of them nor a number |
| `POST audio/say` | the same | plays it as a dialogue line, which waits for the line playing now. At most 16 parameters. Same 404. `event` may also be the name of a dialogue: its lines have conditions, and the parameters (`p.speaker=<name>` too) pick one. There any word is accepted |
| `POST audio/language` | `language` | voices from `assets/voices/<language>/` until the player's settings change it. 404: no such folder; 400: no `language` |
| `POST audio/reload` | optional `clips` (names as in the events file, one per line) | reads the events file again (a tool calls it after saving) and ends a preview. With `clips` only these clip files are read again, and a preview stays: `{"ok":true,"clips":1}`, how many were read |
| `POST audio/preview` | `session`, optional `text`, `muteEvents`, `soloEvents`, `muteBuses`, `soloBuses`, `end=1` | an events file that isn't saved is heard instead of the one on disk (below) |
| `POST audio/snapshot` | `name`, and `on` (`0` or `1`), `intensity` (0 to 1) or both | turns a snapshot of the loaded events file on or off, or sets how much of it is heard. The game may set it again itself. 404: no such snapshot; 400: a bad value, or it is an output preset |
| `POST audio/output` | `name`, empty for none | the output preset (headphones, TV, night), one at a time, until another one is chosen. 404: no such preset; 400: no `name` |
| `POST audio/music` | `track`, `section`, `next=1` or `stop=1`, and `at` (`immediate`, `beat` or `bar`) with the first three | plays a track or playlist (without `at`: where the track says), goes to a section of the track that plays (next bar), takes the next track of the playlist, or stops the music. One of the four; `track` and `section` go together only when that track, or the playlist it belongs to, plays. The game may choose something else itself. 404: no such track or section; 400: anything else, also `next` without a playlist |
| `POST audio/record` | `on` (`0` or `1`), optional `maxSeconds` (10 to 7200) and `audio=1` | records what the mixer does 30 times a second, with `audio=1` also the sound of the last 120 s. `on=1` again starts anew; after `on=0` the recording stays until then. 400: a bad value |
| `GET audio/record` | nothing | `{"on":true,"seconds":12.0,"bytes":240000,"dropped":0}`: what is kept, and how many chunks of a second went from the start because of the limits |
| `GET audio/record/data` | `chunk` (a chunk number, 0 at first) | `{"ok":true,"first":0,"next":12,"head":"…","data":"…"}` in base64, below. 404 with `"ok":false`: nothing was recorded |
| `POST audio/profile` | `on` (`0` or `1`) | measures the CPU time of the buses: `cpu` is in the state until 5 seconds after the last `GET audio/state` |
| `POST audio/encode` | `clip` (name as in the events file), `codec` (`none`, `vorbis 1` to `10`, `opus 16` to `256`, `adpcm`) | `{"ok":true,"before":88244,"after":9120,"data":"…"}`: the file as the export packs it, in base64. 404 with `"ok":false`: no such clip; 400: not a plain PCM or float WAV, or this program has no such encoder; 413: too long |

```json
{"file":"…/sounds.events","events":12,
 "stats":{"realVoices":3,"virtualVoices":1,"updateMs":0.05,"clipBytes":1234567},
 "voices":[{"event":"hit","virtual":false,"loop":false,"audibility":0.8,"distance":2.5,"occlusion":0,"room":"cellar","path":"portal","listener":0,"blocked":0.4,"clip":"sounds/hit_1.wav","params":{"speed":6.5}}],
 "buses":[{"name":"master","volume":1,"mix":1,"peak":0.4,"duck":1,"snapshot":1,
           "sends":[{"bus":"hall","amount":0.25}],"effects":[{"id":"grit","kind":"distortion","on":true,"gain":1}]}],
 "music":{"track":"calm","next":"","bar":4,"beat":1.5,"section":"a","nextSection":"b","nextIn":2.1,"playlist":"","bpm":120,"beats":4},
 "output":"night",
 "snapshots":[{"name":"pause","on":false,"weight":0,"intensity":1,"priority":0,"output":false}],
 "hdr":[{"bus":"sfx","top":6.5,"window":30}],
 "spatial":{"rays":8,"occluded":1,"zone":"","surface":"wood","surfaceEvent":"step",
            "rooms":["hall","cellar"],"portals":[{"name":"door","open":1,"a":"hall","b":"cellar","x":0,"y":1,"z":4,"hw":0.5,"hh":1,"yaw":0}],
            "roomBoxes":[{"room":"hall","x":-5,"y":1,"z":0,"hx":5,"hy":2,"hz":5,"yaw":0}],"listeners":[{"listener":0,"x":-2,"y":1.6,"z":0,"yaw":1.57}],"spatializer":"","channels":2},
 "dropSeq":57,
 "drops":[{"seq":56,"event":"hit","reason":"cooldown","age":0.12}],
 "noticeSeq":9,
 "notices":[{"seq":8,"kind":"musicBeat","name":"calm","bar":4,"beat":1,"late":0.004},{"seq":9,"kind":"ended","name":"hit","reason":"finished","late":0.01}],
 "lines":[{"event":"hello","playing":true,"priority":50,"waited":0,"dialogue":"greet","speaker":"guard","mouth":0.4}],
 "language":"en","voiceLanguages":["en","ko"],"subtitles":[{"key":"line.hello","speaker":"guard","left":1.2}],
 "banks":[{"name":"match","loaded":true,"events":7,"bytes":123456}],
 "cpu":{"load":0.12,"loadMax":0.31,"overruns":0,"voicesUs":410,"buses":[{"name":"sfx","filterUs":0,"eqUs":12,"compressorUs":9,"echoUs":0,"reverbUs":80,"limiterUs":0,"effectsUs":30,"maxUs":150}]},
 "preview":{"session":"5f0c9a1e","seconds":3.2}}
```

- `clipBytes`, `dropSeq`, `drops`, `lines`, `banks` and the path `audio/say` came with mkaudio 0.7.1; an older engine leaves them out (404 for the path). It also ignores `since`.
- A state is a name the events file gives to a value of a parameter (`surface.state wood 1`, so `p.surface=wood`). States, and more than the event's own parameter in `audio/say`, came with mkaudio 0.9.0; an older engine reads a name as 0. A tool that knows the file can always send the number.
- `params` of a voice: the values of its parameters now, after their range and speed (a state is its number). It came with mkaudio 0.10.0 and is left out when the event has none.
- `drops`: sounds that were asked for and not heard, or cut short, oldest first. `reason` is short English text (`cooldown`, `voice limit`, `missing clip`, ...; new ones may come), `age` the seconds since then. The game keeps the last 256.
- `seq` counts 1, 2, 3... and `dropSeq` is the newest number (0: none yet). `since=<n>` gives only the drops with `seq > n`; without it, all that are kept.
- To follow them, a tool remembers `dropSeq` and sends it as the next `since`. A first `seq` greater than `since + 1` means the ones between were forgotten. A `dropSeq` smaller than the remembered one means the audio started over: forget the number and ask again without `since`.
- `lines`: the line playing now first, then the waiting ones in the order they will play; `waited` in seconds.
- `dialogue` and `speaker` of a line are left out when it has none; `mouth` (0 to 1, how far the mouth is open) comes with `speaker`.
- `language` is the language chosen for the voices (a clip without a recording in it is heard in another one), `voiceLanguages` the folders there are, `subtitles` what is on the screen now with the seconds `left`. These, the fields above, `audio/language` and dialogue names in `audio/say` came with mkaudio 0.16.0; an older engine leaves them out (404 for the path, with `{"error":"not found"}` and no `ok`).
- `banks`: `name` is empty for the events without a bank, which are always loaded. `bytes` are the decoded clips the bank's events use; a clip two banks share counts in both, so `clipBytes` can be less than the sum. A bank that loads in the background is not `loaded` yet and has `progress`, 0 to 1.
- `cpu` is there only while `audio/profile` is on. `load` is the time the audio thread needs for a block, divided by the length of the block, as the average of the last second; `loadMax` is the largest, and `overruns` counts blocks over 1. Times are microseconds per block: `voicesUs` for all voices together, and per bus its fixed effects, the ones of its `effect` lines (`effectsUs`) and the longest block (`maxUs`).
- A recording (`.mkas`) is `head` followed by the `data` of every chunk in order. A tool asks for `next` of the last answer until `first` equals `next`, and takes the newest `head` each time. When `first` is larger than what it asked for, the chunks between are gone. One answer has at most 1 MB.
- `audio/record`, `audio/profile`, `audio/encode`, `cpu` and `progress` came with mkaudio 0.17.0; an older engine leaves them out (404 for the paths, with `{"error":"not found"}` and no `ok`).
- `output` is the chosen output preset, empty for none; the presets are the `snapshots` with `"output":true`. `intensity` is the one set, `weight` how far the snapshot is on now.
- `sends` and `effects` of a bus, in the order they play: `amount` and `on` as they are now, with the snapshots; `gain` is what a compressor or limiter turns the bus down to. The fixed effects of a bus (`compressor true`) are not in the list.
- `hdr`: a bus with a loudness window, `top` its loudest sound now in dB. A voice has `hdr` (dB) only while that turns it up or down.
- `audio/snapshot`, `audio/output` and these fields came with mkaudio 0.12.0; an older engine leaves them out (404 for the paths, with `{"error":"not found"}` and no `ok`).
- `noticeSeq` and `notices` are there only with `notices=<n>` in the request: what sounds and music did, oldest first, with `seq > n`. They are numbered and followed like the drops; start with `notices=0`. The game records from the first such request until about 5 seconds after the last one, and keeps the last 256.
- `kind` is `started`, `marker` or `ended` (`name` is the event), or `musicStarted`, `musicEnded`, `musicBar`, `musicBeat`, `musicMarker` or `musicSection` (a section begins, also again; `name` is the track); a tool skips kinds it doesn't know. `marker` comes with the two marker kinds, `section` with `musicSection`, `bar` and `beat` with `musicBar` and `musicBeat`, `reason` with the two ended kinds: `finished`, `stopped`, `cut` (while playing, for another sound) or `dropped` (never started). `late` is how many seconds before the game's update it happened.
- `spatial.surface` is the floor material the last sound with a `surface` parameter got, and `surfaceEvent` that sound. Both are empty when there was none.
- `blocked` of a voice: how much of it walls hide, 0 to 1. `listener` is the one that hears it, 0 unless the game has several. `room` (empty: outside every room) and `path` (`direct`, or `portal` when it is heard through a door or window) are there only while the scene has rooms.
- `spatial.rooms` are the names of the rooms, `spatial.portals` the openings between them: `open` 0 to 1, `a` and `b` the rooms on the two sides (empty: outside). A portal with `a` equal to `b` does nothing. `x`, `y`, `z` is its middle, `hw` and `hh` half its width and height.
- `spatial.roomBoxes`: the boxes the rooms are made of (a room may have several), with the middle and half sizes. `spatial.listeners`: who hears, by the number `listener` of a voice. For a map from above: y is up, and `yaw` (radians) turns around it, so that a box's own x axis, and the width of a portal, points to (cos yaw, 0, -sin yaw), and a listener looks to (sin yaw, 0, cos yaw). A box that is tilted as well is only told by its yaw. `spatial.spatializer` is what gives directions on headphones now, empty for plain panning; `spatial.channels` the mixed channels (2, 6 or 8).
- `clip` of a voice is what it plays now, as the events file names it, or `synth:<id>` for a sound that is made without a file. It came with mkaudio 0.18.0, and is left out while nothing is known.
- `blocked`, `listener`, `room`, `path`, and `rooms`, `portals`, `roomBoxes`, `listeners`, `spatializer` and `channels` of `spatial` came with mkaudio 0.15.0; an older engine leaves them out.
- `music`: `section` is the one that plays, empty for a track without sections. `nextSection` is there once the jump is decided, `nextIn` seconds before it; otherwise empty and 0. `playlist` is the playlist the track belongs to. `bpm` and `beats` (per bar) are those at this point of the track.
- `audio/music`, the kind `musicSection` and the fields of `music` from `section` on came with mkaudio 0.14.0; an older engine leaves them out (404 for the path, with `{"error":"not found"}` and no `ok`).
- `notices`, `noticeSeq`, `spatial.surface` and `spatial.surfaceEvent` came with mkaudio 0.13.0; an older engine ignores the query and leaves the fields out.
- `preview` is there only while a tool previews: whose it is, and the seconds until it ends by itself.

**Preview** (`audio/preview`, form body): a tool lets its unsaved edits be heard. The engine writes no file, and the file on disk always wins.

| Field | What |
|---|---|
| `session` | a random word the tool makes at each start; required |
| `text` | the whole events file, at most 4 MiB. Without it the request only keeps the preview alive (and sets the lists below) |
| `muteEvents`, `soloEvents`, `muteBuses`, `soloBuses` | names, one per line. Left out: as before; empty: none |
| `end` | `1`: back to the file on disk. Nothing happens when another session previews |

| Answer | When |
|---|---|
| 200 `{"ok":true,"events":12,"warnings":["line 4: …"]}` | taken; at most 20 warnings |
| 400 `{"ok":false,"error":"line 3: …"}` | no `session`, or the text has errors: the sound stays as it was |
| 409 | a request without `text`, and this session has no preview (any more) |
| 413 | `text` is too long: the sound stays as it was |
| 404 | an engine older than mkaudio 0.11.0: the tool has to save and call `audio/reload` |

- A preview ends 5 seconds after the last request of its session (send one every 1 to 2 seconds), when the events file on disk changes, on `audio/reload` without `clips`, and when another session sends a `text`: the last one wins, and the first gets 409. Then the file on disk is heard, and nothing is muted.
- The seconds are those of the game's updates, a slow one counting as 0.25 at most, so a loading screen doesn't end a preview.
- Sounds that are playing go on with the new values; one whose event is gone stops.
- `audio/preview`, `clips` and `preview` came with mkaudio 0.11.0. An older engine ignores `clips` and reads the events file.

### Agent service

The editor adds `agent/` for the MCP bridge (`tools/MealKit-MCP`); a game exe in a dev build serves the same paths (`build/live/game-<pid>.json`) except `play` and `stop` (409), and adds `GET agent/commands` (`{"commands":[{name,help}]}`) and `POST agent/command` (`line`, one dev command line, JSON result). The game exe answers `agent/state` with `{"mode":"play","game":true,"started","players","objects","timeline"?}` (`timeline` only `paused` and `live`; no `scene` or `tuningDirty`), reads only `path` on `agent/world` and `agent/tuning` (no `file`: `view.tuning` is not reachable) and ignores `file` on `agent/tuning/set` and `revert` and `level` on `agent/log`. It reads, runs the game and sets tuning in memory (never saved by the agent); it never changes scene objects or files. Responses are JSON; a request that can't be answered now is 409 with `{"ok":false,"error":"…"}`.

| Path | Query / body | What |
|---|---|---|
| `GET agent/state` | | `{"mode","scene","game","players","objects","tuningDirty","timeline"?}` (`timeline`: paused, viewingPast, first, live, view; while playing) |
| `GET agent/scene` | `type`, `limit` | `{"total","shown","objects":[{id,name,type,parent,position,model}]}` |
| `GET agent/world` | `path` | `WorldState` fields `{"type","count","fields":{path:text}}`, only while playing |
| `GET agent/tuning` | `path`, `file=game\|view` | the same shape for `game.tuning` (or `view.tuning`) |
| `POST agent/tuning/set` | `path`, `value`, `file=game\|view` | sets one value like the inspector (undoable, applied to the running game, unsaved; 409 for an unknown path or bad value) |
| `POST agent/tuning/revert` | `file` | back to the file's values |
| `GET agent/perf` | | latest batch: fps, frameMs, worstFrameMs, p99FrameMs, simMsPerTick, tick, drawCalls, instances |
| `GET agent/log` | `lines`, `level=warn` | `{"lines":[…]}` recent log lines |
| `POST agent/play`, `stop`, `pause`, `resume`, `step` | | run controls (`step` only while paused) |
| `POST agent/capture` | `name` | saves `<project>/build/agent/<name>.png` after the next frame, returns its path |

## Object kinds

`<project>/build/editor/kinds.txt` describes the scene object kinds of a project, so tools that edit `.scene` files without the engine
(MkRender) show the same kinds, fields and defaults as the editor. The engine writes it (`scene::writeObjectKinds`): the editor each time it
loads the game code, and `<game>_headless --write-kinds` without the editor. It is rewritten only when its text changes. Not in git (under `build/`).

```text
# MealKit object kinds (...)
@format object-kinds 1

kind point_light
label Point light
flags marker cosmetic
field range
type float
default 6
label Range (m)|gizmo=radius

kind JumpPad
label Jump pad
game
field power
type float
default 14
```

`key value` lines in blocks. `kind <name>` starts a kind (its scene file `kind` value); the keys after it belong to the kind until the first
`field`, and the keys after `field <path>` belong to that field until the next `field` or `kind`.

| Key | Of | What |
|---|---|---|
| `kind` | | kind name; built-in kinds come first, then the game's |
| `label` | kind, field | display name. A field label may end with `\|hint` parts (`gizmo=radius`) |
| `game` | kind | declared by the game (`MEALKIT_OBJECT`), not built in |
| `flags` | kind | space-separated: `marker` (position only), `area` (size only, drawn as a box), `cosmetic` (no effect on results) |
| `field` | | field path as written in scene `field` lines (`a.b`, `a[2]`) |
| `type` | field | `bool int uint float enum vec3 quat string seconds color row id text` |
| `default` | field | default value text as in scene files (missing = empty) |
| `enum` | field | value names of an `enum`, space-separated, in order from 0 |
| `flags` | field | `view` (outside the content hash), `readonly` (written by tools, shown not edited) |

Readers ignore unknown keys and types (show the field as text). Without the file a tool shows field lines as text.

## Composition systems

`<project>/build/editor/systems.txt` lists the systems a project's game code registers, so MkRender can edit `assets/game.compose`
(engine `docs/MODULES.md` "Composition") without the game's code. Written with `kinds.txt` (`scene::writeSystems`), under the same rules.

```text
@format systems 1

system objects.trigger
component
event enter
event exit

system cooldown
component
event ready
action use
field length
type float
default 1
```

`system <name>` starts a system. `component` marks one with a component. `match` (one component for the whole match) and `view` (settings only, no component) mark the two systems only the reserved kind `Match` takes; any other system goes to object kinds, and `kind <name>` (repeating) limits it to those kinds (none = any). `event <name>`, `action <name>`, `input <name>` and `output <name>` repeat
(an input can be fed from an output of the same kind: the setting `<input> @<system>.<output>`). `field <path>` lines and
their keys describe the system's settings, as under [Object kinds](#object-kinds).

## Co-edit ops

A scene edit as one line of text, and the rules that apply it to the text of a scene (`mkcontract/Coedit.h`, namespace `mkcontract::coedit`; scene "format 6"; a file of format 5 is one without the `layer`, `prefab` and `override` lines). The ops say what the result is ("this line is now that value"), not what the user did, so the same ops in the same order give the same scene text in every tool. The editor records them as it edits (its undo is built from them); a session sends them through an ordering server (see "Co-edit session").

| op | line (tab separated) | meaning |
|---|---|---|
| `set` | `set  <id or env>  <key>  <value>  [<before>]` | one line of an entity, or of the scene header (`env`). Keys: `name kind parent folder layer prefab position rotation scale model color flags`, `override <name>` (no value), `field <path>`; header: `sun sunColor sky groundColor fog hdri hdriIntensity hdriRotation`, `post <name>`. The value is the text after the key. A `field` or `override` line that isn't there yet goes last of its kind; with `<before>` N (>= 1) it goes in front of the N-th one (what an undo of an `unset` sends) |
| `unset` | `unset  <id or env>  <key>` | removes a line that may be absent: `parent folder layer prefab model`, an `override`, a `field`, `hdri` |
| `create` | `create  <id>  <before>  <block>` | a whole entity (`entity ... end`); it comes in front of entity `<before>`, 0 = last |
| `delete` | `delete  <id>` | removes an entity (that has no children) |
| `move` | `move  <id>  <before>` | the entity to the place in front of `<before>`, 0 = last (the order is the hierarchy order of the file) |
| `elem` | `elem  <id>  <key>  <how>  <index>  <value>` | one element of a list in a `field` line (tile cells, path points), so two editors changing different elements keep both. `<how>` is two characters: `s` set, `i` insert before, `d` delete, then the character the list is divided by (`" "` for cells, `";"` for points). `<index>` counts from 0; set and delete need `index < size`, insert `index <= size`; otherwise the op is dropped. The inverse of a set is a set of the old element; of an insert a delete; of a delete an insert |
| `asset` | `asset  <file>  <how>  <value>` | painted file data that is not in the scene text (brushes): `<file>` is the path as the scene field has it (`heightmap`, `splatmap`, `file`). `<how>`: `h` / `s` a rectangle of heightmap / splat samples (`"<size> <x0> <z0> <w> <h> <hex>"`, 4 / 8 hex digits per sample, so every editor writes the same values; the later op wins where two overlap), scatter `a` add (`"x y z yaw scale;..."`), `e` erase in a circle (`"cx cz radius"`), `c` clear, `r` put back at indices (`"idx x y z yaw scale;..."`), `x` remove at indices, `t` cut the last n, `k` check (`"<h|s|t> <hash>"`: the sender's hash of the file as it was before its first stroke; an editor whose file was different tells its user; it changes no data). What an undo sends is again one of these (an erase is undone by `r`, an add by `t`). The session server hands a newcomer the painted files as they are after its welcome ("Painted files of a session"); the editors must start from the same files (the size is checked when a stroke is applied, the content by the `k` hash) |
| `table` | `table  <file>  <how>  <value>` | a table or tuning file (`assets/tables/*.table`, `game.tuning`): `<file>` is its asset path. The value is parts (each escaped, joined by a tab): `o` open `[file text]` (the first editor to open a file makes it on the server, a later `o` is dropped and that editor takes the server's text), `r` replace `[file text]`, `s` set `[row, path, text]` (a path that isn't there goes last), `u` unset `[row, path]`, `i` insert a row `[row, before row, "path value" lines]` (before "" or not there = last), `d` delete `[row]`, `m` move `[row, before row]`. Row `""` is the lines outside any row (a tuning file). Rules (`TableDoc::apply`): a row, line or place that isn't there, a row id that exists or isn't letters/digits/`_-.`, and a path or text with a space or newline are dropped. The values are text; what they mean is the editor's business |

Backslash, newline, return and tab inside a part are written `\\ \n \r \t`. Lines starting with `#` and empty lines are skipped.

`Doc` holds a scene as lines and writes it back byte for byte as the tools' scene writers do (key order `id name kind parent folder layer prefab`, `override` lines, `position rotation scale model color flags`, then `field` lines in their order). `Doc::apply(op)` returns false when a rule drops the op; the rules are part of the contract, so every copy converges:

- an op on an entity that isn't there is dropped; an entity's `id` never changes; a line every entity has (`name position ...`) can't be unset;
- `set parent` to an entity that isn't there, or to the entity itself or one of its descendants, is dropped; `set parent 0` is `unset parent`;
- `create` with an id that exists (or 0) is dropped; a `parent` in its block that isn't there is left out; a `before` that isn't there means last;
- `delete` of an entity that still has children is dropped: the editor first moves them (`unset parent`) or deletes them, children first, so every op can be undone by one op;
- `move` in front of an entity that isn't there is dropped.
- `hdriIntensity` (default 1) and `hdriRotation` (default 0) always have a value and can't be unset, but the file has them only while `hdri` is there: a document without `hdri` keeps their last values and doesn't write them.

Lines only the scene editor uses (the engine keeps them and plays the scene the same without them):

- `layer <name>`: the layer the object is in; an object without the line is in its parent's layer.
- `prefab <instance> <item> <file>`: the object was placed from a prefab (or a scene, below). `<file>` is its asset path, `<item>` the object's id in that file, `<instance>` a number the objects placed together share (the id one of them got). Everything the object has is still in its own lines.
- `override <name>`: this value was changed on the object, so a new version of the prefab leaves it alone. `<name>` is a key of the entity (`position`, `color`...) or `field:<path>`; `removed:<item>` says that this object of the prefab was deleted from the instance.
- A scene placed in another scene has the same lines, with a `.scene` as `<file>`. Its top objects are under one object of the kind `group`, whose `<item>` is 4294967295 and which the smaller file doesn't have; no object of a file may have that id. The smaller scene's header isn't taken over. Scenes written by hand or by another tool need the group as well; `MkRender --update-prefabs <project>` brings the objects up to date after a smaller file changed.

An op's inverse (what undo sends): `set` back to the old value, or `unset` if the line wasn't there; `create` of an entity is `delete`; `delete` is a `create` of the entity's text in front of `Doc::nextId(id)`; `move` back in front of the old next entity.

## Co-edit session

`mkcontract/CoeditSession.h` (library `mkcontract`) and `mkcontract/CoeditNet.h` (library `mkcontract_client`, sockets). Editors that share a scene send their ops (see "Co-edit ops") to one ordering server, which numbers them and sends every op to everybody, the sender too. Each editor applies the ops in that order with the same rules, so all copies converge. An editor keeps the ops the server has not confirmed yet on top of the confirmed scene: when another editor's op comes, it takes its own unconfirmed ops off, applies the other op, and puts them on again.

Messages are one line each, parts separated by a tab, text parts written with `escapeText`:

| Editor to server | Meaning |
|---|---|
| `hello <proto> <hash> <name> <token> <clientId> <lastSeq>` | join; `hash` must be equal for every editor (editor version and object kinds), `token` is the room token (empty when the host does not ask for one). `lastSeq` empty: a new editor; a number: the editor was in this session before (same `clientId`) and got ops up to it |
| `op <cseq> <op>` | a change; `cseq` counts the editor's own ops from 1 |
| `ids` | ask for another block of ids for new objects |
| `ping` | answered with `peers`: shows the line is alive |
| `presence <text>` | where this editor is (the editor decides the text; MkRender sends its selected ids "3,7") |
| `bye` | leave |

| Server to editor | Meaning |
|---|---|
| `welcome <peer> <seq> <idStart> <idCount> <peers> <scene text>` | joined; the scene has every op up to `seq` |
| `resumed <peer> <seq> <peers>` | the answer to a `hello` with `lastSeq`: the op lines after `lastSeq` follow. The editor sends its unconfirmed ops again; the server ignores those it has (`cseq` counts per editor), their answers are in the replay |
| `presence <peer> <name> <text>` | another editor's `presence`, to everybody else and to a newcomer for those already there; not numbered, not in the log. An empty name: that editor left |
| `asset <op>` | after a `welcome`: the `asset` ops (not numbered) that bring the painted files from the start of the session to what they are now, see "Painted files of a session" |
| `table <file> <text>` | after a `welcome`: one table or tuning file as the server has it now (made by some editor's `o`), at most 256 files. Not numbered |
| `reject <reason>` | protocol, hash or token differs, or the log no longer reaches back to `lastSeq` (the last 20000 ops are kept) |
| `op <seq> <peer> <cseq> <ok> <op>` | the next op in the server's order; `ok` 0: the rules dropped it (every editor drops it the same way) |
| `ids <start> <count>` | a block of ids only this editor may use |
| `peers <n>` | how many editors are in |

`Server` is transport-agnostic (`receive(peer, line)` returns lines for peers); `net::Listener` / `net::Connection` carry the lines over TCP on 127.0.0.1, non-blocking, polled once per frame. `peer` in `welcome` and `op` is the editor's number in the session; it stays the same over a reconnect. `net::Listener::listen(port, error, lan)` listens on 127.0.0.1 only, or on every network card when `lan` is set (then use a room token, `net::roomToken()`). An op the rules drop (`delete` of an entity that still has children, `create` with a taken id...) is still numbered, with `ok` 0.

`net::Host` is the host's side of the sockets, the same for every program that hosts: a connection may send one hello of at most 64 KB within 10 seconds, one that is turned away is closed, and at most 16 wait and 64 are open at a time. A computer (IPv4 address) that sent 5 wrong room tokens is told to wait; for 60 seconds after the last one its new connections are closed at once, the right token too.

### Painted files of a session

The server does not keep every brush stroke. `PaintedFiles` (`mkcontract/CoeditPaint.h`) applies each `asset` op with the editors' rules and keeps the result, so what a newcomer gets depends on the size of the files and not on the length of the session:

- **Heightmaps and splat maps**: the painted samples, sent as `h` / `s` rectangles. The file itself is not needed for this. The `k` ops of the session come first, so a newcomer that starts from another file still tells its user; they are left out once the server has saved the file, because then both versions are around.
- **Scatter layers**: `c`, then the whole layer in `a` ops. The strokes only make sense on the layer they were made on, so the host gives the server a base reader (`Server::painted().setBaseReader`), asked at the first op on a file. Without the file, or when its hash is not the one in the first `k` op, the strokes are kept one by one until the layer is cleared; after 100000 of those newcomers are turned away until the session restarts.

The `<file>` of an `asset` or `table` op is a path inside `assets/`: relative, with no `..` part and no `:`. The server answers any other with `ok` 0, and a joiner never takes one as accepted.

### Server without an editor

`mkcoedit_server <scene file> [--port N] [--lan] [--token T] [--assets <folder>] [--save <file>] [--save-every <seconds>]` (built with the library's tests) runs the same `Server` without an editor window. The first editor's version and object kinds are the ones every other editor must have. The scene is saved to `--save` every few seconds when it changed, and at Ctrl+C. With it go the painted files and the tables that changed: into the `assets` folder that `--save` is in, or into `<--save file>.assets` when it is in none, so a copy of the scene doesn't touch the project. `--assets` is where the painted files are read from (default: the `assets` folder the scene is in). A painted file the server doesn't have, or has another version of, is not saved and the server says so on stderr; an editor has to save it. Scatter layers are written only to `.scatter` files and tables only to `.table` and `.tuning` files, because guests name the files. Editors come and go; the session goes on until the server is stopped.

## Module list

The engine's `tools\module.ps1 search -Tsv -Project <folder>` prints the project's source modules and the registry list for the editor and MkManager:
one item per line, fields separated by tabs (tabs and line breaks inside fields become spaces), UTF-8.

```text
installed <name> <version> <modified file count> <.new file count> <source> <type> <title> <summary> <tags> <icon>
module    <name> <version for this engine, or -> <newest version> <engine of that, MAJOR.MINOR or MAJOR.MINOR.PATCH> <title> <summary> <tags (space-separated)> <author> <repo> <icon>
error     <why the registry list couldn't be fetched>
```

`type` is `engine` or `source`; `title`, `summary`, `tags` and `icon` come from the module's `module.txt` (`icon` is one keyword such as `gameplay` or `audio`, blank when the module gives none;
each program picks the picture for a keyword and falls back to its tags). The columns after `<source>` on `installed` lines and `<icon>` on `module` lines came in contract 0.2;
an older engine leaves them out and readers take them as blank.

### Module icons

`icon` keywords, in `kModuleIconKeywords`: `gameplay game timer combat health ai map save ui audio render rhi camera physics net online input data asset scene debug tool editor settings loc feedback live session sim`.
`moduleIconKeyword(icon, tags, name)` picks the one to show: `icon` if it is a keyword, else the first tag that is one (not `engine`), else the name or the part before its `-`, else blank.
Each program maps keywords to its own pictures (the editor and MkManager use Fluent UI System Icons glyphs, the registry site emoji) and draws a default for blank. New keywords are added at the end.

Readers skip unknown lines and ignore extra fields, so new line kinds and columns can be added at the end.
