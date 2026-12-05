# Forge, stage 2: as built

Stage 2 adds a palette, deleting, copying, locking and saving to the Forge, and lets Glovebox read what the Forge
saves. This file says how it is built, what the messages hold, the controls, the strings and the test results. It
follows [forge.md](forge.md) and [forge-stage1.md](forge-stage1.md).

Terms used here, beside those of stage 1:

- **Ref**: the number that names an object in an event. Its top 4 bits are the kind. Its low 12 bits are the
  object's index.
- **State**: what the Forge did to an object: locked, deleted, added, edited.
- **What**: the number that names a thing to add. Its top 4 bits are the kind. Its low 12 bits are the place in the
  level's object banks (a platform) or the type (an enemy, a garib, a pick-up).
- **Token**: one command of a level file: 2 bytes for its number, then its fields.

## What the build does

- A palette adds platforms, enemies, garibs and pick-ups from what the level's banks hold. It stays open after an
  add.
- The picked object can be copied, deleted and locked.
- Each player's undo and redo cover adds and deletes.
- Save writes the level as a g64coopdx level pack. The host plays it with `--pack` or the PACK bar.
- Glovebox's Import XML dialog reads a `.lev` file, such as a saved pack's `level.lev`.
- The edit view no longer draws the game's counts (health, lives, garibs).
- The hash that machines compare holds the Forge's own state.

## Refs that stay

Stage 1 named an object by its place in the game's list. The game's lists change while a level runs:

| List | Change |
| --- | --- |
| Platforms | A broken platform is taken out (`KillPlatform`) |
| Pick-ups | A new one goes to the list's head (`AddCollectable`). A taken one is freed (`SubCollectable`) |
| Garibs | A beaten enemy's garib is put into a group in the middle of the list (`enemy.c`) |

A place in the list then named another object. Locks, the host's versions and each player's history are kept by
ref, so a ref must stay with its object.

- A platform, a garib and a pick-up get their ref when the game puts them in its list: the count of those made
  before them in the level. Hooks in `AddPlatform`, `AddGarib` and `AddCollectable` give it. `SubPlatform` and
  `SubCollectable` end it. A ref is never given twice in a level.
- An enemy's ref is its place in the game's table, which never changes.
- At most 2,048 objects of each kind have a ref (`G64_FORGE_SLOTS`). The game's largest level has about 150
  platforms.
- The tables lie outside the game's memory, with the game's other variables: a savestate holds them. A pointer in
  them is an offset in the game's memory.
- The parser also notes, for each object, the offset of the token that made it (`fileAt`). The save uses it.

## Adding

An added object is made from the level file's own tokens, read by the parser's own handlers.

