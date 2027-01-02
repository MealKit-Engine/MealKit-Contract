# The files of a project

What is in each file a MealKit project is made of, so that a tool, a script or a person can read and write one without the program it belongs to.
The rules every text format shares (UTF-8, `#` comments, the `@format <kind> <N>` line) are in [the contract](CONTRACT.md#text-files). Reading them is only half of it: one command
[checks them all](#checking-a-project).

**When a format changes**, this page changes in the same group of pull requests, and so does the table in `src/Formats.cpp`. A key an older reader may leave out needs no new version;
anything an older reader would get wrong does, and the new reader still takes the older files.

| Files | Format line | Newest | Read by | Edited and checked by |
|---|---|---|---|---|
| `mealkit.project` | `project` | 1 | engine, tools | MkEditor, MkManager ([keys](CONTRACT.md#project-file)) |
| [`assets/effects/*.fx`](#effects-fx) | `effect` | 2 | engine (`mkfx`) | MkFx |
| [`assets/ui/*.ui`](#screens-ui), `theme.ui` | `ui` | 1 | engine (`mkui`) | MkUI |
| `art/ui/tests/*.uitest` | `ui-test` | 1 | MkUI | MkUI ([manual](https://github.com/MealKit-Engine/MealKit-Docs/blob/main/manual/ui.md)) |
| [`assets/*.events`](#sound-events-events) | `audio-events` | 3 | engine (`mkaudio`) | MkAudio |
| [`*.table`](#tables-table), [`*.tuning`](#tuning-tuning) | `table`, `tuning` | 1 | engine | MkEditor |
| [`tests/*.scenario`](#scenarios-scenario) | none | 1 | engine | MkQA |
| [`*.rec`](#input-recordings-rec) | binary | 3 | engine | MkQA |
| [`bugreports/*.zip`, `crash/*.zip`](#report-zips) | none | 1 | MkQA, MkEditor | the game writes them |
| `*.scene`, `*.prefab`, `*.scatter` | `scene`, `prefab`, `scatter` | 6, 2, 1 | engine, MkRender | MkRender (`tool/SceneFile.h`, `tool/Prefab.h`; the lines of a scene: [co-edit ops](CONTRACT.md#co-edit-ops)) |
| [`<model or picture>.import`](#import-settings-import) | `import` | 1 | engine | MkRender |
| `*.cutscene` | `cutscene` | 2 (actors, objects, sounds, effects and subtitles on the timeline; written only when a file has any) | engine | MkEditor; [lines like a tuning file or a table](#tables-table), described in module-asset's `Cutscene.h` |
| `*.bindings`, `*.feedback`, `*.anim`, `*.compose` | the ending | 1 | engine | MkEditor; [lines like a tuning file or a table](#tables-table) |
| `*.dialogue`, `*.quest` | the ending | 1 | source modules | text editor, MkEditor |
| `assets/strings/<language>.txt` | `strings` | 1 | engine | `<key> = <text>` lines |
| `profiles/*.profile`, `qa/settings.txt` | `profile`, `qa-settings` | 1 | MkEditor, MkQA | `key value` lines |

In the descriptions below `<x>` stands for a value, `[x]` for one that may be left out, `a|b` for a choice, and `...` for more of the same. Numbers use `.` and no thousands separators,
whatever the language of the PC. A path is one below `assets` with `/`. "Left out with a message" means the reader goes on with the rest of the file; the check command counts
such a line as an error.

## Import settings (`.import`)

A text file next to a model or a picture, named after it (`models/crate.glb.import`). Without one the file is imported as it is. Every line may be left out:

```
@format import 1
collision box                      hull (default) | box | sphere | capsule | mesh | none
box <x y z> <size x y z> [<rotation x y z>]     shapes placed by hand, which replace the choice above
sphere <x y z> <radius>
capsule <x y z> <radius> <height> [<rotation x y z>]
scale <factor>                     multiplies every length of a model, 0.001..1000
lods off                           no simpler versions of a model for far away
texturesize <pixels>               textures at most this wide and high, 64..16384 (the one line a picture can have)
attach <name> <x y z> <rotation x y z> <joint>  a named place on a joint; the joint's name is the rest of the line
animations <file>                  a model whose clips this one plays too: a path below assets, the rest of the line; up to 64 such lines
material <file.material> <material name>        one material of the model (its name is the rest of the line) is drawn with that material instance, the others stay
```

Lengths are meters after the scale, rotations degrees. Renaming or moving the model or picture takes the file along.

## Effects (`.fx`)

`assets/effects/<name>.fx`; the name is what the game plays. Lines before the first `emitter` are about the whole effect, the ones after an `emitter` about that one. There is no end line,
and the indent means nothing.

```text
# MealKit effect
@format effect 2
param power 1 0 3
priority 2
emitter sparks
  count 40 * power
  size 0 0.1, 0.3 0.4 smooth, 1 0
  gravity 4 | 9
  color 0 #FFF0C0, 1 #FF501400
emitter puffs
  from sparks
  when collision
```

| Line of the effect | What |
|---|---|
| `param <name> <default> [<min> <max>]` | a number a game sets by name, with the range of its slider. With `#RRGGBB[AA]` as the default it is a color |
| `priority <n>`, `cap <n>`, `reach <full> <none>` | what goes first when there is too much, how many play at once, and the distances (m) from which it has fewer particles and none |
| `tags <word> ...` | for the tool's list only |
| `base <effect>` | starts as another effect: the blocks change its emitters of the same name, or add new ones |
| `drop <emitter>`, `order <emitter> ...` | with a base: leaves one out; the drawing order |

A field that isn't written has its default. Kinds of values:

- **Number, vector** `<x> <y> <z>`, **choice** (one of the words), **text** (the rest of the line).
- **Curve**: `<value>`, or points over the particle's life `<place 0..1> <value> [linear|smooth|in|out|hold], ...` in rising order. The word says how it goes on to the next point.
  `<curve> | <curve>`: each particle has its own fixed mix of the two.
- **Gradient**: a curve of `#RRGGBB[AA]`.
- `<value> * <param>` multiplies a number, curve or gradient by a parameter (a gradient also by a color).

| Fields of an emitter | |
|---|---|
| Emission | `from` (another emitter), `when birth\|death\|collision`, `gpu no\|yes`, `count`, `delay`, `rate`, `bursts <s> <count>, ...`, `distance`, `duration`, `loop no\|yes`, `prewarm`, `lifetime`, `lifetimeRandom`, `shape sphere\|cone\|box\|ring\|edge\|mesh`, `radius`, `shapeSize` (vector), `shapeMesh`, `direction` (vector), `spread` |
| Motion | `speed`, `speedRandom`, `gravity` (curve), `drag` (curve), `space world\|local`, `inherit`, `wind` (vector), `vortex`, `attract`, `attractTo` (vector), `noise`, `noiseSize`, `noiseSpeed`, `collide none\|floor\|world`, `floor`, `bounce`, `friction`, `hitLoss` |
| Look | `draw sprite\|stretched\|ribbon\|beam\|mesh\|distortion`, `stretch`, `beamTo` (vector), `beamNoise`, `beamParts`, `model`, `distort`, `distortRing`, `distortWobble`, `texture`, `columns`, `rows`, `fps`, `frameBlend no\|yes`, `frameStart first\|random`, `pictureLength`, `lit no\|yes`, `shader`, `size` (curve), `color` (gradient), `softness`, `softDepth`, `spin` (curve), `upright no\|yes`, `blend add\|alpha\|multiply`, `sort birth\|distance`, `light`, `lightRange` |

What each does, with its unit: `fields()` in MkFx's `src/Effect.cpp`; the defaults: `Emitter` in `mkfx/Effect.h`. A line with an unknown field or a bad value is left out with a message.
**Format 1** (still read) has one emitter, its fields without a block, and `sizeStart`, `sizeKeys`, `sizeEnd`, `colorStart`, `colorKeys`, `colorEnd` for the curves of today.

## Screens (`.ui`)

One screen, or one component for others, in `assets/ui`. Lines are nested blocks; words are split at blanks.

```text
file      = { style | animate | param | event | slot-lines of a component } board
board     = "board" <name> <width> <height> { board line | property | node } "end"
node      = ("frame" | "text" | "image") <name> { property | node } "end"
          | "use" <name> <component.ui> { property | "set" <child> <property ...> | node for a slot } "end"
style     = "style" <name> { property } "end"
animate   = "animate" <name> { "duration" | "easing" | "loop" | "delay" | "key" | "path" | "event" | "onEnd" line } "end"
property  = <keyword> <value> ...
          | "on" <state> <property>          state: hover pressed focus disabled checked invalid show hide dragged drop
          | "when" {field} [<op> <value>] <property>     op: == != < <= > >=
          | "at" <shape> <property>          shape: portrait landscape ultrawide, aspect|width|height|dpi <op> <number>, device <kind>
```

- Sizes are in units of the board. A size is a number, `hug` or `fill`; a color is `#RRGGBB[AA]` or a theme name `$name`; `{field}` is a value of the game.
- Layers from low to high: the styles a style is made of, the style, later styles on the same line, the node's own lines. A later line of the same property replaces the earlier one
  (`shadow` lines as a set, `span` for each tag, `on` and `when` for each state and property).
- Easings: a name (`linear`, `easeOut`, ...), `bezier(<x>,<y>,<x>,<y>)`, `spring(<swings>)` or `steps(<count>)`, without blanks.
- `sound <press|focus|open|close|change|refuse> <event>` in a node plays a sound event at that moment (`-`: none). In `theme.ui` it is what every widget does that says nothing itself.

`theme.ui` has no board. Its lines: `color <name> #RRGGBB[AA]`, `number <name> <value>`, `paint <name> <fill ...>`, `shadow <name> <shadow ...>`, `font <name> <file>`,
`fonts <language> <file> ...` (what a language takes missing characters from first), `image <name> <file>`, `map <name> <value> <text>`, `sound ...`, and `style` and `animate` blocks.

Every property with its values is in the manual ([Game UI](https://github.com/MealKit-Engine/MealKit-Docs/blob/main/manual/ui.md)); the reader's list is `kPropertyNames` in MkUI's
`src/Document.cpp`. An unknown keyword is left out with a message that names the closest one. A file that starts with `# MealKit UI exported from Penpot` is written by the plugin:
change it there.

## Sound events (`.events`)

The game reads `assets/sounds.events`. A header line opens a block that goes on to the next header; there is no end line.

| Block | What |
|---|---|
| `material <name> volume <v> lowpass <Hz>` | one line, before all blocks: what a wall of it lets through |
| `mixbus <name>` | an output bus (`bus` is the key that sends an event to one) |
| `preset <name>`, `event <name>` | an event, and what others start from (`base <preset>`). Presets come first |
| `snapshot <name>` | bus values that fade in together: `fade`, `priority`, `output true`, `volume <bus> <v>`, `lowpass <bus> <Hz>`, `set <bus> <what> <value>` |
| `music <name>` | stems with sections, or a playlist (`tracks`) |

```text
@format audio-events 3
event step
clips sounds/step_1.wav sounds/step_2.wav
volumeRandom 0.1
bus sfx
parameter surface
surface.state grass 0
clip wood sounds/wood.wav
wood.when wood
```

- `<key> <value>` sets a value of the block. Not written: the default, or what the preset has. Yes and no are `true` and `false`.
- An event is made of **parts**. `parameter|modulator|curve|clip|group|track|marker|synth|effect|send ...` declares one, and `<id>.<key> <value>` sets it, wherever the two stand in the
  block. Ids are letters, digits, `_` and `-`, each once in the event. `none <kind>` drops the parts a preset has of a kind.
- `clips` is a list with blanks between, so a name with a blank needs `clip <id> <path>`, where the path is the rest of the line.
- `if <parameter> =|!=|<|<=|>|>= <value> [and ...]` is a condition, `cue <seconds> <text key> [<language>]` a subtitle later in the clip.
- A line with a word that isn't known is left out whole, with a message.

| Keys of an event | |
|---|---|
| What plays | `clips`, `weights`, `container random\|switch\|blend\|sequence\|shuffle\|layer`, `loop`, `loopStart`, `stream`, `delay`, `delayRandom`, `repeatMin`, `repeatMax`, `fadeIn`, `fadeOut`, `param`, `paramMin`, `paramMax` |
| How it sounds | `volume`, `volumeRandom`, `pitch`, `pitchRandom`, `volumeAtMin`, `volumeAtMax`, `pitchAtMin`, `pitchAtMax`, `lowpassAtMin`, `lowpassAtMax`, `loudness`, `bus`, `send`, `effect` |
| Where | `spatial`, `minDistance`, `maxDistance`, `falloff linear\|inverse\|squared`, `doppler`, `size`, `coneInner`, `coneOuter`, `coneVolume`, `coneLowpass`, `occlusionVolume`, `occlusionLowpass`, `scatterMin`, `scatterMax`, `scatterHeight` |
| How many | `maxInstances`, `steal oldest\|quietest\|none`, `priority`, `cooldown` |
| Dialogue | `subtitle`, `subtitleSeconds`, `dialogue`, `speaker`, `mouth`, `lineWait` |
| Packing, lists | `bank`, `compress auto\|none\|vorbis <1..10>\|opus <16..256>`, `folder`, `tag`, `color` |

Music with sections, effects and their keys, and synths: the comment of `mkaudio/Events.h`, with an example of every line. A writer writes version 2 while nothing in the file needs 3.
Version 1 and 2 are read as they are.

## Tables (`.table`)

Rows of one type of the game's code (`MEALKIT_TABLE`), in `assets/tables`.

```text
# MealKit table (BodyKind)
@format table 1

row light
speedScale 1.15
size 0.28 0.64
drops[0].item coin
```

- `row <id>` starts a row. An id is letters, digits, `_`, `-` and `.`. Rows keep their order: the place in the file is the number of the row. A second row with an id is left out with a message.
- `<path> <value>` sets a field: a name, `a.b` for a field inside, `a[2]` for one of an array. The value is the rest of the line. A field that isn't written has the default of the code.
- Values: a number, `true`/`false`, the name of an enum value, `<x> <y> <z>`, `#RRGGBB[AA]`, a time in seconds, the id of a row of another table, or text (no blanks at its ends, one line).
- The path decides, not the place: when a path stands twice in a row, the later line counts.

Which fields there are is known to the game's code only. So the check needs the game built for the editor, and says so when it isn't.

## Tuning (`.tuning`)

The `<path> <value>` lines of a table without rows: `assets/game.tuning` for the rules of the game (part of what players of a match must have the same) and `assets/view.tuning` for what only
looks different.

## Scenarios (`.scenario`)

A test of the game's rules, played without a picture by `MkQA`, the editor's runner or `<game> --test <file>`. In `tests`. It has **no format line**: the reader refuses one.

| Line | What |
|---|---|
| `seed <n>` | of the world (1) |
| `scene <asset>` | instead of the project's start scene |
| `inputs <file.rec>` | the [recording](#input-recordings-rec) that is played, beside the scenario. Without it the game's own bot plays |
| `ticks <n>` | how long (the last `tick` line, or the whole recording) |
| `tick <n>\|<seconds>s <path> <op> <value>` | what must hold after that tick. `<path>` is a field of the state (`slots[0].falls`), `<op>` is `==`, `!=` (any value, written as in a table) or `<`, `<=`, `>`, `>=` (numbers) |

A file without a `tick` line fails, except with `--update-expected`, which writes the lines from what the run gives.

## Input recordings (`.rec`)

What every player did in each tick of a match: enough to play it again on the same version of the game. Binary, little endian, without padding.

| Bytes | Header |
|---|---|
| 8 | `MKINPUT1` |
| 4 | version: 3 (2 has no loadouts, 1 has no commands either) |
| 4 | players, 1 to 8 |
| 8 | seed |
| 4 | match data of the game |
| 4 | 0 |
| 8 | content hash: the data the match was played with |
| for each player: 1 + n | from version 3: the size (at most 128) and the bytes of the loadout |

Then for each tick until the file ends:

| Bytes | Tick |
|---|---|
| 8 for each player | the inputs, as the game packs them |
| 2 + n | from version 2: the size (at most 256) and the bytes of the confirmed commands |
| 8 | hash of the state after the tick |

A file that ends inside a tick is a match that was cut off: the ticks before it count. The reader must not trust a size it reads: a tick whose size goes past the end of the file, or past
the limit, ends the recording.

## Report zips

The game writes them into its user folder: `bugreports/<YYYY-MM-DD_HH-MM[-n]>.zip` when a player sends a report, `crash/<...>.zip` at the start after a crash. MkQA collects both.

| File | Bug | Crash | What |
|---|---|---|---|
| `info.txt` | yes | yes | below |
| `log.txt` | yes | yes | the last lines of the log |
| `screenshot.png` | if there is one | | |
| `replay.rec` | in a match | in a match | the [recording](#input-recordings-rec) up to that moment |
| `build.txt` | exported games | | what Export wrote beside the game |
| `crash.txt` | | yes | the reason and the calls. A zip with this file is a crash report |
| `crash.dmp` | | Windows | minidump |

`info.txt` starts with a comment line (`# MealKit bug report` or `# MealKit crash report`), then has `<key> = <value>` lines: `engine`, `gameVersion`, `commit`, `simulation` and
`contentHash` (hexadecimal), `determinismGroup`, `scene`, `tuning`, `cpu`, `note` (what the player wrote, on one line), `tick`, `players`, `localPlayer`. Unknown keys are kept and shown.
A zip packed again with its files in a folder is read too. Whoever opens one treats it as a file from a stranger: sizes in the zip are checked before memory is taken for them.

## Checking a project

```
MkQA --check --project <folder>
```

looks at every file in the table above: first what `mkcontract/Formats.h` can say about any of them (text that isn't UTF-8, the markers of an unfinished merge, a format line that is
broken, of another kind or newer), then what each installed tool finds in its own ([`--check-files`](CONTRACT.md#checking-files)). Exit code 1 when there is an error.

Every reader of these formats is also run on broken input: [Fuzzing](CONTRACT.md#fuzzing).
