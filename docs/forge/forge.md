# The Glover Forge

The Glover Forge is an in-game level editor for Glover, modeled on Halo: Reach's Forge, in third person. It runs in
g64coopdx's game. [forge-research.md](forge-research.md) holds the research it is based on: Halo 3's and Reach's
Forge, later Forges, third-person editors, and what Glovebox, weemitt and g64coopdx already offer.

The Forge was built in the Glovebox-360 repository, which held copies of g64coopdx (at b1d8e3a) and Glovebox (at
99c37d0). These docs were written there. Where they say "this repository", its first commit, line numbers, or
`make regress` against that first commit, they mean Glovebox-360. The Forge came into g64coopdx and Glovebox in
December 2026.

## The owner's decisions

The owner answered the research's open questions on 1 December 2026. These answers win over the research's
recommendations.

| Question | Answer |
| --- | --- |
| Where should the Forge live? | g64coopdx only |
| In edit mode, does the game pause or keep running? | Keep running, like Halo |
| With friends, how does switching to edit mode work? | Each player alone, like Halo: each player switches with one button, and their glove vanishes while they edit |
| Who may edit, and may the host undo others' edits? | Every player can edit, every player can undo or lock. Each player has an individual history to undo/redo to |
| Must Forge levels fit the N64 console's limits? | PC limits, with a console meter |
| The palette is limited to the level's banks plus up to 4 retail banks. Acceptable? | No, raise it early |
| Which controls? | Modern two-stick pad, and keyboard and mouse |
| A blank canvas level, like Forge World? | Yes |
| In Reach, was rotation snap per object or global? | Per object |
| In Reach, did safe and kill zones have named shapes with a size? | Yes, shapes and size |
| In Reach, was there a reset option for rotation? | Yes |
| Which parts of Reach's Forge felt best? | The orbit camera, and instant switching between play and edit |
| Which creations do you remember best? | Jump and parkour maps, race tracks, infection maps |

The owner playtests the Windows builds. The owner could not playtest Halo's Forge modes for the research.

## Design rules

- **One button switches a player between playing and editing.** The game keeps running. The editing player's glove
  and ball leave the game while they edit and come back where the camera is when they switch back.
- **Every edit is a session event** that the host puts into an instance's confirmed inputs at a frame, also with one
  player. Undo and redo are edits too. Each player has their own undo and redo history. An edit carries the version
  of the object it changes; an undo of an object that someone else has changed since is refused.
- **Locking:** any player can lock an object. A locked object can't be changed until it is unlocked.
- **The camera orbits the held or picked object.** With nothing picked, it flies freely. It is local to each
  player's machine and does not change the game's state.
- **Placing:** rough placement with the sticks or the mouse, then exact numbers: position, rotation, a rotation snap
  set on each object, and a reset of the rotation.
- **Budgets:** the PC's limits apply. A separate meter shows whether the level still fits a console.
- **Controls:** a two-stick pad, and keyboard and mouse. No layout for the N64 pad.
- **UI text:** labels and icons only.

## Stages

Each stage ends with a Windows build for the owner to playtest, and a short list of what to try.

| Stage | What | Playtest |
| --- | --- | --- |
| 1 | Edit mode in the online game, alone (`--try-pack`, hosting alone) and with friends: one button between playing and editing while the game runs; a fly camera, and an orbit camera around a picked object; moving platforms, enemies, garibs and pick-ups with the pad or the keyboard and mouse; turning platforms and enemies with a per-object snap and a reset; exact numbers in a panel; each player's own undo and redo; back to play at once. Each change is a session event | Switch modes, pick, move and turn platforms, garibs and enemies, undo, switch back and play; then the same with a friend in the level |
| 2 | Built ([forge-stage2.md](forge-stage2.md)): a palette that adds platforms, enemies, garibs and pick-ups from the level's banks; a copy of the picked object; deleting; locking; undo and redo of adds and deletes; saving the level as a pack, played with `--pack` or the PACK bar; Glovebox reads the saved level file and exports it again as a pack, turned platforms included | Build a small jump course, save it, load it, open it in Glovebox |
| 3 | Live budgets: the PC's limits, and the console meter | Fill a level until a limit shows |
| 4 | More object banks than the level's own plus 4 | Place objects from several worlds in one level |
| 5 | The canvas level: flat ground, a grid and a death plane | Build on the canvas |
| 6 | Zones with shapes and sizes (kill, safe), and pieces for race, jump and infection maps: start and finish lines, checkpoints, timers, roles | Make a race track and a jump map |
| 7 | Forging with friends, beyond stage 1's moves and turns: adding, deleting and locking together | Forge with a friend |

## Stage 1 as built

[forge-stage1.md](forge-stage1.md) is the plan. `docs/playing-online.md`, "Forge", has the controls and
what a player needs to know. What was built differs from the plan in these points:

- The messages, the host's checks and each player's history are in one file, `src/client/forge.c`. There is
  no `forgehost.c`, and the parsers are not in `imsg.c`.
- A player has one edit on its way at a time. The host keeps one waiting edit for each player, not a queue of 8. A
  drag sends a move every 3 frames. The next one waits for the host's answer.
- The parked bits are a variable of the game's code, beside the other players' state in `g64players.c`. The
  savestates hold it. The state hash covers what follows from it: the glove's place.
- After the first verification, the build changed in these points ([forge-stage1.md](forge-stage1.md), "After the
  first verification"): edit mode waits for the game instead of being refused; the glove comes back on a floor; the
  host takes moves only from a player in edit mode, and versions count only what the game did; picking, the orbit,
  the panel and the marks changed. The protocol is 17.
- The game with two players is tested in `tests/rom/forge.c` (`make forge`), not in `instances.c`.
- The pad's bumpers fly down and up only with nothing picked. The triggers do it always.
- Redo is also Ctrl+Shift+Z. The wheel sets the fly speed with nothing picked.
- An enemy's numbers in the panel are its home. The panel has no "Home" label.
- Parking a player closes the tip they read, and no tip opens for a parked player.
- A player who edits hears from the edit camera.
- Copying and deleting are not built.

Stage 1's strings: "Forge", "X", "Y", "Z", "Yaw", "Snap", "Off", "15", "45", "90", "Reset", "Undo", "Redo",
"Speed", and the kinds "Platform", "Enemy", "Garib", "Pick-up", shown when an object has no name. A platform shows
its model's name, and an enemy its name in the game ("Bovva", "Sneezy" and the others).

## Stage 2 as built

[forge-stage2.md](forge-stage2.md) says how stage 2 is built, with its messages, controls, strings and test results.
`docs/playing-online.md`, "Forge", has what a player needs to know. The main points:

- An object's ref stays with it while the level runs. The game's lists change, and stage 1's refs moved with them.
- An add reads the level file's own tokens through the parser. It is refused when it doesn't fit.
- A deleted object stays in memory, hidden, and an undo brings the same object back.
- The protocol is 18.
- The saved level is the level's own file with the edits' changes. A level without edits comes back the same.
- A level saved from one of the game's own levels holds game data. It plays on the machine that has it and is
  never sent to a joiner. The sample pack is the base for a level to play with friends.
- The game's counts are hidden in edit mode, and the compared hash holds the Forge's state.
- Two checks of the build found 18 points. Their fixes are in [forge-stage2.md](forge-stage2.md), "After the second
  verification": only enemies of the game's ordinary levels are added, a level of the game never travels however
  much is added to it, an add stands on the ground, the palette stays open, and the pad saves with both bumpers
  held.

## The level editor

Since stage 4 of [main-menu.md](main-menu.md), the Forge is only in the level editor: a session that the host
starts with the edit flag (`G64_FLAG_EDIT`, protocol 20). The host refuses every Forge message without it. The level
editor starts alone, with no socket and no input delay, in edit mode. The pause menu's Invite opens a room for it.
Its canvas is level 38 without the boss, made on every machine from its own ROM. The stage 5 canvas (flat ground, a
grid and a death plane) replaces it later. [main-menu.md](main-menu.md), "What was built (stage 4)", has the
details.

## Back sides

Many of the game's faces are drawn from one side only. In edit mode the Forge also draws their backs, see-through
(alpha 0.4), with no depth write. The **Back sides** box in the panel turns them on and off. It is on at first. Play
mode never draws them. They change only this machine's picture: the game's state, its hash and the network don't see
them. The renderer keeps the culled faces aside and draws them before each depth clear and at the end of the frame
(`gfx_set_back_faces`, `flush_back` in `weemitt/src/gfx/gfx_render.c`). The level editor reaches levels 0
to 41, so the Wayroom (level 42) and its level numbers can't be edited and shown this way.

The new string: "Back sides".

In play mode the mouse wheel zooms the camera as C-down presses. Each player has their own zoom step, and the
protocol is 21.

## Stage 1's playtest list

Go into a level first. The hub has only bats and flies to move.

1. LEVEL EDITOR, EDIT LEVEL, a level. Edit mode is on at the start. Fly, pick a platform, move it, turn it with each snap, reset it, undo and redo.
   Type a number in the panel. Switch back and stand on the platform.
2. Move a garib, a pick-up and an enemy. Switch back and collect them.
3. With a friend in the same level: one edits while the other plays. Then both edit. Move the same object, then
   undo: the undo of the player who moved first is refused.
4. Switch modes in the middle of a jump, on a moving platform, and near an enemy.
5. Start the level editor in a level with an opening scene: the frame is gray with an hourglass, then edit mode
   begins.
6. Fly under the ground or over water and switch back: the glove comes back on a floor.
7. Drag an object with the left button. Type a number and click in the picture.