- `G64ForgeTokens` writes the tokens of one object:

  | Kind | Tokens |
  | --- | --- |
  | Platform | PLATFORM (the object's id and name), a LANDROT if it is turned, POS |
  | Enemy | ENEMY (type, tag 0, place, turn), one NORMAL_INSTRUCTION (rest, with no end), END_ENEMY |
  | Garib | GARIBGROUP (tag 0, there from the start), GARIB (place, type) |
  | Pick-up | PICKUP (type, both times 300, place) |

- `G64ForgeAdd` reads them with `G64ParseObject` (`parse.c`), which takes only these tokens and runs the parser's
  own checks on each. Then it does for the new object what the parser does after a whole file: a platform gets the
  flag for one that stands still, and a garib its height over the ground and its group's middle.
- The same function writes an added object's tokens into a saved level. The saved level then makes the object as
  the add made it.
- Each machine reads the same tokens with the same heap, so each makes the same object. A rollback loads the state
  before the add and reads them again.

### Checks before an add

`G64ForgeCanAdd` runs before every add, and the add is refused when it fails. Nothing is made then.

| Check | Limit |
| --- | --- |
| The heap | 4 MiB stay free after the add, as the parser asks of a level file |
| The block list | 64 blocks stay free (`JallocFreeBlocks`) |
| The parser's blocks | The level's file with every add would still be read to its end. The parser stops a file at block 1,100 (`G64_PARSE_BLOCKS`) |
| A platform's model | In the level's banks, with a mesh of 1 to 2,000 faces, and every sprite's texture there |
| An enemy | Its type is on the list of plain enemies, its model is in the banks, and the level has fewer than 30 enemies |
| A garib | Its type is 0 to 3, and its picture is loaded |
| A pick-up | Its type is one the parser makes (not 7 or 9), its model is in the banks, and the level has fewer than 128 |
| Refs | Fewer than 2,048 objects of the kind were made |

The lookups never use the game's `FindObject` with its "vital" flag: a missing object would end the level for
everyone.

The palette (`G64ForgePalette`) lists only what is in the banks, and marks each row with whether it fits now. The
window shows a row that doesn't fit dim, with a red dot. An add that the game refuses shows a red cross beside
**Add** for two seconds.

### Plain enemies

An enemy can be added, copied and deleted only when its type is one that the game's ordinary levels place
(`enemy_plain` in `g64forge.c`): 35 of the 59 types. The others belong to one level: a boss and its parts, the
hub's chicken, the evil glove, the robots. Their code reads that level's own objects, and a level without them
crashed the game on every machine. A boss level ends when its enemies are gone. `G64ForgeCanAdd` and
`G64ForgeDelete` refuse the other types, whatever a message asks for.

### The parser's blocks

A saved level makes every added object again while its file is read. The parser stops a file once the game's list
of memory blocks reaches block 1,100. The Forge counts the level's last static block when its file was read
(`G64ForgeParsed`), and the calls of `JallocAlloc` that each add made (`g64JallocCalls`). An add is refused when the
sum, with room for one more object, reaches the parser's limit. `G64ForgeSaveFits` gives the same answer for a save.
Pirates 3 takes 177 more platforms.

### The pirates' bonus level

The pirates' bonus level gives each platform a shadow in its first frame and draws each platform's shadow in every
frame (`DoPiratesBonus`, `shadow.c`). An added platform had none, and the draw read a null pointer. An add in that
level now gives the platform its shadow as the level does.

### The palette's platforms

The level's banks hold every model of the level. The list of platforms (`palette_platforms`):

- starts with the models that the level file's own platforms use;
- then holds the banks' other models, the small ones before the large ones;
- leaves out a model that the game finds by a name of its own (an enemy, a pick-up, a bullet, the sheet that fades
  the picture; `G64GameObjectIds`), and a model that the level uses as ground, background, water or a cameo.

Each row has a size class, 0 to 3, from the farthest corner of the model's mesh. Pirates 3 lists 30 models, where
it listed 86.

### Where an add stands

`G64ForgeGround` walks a way in steps of 10 units and finds where it goes down through a floor, with the game's own
look for the floor below a point (`Altitude`). The window asks it for the way from the camera along the view's
middle, up to 1,500 units, and for the way from the picked object's edge to the place beside it. The new object
stands on the floor that the way met. Without one it stands at the way's end: 300 units ahead with nothing picked,
and at most 60 units below the camera. A place under one of the level's waters is raised over it. The function only
reads, on the view's copy of the game. The place travels in the add's message.

- The way beside a picked object starts at the object's edge. The object's own faces are a floor too, and a way
  from its middle put the copy on top of it.
- Some seas are only drawn: Pirates 3 has no water in the game's list, and nothing to stand on under its sea. The
  rule of 60 units keeps an add over such a sea in sight.

### Levels without edit mode

The game's opening and closing scenes (levels 46 and 47) run by a count of frames. A frame of the count makes
objects that a later frame reads. A parked player held the opening in its level past frame 860, where the scene
read a bullet that was not there, and the program stopped. `G64ForgePark` and `G64ForgeCanPark` refuse these two
levels. The sweep found it.

## Deleting

A deleted object stays in the game's lists and in memory, with its ref. An undo brings back the same object.

| Kind | Delete | Restore |
| --- | --- | --- |
| Platform | Taken out of everything that points at it, as `KillPlatform` does before it frees one (`G64PlatformDetach`). Out of the draw list (`SubActor`). The flag that the collision leaves out is set. Its faces stay | The flag is cleared, the actor is drawn again, and a moving platform's faces are built again |
| Enemy | Its sounds stop. Out of the draw and collision lists. Not active. An enemy that leaves a garib no longer counts as one | It starts again at its home, as after a restart (`RestartEnemy`) |
| Garib | Its sprite is taken out. Not active. It no longer counts | Active, drawn and counted again, at its height over the ground |
| Pick-up | Out of the draw list. Not active | Drawn and active again |

- Only what stage 1 lets a player move can be deleted. A platform with a tag can't: a puzzle may name it.
- An exit can't be deleted. The game's exits take players out whether they are drawn or not, and the hub's wells
  have a second exit at the same place that no edit can change.
- An enemy that holds a glove or a ball can't be deleted. Neither can an enemy that is not a plain one ("Plain
  enemies" above).
- A restart of the level's enemies, a puzzle that adds an enemy and a puzzle that drops a group of garibs leave
  deleted ones out.

## Locking

A lock is a bit of the object's state in the game. `G64ForgeMove`, `G64ForgeTurn` and `G64ForgeDelete` refuse a
locked object. Any player in edit mode can lock and unlock. A lock is not a step of a history, and it is not saved.

## The messages (protocol 18)

All numbers are little-endian. The forge message and the event keep stage 1's layout. Five ops are new.

**forge** `0x06`, player to host: type, instance (u8), seq (u16), op (u8), flags (u8), expect (u16), then:

| Op | Fields | Bytes in all |
| --- | --- | --- |
| 1 enter | none | 8 |
| 2 leave | x, y, z (f32) | 20 |
| 3 move | ref (u16), x, y, z (f32) | 22 |
| 4 turn | ref (u16), qy, qw, yaw (f32) | 22 |
| 5 add | what (u16), x, y, z (f32) | 22 |
| 6 delete | ref (u16) | 10 |
| 7 restore | ref (u16) | 10 |
| 8 lock | ref (u16) | 10 |
| 9 unlock | ref (u16) | 10 |

**forgeack** `0x07`, host to player: type, instance (u8), seq (u16), result (u8), version (u16), ref (u16). 9 bytes.
`ref` is the object that an add made, else 0.

**Edit event** `0x05`: type, the op in the high 4 bits and the player in the low 4, then the op's fields. At most 16
bytes.

What is checked, on the player's machine before it sends, by the host's parser, and by the game:

- The op is 1 to 9, and the length is the op's own.
- The kind in a ref or a what is below 4.
- Every float is a finite number, and a place is within 100,000 on each axis.
- The undo flag goes only with a move, a turn, a delete or a restore. Only an undo names a version.
- An add, a delete, a restore, a lock and an unlock come only from a player whose enter the game carried out.
- The game checks the index again: an add's against the banks, a ref against the objects that have one.

### Undo and redo

| Step | Undo sends | Redo sends |
| --- | --- | --- |
| Move, turn | The same op with the values before | The same op with the values after |
| Add | Delete of the object the add made | Restore of it |
| Delete | Restore | Delete |

- The host counts a version for each object. A move, a turn, a delete and a restore add 1. An added object starts
  at 1. An undo or a redo names the version it was made against, and the host refuses it when another player's
  edit came after.
- An edit that the game didn't carry out takes its version back, as in stage 1.
- An add that the game refused leaves no step.
- An add's step names no object until the host's answer names the one that the game made. Before, the step held
  what to make in the object's place, and the answer about another object with that number marked it as changed.
- The undo or redo of a step on a locked object is not sent, and the step stays. The window reads the lock in the
  game. When the lock comes between the press and the game's frame, the game does nothing and the host answers
  "nothing done": the step stays then too (`g64_forge_client_forget` ends a step whose object is gone). A step
  leaves the history only when another player changed its object, or when the host refused the message.

## The hash

`G64ForgeHash` is a number of the Forge's own state: the parked players' bits, and each object's state. The compared
hash holds it in its high half (`game_hash` in `src/rollback/engine_game.c`). It is 0 while nobody is parked and no
edit was made, and the compared hash is then as it was without the Forge.

The test reads the number before any edit (0), after a park (not 0), and after a lock, a delete, a restore and an
add on one machine alone: each gives another number.

## Saving

`src/client/forgelev.c` writes the level file. `forge_save` in `src/client/netplay.c` makes the pack.

- The base is the level's own file: the session's pack's `level.lev` in the pack's level, else the ROM's level
  file. The level is the one that the game runs (`G64Level`): a bonus level's game goes on to another level by
  itself.
- The writer changes only what an edit changed:

  | Object | Change in the file |
  | --- | --- |
  | Moved platform | Its POS token's place; for a platform on a path, every POINT shifted. One without a place gets a POS |
  | Turned platform | A LANDROT token after its PLATFORM token, or new numbers in the one that is there |
  | Moved or turned enemy | The place and the turn in its ENEMY token. An enemy without a start turn keeps none |
  | Moved garib, pick-up | The place in its own token |
  | Deleted platform | Its PLATFORM token and every token that follows for it, up to the next platform |
  | Deleted enemy | Its ENEMY token and its instructions |
  | Deleted garib, pick-up | Its own token |
  | Added object | Its tokens before the end token |

- A level without edits comes back with the same bytes.
- Objects that the game changed by itself are written as the level's file has them.
- The writer fails when an edited object names no token of its kind, when two objects name one token, when a place
  is no number, or when a deleted platform's token decides what a later token means. The result must pass the
  structure check (`levcheck.h`).
- The save is refused when the parser would stop the level's file ("The parser's blocks" above).
- The pack then passes the check for packs from a host, and the check of the level's object ids against the
  level's banks.
- The save reads the game's own state, before the view shows the picked object where the player holds it. A picked
  object that no edit changed is saved as the file has it.
- The pack goes to `packs/forge-NAME` in the program's folder for settings, which the PACK bar lists. Each file is
  written beside its place and then moved there.
- The session's script and models go with the level.

### A turned platform in a level file

The original parser gave every LANDROT token to the last landscape piece. A level file could not say that a
platform is turned. g64coopdx's parser now gives a LANDROT that follows a platform's token to that platform, before
the token that builds its collision (`ParseTokenPlatformTurn`). A scan of the ROM's 48 levels found no LANDROT or
LANDSCALE after a platform, and `make regress` shows 0 differences.

### A saved level of the game never travels

g64coopdx never sends game data over the network. A level saved from one of the game's own levels holds most of
that level. `g64_pack_rom_derived` finds such a file, and `g64_pack_may_send` refuses it: the host does not send the
pack to a joiner. It plays on the machine that has it. A pack saved from a pack that holds no game data, such as
the sample pack, travels as before.

The rule counts the ROM level's tokens that place something and that the file holds byte for byte:

| The ROM's level | The file is made from it when it holds |
| --- | --- |
| Any | 16 of its tokens or more (`G64_PACK_DERIVED_MIN`) |
| One with few tokens (levels 46 and 47 have 10 and 12) | 3 of its tokens or more, and a third of them or more |

What else the file holds does not count. The first rule also asked that the shared tokens were half of the file's
own: 786 added objects then made Pirates 3 a level that could be sent. The sample pack shares 2 tokens with most
levels of the ROM, and 7 at most with 500 garibs added.

On HOST GAME, a pack that never travels has its name in orange on the PACK bar, and START is gray. SOLO plays it,
and starts in its level. `--pack` on the command line still hosts with it: a joiner who has the same folder plays,
and any other joiner is refused.

## Glovebox

- `level::lev_xml` turns a level file into XML. It reads a LANDROT after a platform as the platform's turn
  (`level::disassemble_forge`).
- The Import XML dialog takes a `.lev` file and runs its checks on that XML.
- `gbtool levxml FILE-OR-PACK-FOLDER` prints the XML.
- Glovebox's Export level pack writes a turned platform back as the Forge wrote it: a LANDROT right after the
  PLATFORM token, with 0, the turn in radians, 0. It refuses a platform tilted about X or Z, and a turned platform
  that spins, rocks or has a parent (Glovebox's docs/technical.md, "Level packs for g64coopdx").

## Controls

Stage 1's controls stay. These are new.

| Action | Two-stick pad | Keyboard and mouse |
| --- | --- | --- |
| Open or close the palette | Click the right stick; B closes it | F, or **Add** in the panel; Esc closes it |
| The palette's kind | D-pad left, right | Left, Right, or click the kind's picture |
| The palette's row | D-pad up, down | Up, Down |
| Add the chosen thing | A | Enter, or click the row |
| Add a copy of the picked object | Y, with the palette open | C, or **Copy** |
| Delete the picked object | X, with the palette open | Delete, or **Delete** |
| Lock or unlock the picked object | Click the left stick, with the palette closed | L, or **Lock** |
| Save | Hold LB and RB together for one second, with the palette open | Ctrl+S, or **Save** |

- With the palette open, the pad's D-pad, A, B, X and Y belong to the palette. Undo, redo, the orbit's distance,
  snap, reset and the turn wait until it is closed.
- The palette stays open after an add. F, B or Esc closes it.
- Esc ends the typing in a field first, then closes the palette, and only then opens the menu.
- The pad's save is a hold of both bumpers. With the palette open the bumpers turn nothing, and the two together
  fly nowhere. A click of the left stick with the palette open does nothing.
- An added object stands beside the picked object, to the camera's right. With nothing picked it stands where the
  middle of the view meets the ground, or 300 units ahead of the camera. It is picked at once, and the orbit backs
  out until the camera is outside the model.
- A copy takes its model's kind, type and turn.
- Enter and the arrows give the game no button while the palette is open.
- While a field of the panel has the keyboard, no key is the game's, the menu's or the chat's.

What the window shows:

- The palette's four tabs are the kinds' pictures. The open tab has an orange frame.
- A row that doesn't fit now is dim, with a red dot.
- The platforms' rows: the models of the level's own platforms, a line, then the banks' other models. One to four
  small blocks at a row's right show the model's size. The list is up to 16 rows tall.
- A red cross for two seconds beside the button that was refused: **Add**, **Copy**, **Delete** or **Lock**. A
  refused delete leaves the object picked. **Copy** is dim while a copy would not fit.
- A red cross beside **Undo** and **Redo**, and a red ring round the object: an undo or a redo was refused.
- A yellow padlock beside the picked object's name, and a yellow **Lock** button: a player locked it. A small
  padlock in the kind's color marks a locked object in the picture.
- A green check mark beside **Save** for two seconds: the pack was written. A red cross: it wasn't.
- An orange sheet with an arrow down onto it, beside **Save**: a saved pack has this name, and a save writes over
  it.
- With a pad, each row shows its button. **Save** shows LB, RB and a ring that fills while they are held.
- The marks of objects are drawn inside the picture only, and not under the panel.

## Strings

New strings of the Forge's panel:

- Buttons and labels: "Add", "Copy", "Delete", "Lock", "Save", "Name".
- The pad's marks: "RS", "LS", "A", "B". ("X", "Y", "LB" and "RB" were there.)
- The garibs' types, in the palette and as a picked garib's name: "Garib", "Bang", "Extra life", "Mad garib".
- The pick-ups' types: "Stun", "Death", "Frog", "Suction", "Hercules", "Speed up", "Rotor blades", "Bowling ball",
  "Power ball", "Ball bearing", "Beach ball", "Snowball", "Crystal ball", "Boomerang ball", "Vanish ball".
- The save's first name: "Forge" and the level's name, such as "Forge Atlantis 1".

The palette's platforms show their models' names from the player's ROM, and its enemies the names of stage 1.

Icons, not strings: the four kinds' pictures as tabs, the red dot, the red cross, the green check mark, the yellow
padlock, the D-pad with two arms lit, the size blocks, the line in the platforms' list, the orange sheet with an
arrow, the ring that fills, the orange name and the gray START on HOST GAME.

Glovebox's Import XML dialog, changed texts:

- The file filter "Level XML or .lev".
- "or drop an .xml or .lev file on the window"
- New: "The level file couldn't be read: " and the reader's message.

The dialog's first paragraph reads as before stage 2.

After the second verification no string was added to a window. One was removed: the Esc menu's line "Esc: close the
menu. The game goes on for everyone." (g64coopdx's, from before the Forge). The mark "LS" no longer stands beside
**Save**: "LB" and "RB" do. Scripts have one more function, `game.level_garibs()`.

The log lines, for tests only: `forge: palette open`, `forge: palette closed`, `forge: add WHAT at X Y Z`,
`forge: added REF`, `forge: copy REF at X Y Z`, `forge: delete REF`, `forge: OP REF done`, `forge: OP refused (N)`,
`forge: add refused here`, `forge: copy refused here`, `forge: delete refused here`,
`forge: saved "NAME" to DIR (N changes, M bytes)`, `forge: not saved: WHY`, `forge: undo refused here: REF is locked`,
`forge: redo refused here: REF is locked`, and with `G64_TEST_FORGE_PANEL` set, `forge: name field at X Y`.

## Test results

Run on 2 December 2026, on Linux, with the ROM, after the fixes of the second verification.

| Test | Result |
| --- | --- |
| `make regress` | 0 of 49 runs differ from the baseline |
| `make test` | All pass. `forge_test`: 68 checks. `forgelev_test`: 13 checks |
| `build/tests/forge ROM` (`make forge`, the Linux part) | 119 checks pass |
| Its stage 2 run, two players and a late joiner | 2,990 frames confirmed by each of 3 players, 0 desyncs, 0 hash mismatches |
| Its save run | 48 of 48 levels come back with the same bytes. Pirates 3 with 11 changes is written, passes the checks, plays from the saved file with every object where the edits left it, and comes back the same when saved again |
| Its safety run | The hub's chicken and the evil glove are not offered, and an add of one sent to the host does nothing. Boss level 40's 2 enemies can't be deleted. None of the exits of levels 6, 7 and 23 can be deleted. Pirates 3 takes 177 more platforms, then the game refuses, and the save with them plays from its file. The place beside each of Pirates 3's 12 still platforms lies outside the platform. Of 289 ways down through Atlantis 1, 15 end under water and are raised over it |
| Its travel run | None of the ROM's 48 levels may be sent with 1 or with 2,000 garibs added. Pirates 3 with half of its objects moved, and with all 123 that can be moved, is still made from level 22. The sample pack's level may be sent as it is, and with 500 garibs added |
| `make forgesweep`, every row of the palette in every level | 205 checks pass. All 1,725 rows of the 41 levels where edit mode starts are added, with a playing glove beside them: the game plays on for 600 frames, no machine differs, and 46 saves with the adds play from their files with the objects that the edited game had. No run stops the program |
| `tests/rom/forge_window.py` (`make forgewindow`) | 79 checks pass: the keys, the pad, the saved pack played, the refusals, a name with a y, an add on the ground, a host with a joiner through a local lobby, the PACK bar's mark, SOLO below the gray START, and which packs travel |
| `build/tests/instances ROM` | 121 checks pass, with the sample pack still sent to a joiner |
| `tests/rom/startscreen.py` | 37 checks pass in the last 2 whole runs. One check, "Leave, then Yes, closes the program", failed in the 2 whole runs before them. Its round alone passed in 11 of 12 runs with the sample pack's new script, and in 9 of 9 with the script as it was. The cause, found on 4 December 2026: two game frames in one window frame made a held Start look like a new press, and the pause menu closed as it opened ([main-menu.md](main-menu.md), "What was built (stages 2, 3 and 7)") |
| `fuzz-forge`, 5 minutes | 14.6 million runs, no finding |
| `fuzz-forgelev`, 5 minutes, twice | 21.0 and 26.0 million runs, no finding. The checker's crash file passes |
| `build/tests/levcheck ROM` (`make levcheck`, the Linux part) | Passes: the check still reads every level as the parser does |
| The Windows client | `make -C weemitt studio-windows64`, `lib-windows64-sound` and `make packtool-windows` build, as the workflow runs them |
| The workflow `forge.yml` on the branch's head | The Windows and the Linux job pass |
| Glovebox, `cargo test --workspace` | 257 tests pass |

The two-player test of adds, deletes, locks and undo is in `tests/rom/forge.c`, where stage 1's is, and
not in `instances.c`.

The palette in Pirates 3 offers 30 platforms, 12 enemies, 4 garibs and 9 pick-ups.

### What the sweep found about levels

| Levels | What happens |
| --- | --- |
| 14 | In the sweep, the player who is to edit presses A every 30 frames from the start. That player was in level 42 before an edit could start, in all three tries. In the two tries with the other player at rest, that player stayed in level 14. Checked again on 4 December 2026: a player alone starts edit mode there after the opening (`--edit-level 14`), and an idle player in LEVEL SELECT stays for 5,400 frames. A player who presses A in the first seconds of LEVEL SELECT is in level 42 at about frame 160, as when the bonus is lost; Carnival bonus (19) with the same presses stays |
| 39 | The game takes the players on to level 40 by itself before an edit can start, also when edit mode is asked for from the first frames |
| 43, 44, 45 | Edit mode does not start: these are scenes |
| 46, 47 | Edit mode does not start: the Forge refuses the opening and closing scenes ("Levels without edit mode") |
| 19, 29, 34 | The game leaves the level by itself after a while. The sweep starts the level again for the next rows, until every row is tried: 18 runs in level 29 |

A bonus level's game goes on to level 42 when the bonus ends. The players are then in level 42, and a save there
is a save of level 42.

## After the second verification

Two checks of stage 2 found 18 points. These are the changes, by the place in this file that says more.

| Point | Change | Where |
| --- | --- | --- |
| Adds that stopped the program | Only plain enemies are added. A platform in the pirates' bonus level gets its shadow. Nobody edits the opening and closing scenes. The sweep tests every row | "Plain enemies", "The pirates' bonus level", "Levels without edit mode" |
| A save of a ROM level travelled with enough adds | The rule counts the ROM level's tokens | "A saved level of the game never travels" |
| More built than the parser loads | The adds' blocks are counted, and the save asks too | "The parser's blocks" |
| A deleted exit still took players out; a boss level ended | Exits and the enemies that are not plain can't be deleted | "Deleting" |
| The level writer wrote past a buffer | One change for each token | "Saving" |
| An add's step was marked by another object's answer | The step names no object until the answer | "Undo and redo" |
| The letter y in the name opened the chat | A field keeps the keyboard | "Controls" |
| The undo of a locked object's step lost the step | The step stays | "Undo and redo" |
| A refused delete dropped the pick; one cross for all | The pick stays; the cross stands beside its button | "Controls" |
| An add under the ground | The add stands on the floor that the view's middle meets | "Where an add stands" |
| The platforms' list | The level's own first, helpers left out, a size mark, a taller list | "The palette's platforms" |
| Nothing showed that a pack stays on this machine | An orange name and a gray START on HOST GAME; SOLO starts in the pack's level | "A saved level of the game never travels" |
| Marks outside the picture | Clipped to the picture, none under the panel | "Controls" |
| Save on the stick's click | Both bumpers held for a second; a mark for a save that writes over a pack | "Controls" |
| The palette closed after each add | It stays open; Esc closes it | "Controls" |
| A line of advice in the Esc menu | Removed | "Strings" |
| Glovebox's Import XML paragraph | As before stage 2 | "Strings" |
| The garibs' count against the sample pack's message; the camera inside a model | The script reads the level's count (`game.level_garibs`); the orbit backs out | "Controls" |

## What is left

| Left | Why |
| --- | --- |
| No Windows program was run | Wine crashes in this container. The Windows client builds. `make forge` and `make test-windows` compare Linux and Windows output on a machine where Wine runs |
| A saved level of the game can't be played with friends | It holds game data, which never travels. The canvas level of stage 5 gives a base without game data |
| A host started with `--pack` and a pack that stays on its machine | A joiner without the folder reads "the host plays with another level pack, or with none". HOST GAME no longer starts such a game |
| A moved exit | The hub's wells have a second exit that no edit can change. It stays at the old place |
| A new platform stands with its model's middle on the floor | Some models then stand half in the ground. The player lifts them |
| The platforms' list holds the ground of the world's other levels | The game has no list of what is a platform. They come last, with the largest size mark |
| Keg, Sneezy and the big fish are not offered | No ordinary level of the game places them, so nothing shows that they run alone |
| A step is lost when the host refuses or never answers its undo | As in stage 1. Only a lock keeps the step |
| A copy takes only the kind, the type and the turn | A copied enemy rests, and a copied path platform stands still. Copying a path or a script means writing them back as tokens |
| An added enemy only rests | Glovebox has a ready script for each enemy type. They are not in the game |
| A platform with a tag can't be deleted | A puzzle of the level may name it. The save would have to take the puzzle out too |
| Locks are not saved | The level file has no place for them |
| No reload of a saved pack into the running game | Loading is `--pack` and the PACK bar, at the session's start |
| A deleted object keeps its memory | The undo brings back the same object. The memory is free again when the level ends |
| The palette has no retail banks that a pack names | It lists the five bank slots. Stage 4 raises the number of banks |
| No hash test that flips a bit on one machine of a session | A machine's game is loaded again from its confirmed state. The test checks that each kind of edit changes the hash, and that honest runs give no mismatch |
| The other player sees nothing of an editor's camera | As in stage 1 |
| The start screen test's "Leave, then Yes" | It failed in 3 of 16 runs with the sample pack's new script, all of them early in the work, and in none of 9 with the old script. That is too few runs to say that the script's new function is the cause. The check holds each key for a fifth of a second |

## What to try in the playtest

Use the sample pack (HOST GAME, PACK: Garib Island) when you want to play the saved level with a friend.

1. Open the palette. Add a platform, an enemy, a garib and a pick-up. Move each one.
2. Copy a turned platform: the copy is turned too.
3. Build a small jump course from platforms. Switch back and jump it.
4. Delete an object, undo, redo.
5. Lock a platform. Let your friend try to move it. Let your friend unlock it.
6. Let your friend move an object you added, then undo your add: it is refused.
7. Type a name and save. Leave the game. Host again with the saved pack on the PACK bar.
8. Open the saved pack's `level.lev` in Glovebox, with Import XML.
9. Add things until a row turns dim, or the red cross shows.
10. Try all of it with the pad too. Save with both bumpers held.
11. Lock an object you moved, press undo, unlock it, press undo again.
12. Type a name with a y in it. Save twice: the orange mark shows before the second save.
13. On HOST GAME, choose a save of one of the game's levels on the PACK bar: START is gray, SOLO plays it.
