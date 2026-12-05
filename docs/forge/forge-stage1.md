# Forge, stage 1: the technical plan

This is the plan for the first Forge build: edit mode in g64coopdx's online game, for a playtest with two players on
Windows. It follows [forge.md](forge.md) and g64coopdx's `ROBOTS.md`. Line numbers are those of the first commit of
this repository.

Terms used here:

- **Edit mode**: a player's state while they fly a camera and move objects. The game keeps running for everyone.
- **Parked**: the game's side of edit mode. A parked player's glove and ball are out of play.
- **Object**: a platform, an enemy, a garib or a pick-up that the game made from the level file.
- **Ref**: the number that names an object in an event: its kind and its place in the game's list of that kind.
- **Anchor**: the point of an object that a move sets. It is a point that the object's own motion does not change.
- **Edit event**: a session event (`rb_event`, at most 16 bytes) that the host puts on a confirmed frame of an instance.

## What the build does

- One button switches the local player between playing and editing. The game does not pause.
- On entering edit mode, the player's glove and ball leave play. On leaving, they come back where the edit camera is.
- In edit mode the camera flies freely. With an object picked, it orbits that object. The camera is this machine's
  own and changes no game state.
- The player picks the object under the screen's center (pad) or under the mouse (keyboard and mouse).
- The player moves the picked object, turns it about the vertical axis with a snap set on that object, and resets its
  turn. A panel shows its position and angle as numbers.
- Every edit, and every switch between playing and editing, is an edit event. This holds with one player too.
- Each player can undo and redo their own edits. The host refuses an undo of an object that has changed since.
- Copying and deleting objects stay out of this build.

## Order of work, with cut lines

Each step ends in a state that can be built and played. If time runs out, the build ships at the last finished step.

1. Edit mode alone: the toggle, parking, the fly camera, the return to play. Events and their parser, fuzz target and
   unit test.
2. Picking, and moving a static platform as an event. The panel with the numbers.
3. The same with two players: the host's queue, its checks, its acknowledgements, and the two-player test.
4. More kinds: path platforms, enemies, garibs, pick-ups.
5. The turn about the vertical axis, the snap on each object, and the reset.
6. Undo and redo.
7. The window check.

Before step 1, record the regress baseline (`cd g64coopdx && make regress`, with `GLOVER_ROM` set). It builds the
first commit in a worktree and takes a while. It is the last proof at the end.

## 1. The toggle and each player's input

### How input reaches the game now

- The window reads the controller and the keys into N64 buttons and a stick: `read_pad` and `read_input` in
  `weemitt/src/port/platform.c:534` and `:580`. Every button of a two-stick pad is bound to an N64 input except Back,
  Guide and the two stick clicks (`weemitt/src/port/settings.c:77-90`). Tab is bound to nothing.
- SDL events go through `menu_handle_event`, then `mouse_event`, then the event chain at `platform.c:2803-2870`.
  The mouse is held in relative mode while the game is played (`hold_mouse`, `platform.c:1256`; the decision at
  `:2864-2874`).
- Online, `netplay_frame` (`src/client/netplay.c:1670`) runs once per game frame (`platform.c:2954`). It turns the
  buttons into the local `rb_input` (`netplay.c:1814-1835`): the pause menu takes Start, a pause choice becomes
  `G64_ACTION_BUTTON`, and the free camera turns the stick (`:1832`). `g64_iclient_step` sends it.
- The rollback core carries only `rb_input` (buttons, x, y, present) per player and per frame
  (`src/rollback/rollback.h:35-39`). The host confirms them, with at most one session event per frame (`:41-48`,
  `rb_host_set_event` at `:148-150`; a second call before that frame replaces the first).
- `step` in `src/rollback/engine_game.c:79-109` hands the confirmed inputs to the game. Player `g64Member[0]` (the
  player in the globals) reads the game's own controller. The others read `g64Buttons`, `g64StickX` and `g64StickY`,
  and `G64ExtraPlayersStep` swaps each one into the globals for their part of the frame
  (`weemitt/src/game/g64players.c:884-991`).
- `G64SwapPlayer` (`g64players.c:1001`) only serves drawing: it puts the local player in the globals for their view.
  The client loads the state again after the view (`restore_view`, `netplay.c:1458`).

### The plan

- **Toggle**: Back (View) on the pad, Tab on the keyboard. `platform.c` catches both in its event chain, as the F11
  key is caught, and calls a new `netplay_forge_toggle()`. A press counts only while `netplay_active()`.
- **Raw pad and keys in edit mode**: a new struct `g64_forge_input` in `src/client/forge.h` holds both sticks, both
  triggers, the bumpers, A, B, X, Y, the D-pad, the mouse position and buttons, the wheel and the keys used in edit
  mode. `platform.c` fills it each window frame from the SDL controller `pad` and `SDL_GetKeyboardState`, and passes
  it with a new `netplay_forge_input()` before `netplay_frame`. In edit mode the Controls bindings are not used.
- **The mouse in edit mode**: `hold_mouse` holds the mouse only while the right button is down (the camera turns). The
  cursor is free otherwise, for picking and for the panel. `mouse_event` sends motion to the edit camera, as it sends
  it to the free camera now (`platform.c:1282`).
- **What the core gets**: while the local player is in edit mode, `netplay_frame` sends `rb_input` with no buttons and
  the stick at rest. `present` stays 1. The game ignores a parked player's input anyway.
- **No new input bits.** Entering and leaving go through edit events, not `G64_ACTION_BUTTON`. The way back needs a
  position, which an input cannot carry.

## 2. Out of play and back, deterministically

### Why not the present bit

`G64RemovePlayer` (`g64players.c:1790`) does nothing for the last player (`g64Players < 2`). Stage 1 is mostly one
player alone (`--try-pack` and hosting alone). A removed player also loses their checkpoint and their state. So edit
mode does not remove the player.

### Parking

The game keeps the parked player and moves their glove and ball far out of the level. Every distance test of the
game then leaves them out, without changes to each test:

- `G64ForgePark(player)`, in a new file `weemitt/src/game/g64forge.c`:
  - Refuses, and changes nothing, when: the player is not in this game, is parked already, is dying
    (`handControl.deathTimer`), is held by an enemy or holds one (`hand.link`, `handControl.attachedTo`,
    `ballControl.enemy`), a cameo plays, or the level is not ready (`ready` in g64players.c).
  - Shifts the glove, the ball, the camera and `cameraInfo.actor` up by `G64_FORGE_PARK_LIFT` (1,000,000), as
    `arrive` shifts a late player (`g64players.c:1376-1393`). Clears their velocities and `obj->platform`. The last
    one matters: `MovePlatform` holds a platform that a ball or glove rests on (`platform.c:499-506`).
  - Works for the player in the globals and for a slot, by `slot_of`.
- `G64ForgeUnpark(player, x, y, z)`: shifts the same four actors by `(x, y, z)` less the glove's place. The ball keeps
  its place beside the glove. Refuses for a player who isn't parked.
- **Skipped by the game**:
  - A parked slot: `G64ExtraPlayersStep` skips its `player_frame` (`g64players.c:968-986`).
  - The player in the globals: the player part of `MainGameLoop` (`weemitt/src/game/main.c:1069-1112`, the
    `UpdateActor(&hand)` block and the `ProcessInput` to `MoveHand` block) runs only when `!G64ForgeGlobalsParked()`.
    Without the Forge that test is always true, and the logic is unchanged.
  - `G64PlayerAction` (`g64players.c:1329`) ignores "Back to checkpoint" for a parked player. That choice comes from
    the network as an input (`engine_game.c:89-93`). "Back to the hub" still works and ends edit mode.
- **What reads the glove and ball elsewhere**, and why the far place is enough:

  | Reader | Where | With the glove and ball parked |
  | --- | --- | --- |
  | Enemies choose a target | `choose_target`, `g64players.c:1932`; `UpdateEnemies` | Nearest player by distance: a parked player is never nearest while another plays. Alone, enemies aim at a point 1,000,000 up and go idle |
  | Garibs | `UpdateGaribs`, `collect.c:247-249` | Group radius test fails |
  | Pick-ups | `G64PickupTaker`, `collect.c:469` | Radius test fails |
  | Puzzles and exits | `CheckPuzzles`, `CheckForExit`, `G64AnyBallOn`, `G64AnyGloveOn` | Boxes fail; `obj->platform` was cleared |
  | Platforms held by a ball or glove | `MovePlatform`, `platform.c:499-506` | `obj->platform` was cleared |
  | Restart gates | `G64CheckRestartGate`, `g64players.c:2555` | Touch test fails |
  | Tips | `G64TipReaders`, `g64players.c:2917` | Distance test fails |
  | Shadows | `CalculateShadows` | Casts from far above: harmless |
  | Scripts | `game.pos(p)` in Lua | Gives the far place |

- **What ends edit mode in the game**: `G64RemovePlayer`, `G64StartPlayers` and `G64ExtraPlayersFree` clear the
  player's parked bit. `G64EveryoneExits` takes a parked player out with the others; the next level starts unparked.
  The client leaves edit mode when its instance changes (`g64_iclient_instance`).
- **Where the state lives**: the parked bits and the last edit's result go in a block on the game's heap,
  `JallocAlloc`ed at the first edit event of a level and freed in `G64ExtraPlayersFree`. The block is in `port_ram`,
  so the state hash covers it (`game_hash`, `engine_game.c:19-25`, hashes `port_ram` only). Nothing is allocated
  while the Forge is unused. The static pointer to the block is a `PTR32`, as the slots' are.

### The edit camera in a parked view

`netplay_frame` draws the local view after `G64SwapPlayer(me)` (`netplay.c:1976`). In edit mode it calls a new
`G64SetViewCameraAt(pos, target)` in `weemitt/src/game/g64camera.c`. It writes `camera.pos` and
`cameraInfo.actor.pos`. `GraphicsStep` copies both into `actualCamPos` and `actualCamTargetPos` (`main.c:846-847`),
and `SetupViewing` looks from one at the other. `CreateObjects` measures each actor's distance from `camera.pos` at
draw time (`object.c:310`), so actors near the edit camera are drawn. Garibs keep the distance their logic measured
from the game's camera (`collect.c:194`): `G64SetViewCameraAt` measures it again from the edit camera, for the view
only. The state is loaded again after the view, as it is for the free camera.

The sound listener follows the game's camera (`G64SoundListener`), which is far up while parked. The client gives the
sound reader the edit camera's place in edit mode. This is a nice-to-have: it does not block the build.

## 3. Objects: where they are and how to move them

### The lists

| Kind | Struct | List | Position | Turn |
| --- | --- | --- | --- | --- |
| Platform | `Platform`, `weemitt/include/platform.h:178-213` | `platformList` (`platform.h:220`), from `head.next` | `actor.pos` | `actor.rotQuat` |
| Enemy | `Enemy`, `weemitt/include/actor.h:344-348` | `enemies[0 .. numberOfEnemies - 1]` | `actor.pos`; home `brain.startPos` | `actor.rot.y`, `brain.startRot` |
| Garib | `Garib` in `GaribGroup`, `weemitt/include/collect.h:8-50` | `garibGroupList`, then each group's `garibs` | `sprite.pos` | none (a sprite) |
| Pick-up | `Collectable`, `collect.h:52-70` | `collectableList` | `actor.pos` | none (they spin) |

A ref is a `u16`: kind in the top 4 bits (0 platform, 1 enemy, 2 garib, 3 pick-up), the place in that kind's list in
the low 12 bits. Every machine has the same lists at the same frame, so a ref names the same object everywhere. A ref
is an index, never a pointer.

### Which objects may move in stage 1

| Object | Movable | Turnable | Anchor | How the game is kept consistent |
| --- | --- | --- | --- | --- |
| Static platform: none of path, motion, orbit, push, scale, link, crumble, parent (the parser's test, `parse.c:590-598`, flag `0x20000`) and no child | Yes | Yes, when its turn is about the vertical axis only (`rotQuat.x == 0 && rotQuat.z == 0`) | `actor.pos` | Its collision faces are world coordinates that are never rebuilt. Move them in place: add the shift to each `edgeStart`, then `CalculatePlaneInfoWithEdgeLens` (`collision.c:1662`). For a turn, rotate each `edgeStart` and the normal about `actor.pos` by the new turn times the inverse of the old one, with `QuaternionToMatrix`. Do not call `InitPlatformInfo`: `TOKEN_COLL_OFFSET` (`parse.c:1637`) gives an offset that the state no longer holds, and it would grow `extent` and `radius` again |
| Platform without `0x20000` and none of those parts | Yes | Same rule | `actor.pos` | Set the place, then `RecalculatePlatformInfo` (`platform.c:1380`) |
| Path platform: a path with 2 or more points, no parent, orbit, link or child | Yes | Only without `motion` | `path->points[0]->pos` | Shift every path point (each platform owns its points, `parse.c:655-668`), `actor.pos` and `actor.prevPos` by the same amount. Its faces are rebuilt by the game |
| Enemy, active | Yes | Yes (`rot.y`, `startRot`) | `brain.startPos` | Shift `actor.pos`, `prevPos`, `brain.startPos`, `brain.target`, and `brain.area.min` when `area.size.x >= 0` |
| Garib, active | Yes | No | `sprite.pos` | Then `Altitude` for it, and the group's center and radius again, as the parser does (`parse.c:603-627`) |
| Pick-up, active | Yes | No | `actor.pos` | Then its shadow's `Altitude`, as the parser does (`parse.c:600-602`) |
| Landscape, water, dummy platforms (`flags & 0x84`), children and parents, orbit, push, scale, link, crumble platforms, gloves, balls, proxies, bullets, debris | No | No | | Landscape has static matrices (`object.c:244-284`) and terrain set once (`parse.c:572-585`). The others have parts that hold world positions or follow another platform |

The panel shows a locked object with its name and a lock icon. Moving or turning it does nothing.

Known limits to note in the playtest list:

- An enemy's script may name world points. A moved enemy may walk back toward them.
- A puzzle may move a platform by tag to a set place. It then undoes a Forge move.
- A glove that stands on a platform that moves away falls. This is the expected result.

### Undo for objects that move by themselves

The anchor does not change while the object runs. An undo sets the anchor back to its value before the edit, which is
exact. For a path platform the anchor is its first path point. For an enemy it is its home. The panel shows the
anchor, labeled "Home" for an enemy.

### No floating-point library calls in the game's side

The game's side of an edit does only arithmetic and the game's own functions (`QuaternionToMatrix`, `Altitude`). The
turn event carries finished numbers: the quaternion's y and w for a platform, and the angle for an enemy. The client
computes them with `sinf` and `cosf`. Each machine applies the same numbers, so Linux and Windows stay equal.

### The game's interface (`weemitt/src/game/g64forge.c`, `g64forge.h`)

```c
s32 G64ForgePark(s32 player);
s32 G64ForgeUnpark(s32 player, f32 x, f32 y, f32 z);
s32 G64ForgeParked(s32 player);              /* for the client and tests */
s32 G64ForgeGlobalsParked(void);             /* main.c's gate */
s32 G64ForgeMove(u16 ref, f32 x, f32 y, f32 z);
s32 G64ForgeTurn(u16 ref, f32 qy, f32 qw, f32 yaw);
/* For picking and the panel. They only read. */
s32 G64ForgeObjects(G64ForgeObject *out, s32 max); /* ref, kind, anchor, place to draw, radius, yaw, flags */
s32 G64ForgeObject(u16 ref, G64ForgeObject *out);
/* The last edit event's result, stamped with framesRun (for the host's acknowledgement). */
s32 G64ForgeResult(s32 *frame, s32 *player, s32 *op, u16 *ref, s32 *ok);
```

Each function checks its ref against the list and returns 0 without a change when it doesn't name a movable object.
The file is in `src/game`, so the window program and the engine both build it (`GAME_SRCS`,
`weemitt/Makefile:49`). `devview.c` is not in the engine build, so the object list does not go there. `G64ForgeObject`
names come from the code in `devview.c:56-75` (copied as a small table).

## 4. Edit events through the host

### How events reach an instance now

- The session carries the instance messages inside its game message (`src/session/session.h:29`).
- Instance messages are listed in `src/client/instances.h:13-26` and `src/client/imsg.h:158-162`. Player to host:
  `rb` (0x01), `logack` (0x04), `ready` (0x05). `g64_ihost_receive` (`instances.c:782`) drops an `rb` message for an
  instance the player has left.
- Session events are listed in `imsg.h:219-243`: progress 0x01, colors 0x02, world 0x03, script 0x04. `apply_event`
  (`instances.c:70-95`) parses each one and applies it in the game. Every machine calls it right before the frame's
  step (`engine_game.c:118`, `rollback.h:50-60`).
- `g64_ihost_tick` (`instances.c:670`) chooses at most one event per instance per frame (`:700-760`). Progress may
  replace a pending event whose `event_colors` is 0. World, colors and script values set `event_colors` to 1.
- The instance's log keeps each frame's event (`host_on_confirm`, `instances.c:286-307`). A player who joins later
  runs it at the same frame.

### New messages

Protocol: `G64_PROTOCOL` goes from 15 to 16 (`session.h:64`). All numbers little-endian. `RB_EVENT_MAX` stays 16.

**forge** `0x06`, player to host:

| Bytes | Field |
| --- | --- |
| 1 | type `0x06` |
| 1 | instance |
| 2 | seq: this player's number for the edit, counting up and wrapping |
| 1 | op: 1 enter, 2 leave, 3 move, 4 turn |
| 1 | flags: bit 0 undo or redo; others 0 |
| 2 | expect: the object's version this undo or redo was made against; 0 otherwise |
| 12 | leave: x, y, z (f32) |
| 14 | move: ref (u16), x, y, z (f32) |
| 14 | turn: ref (u16), qy, qw, yaw (f32) |

Lengths: enter 8, leave 20, move 22, turn 22. Any other length is malformed.

**forgeack** `0x07`, host to player: type, instance (u8), seq (u16), result (u8: 0 done, 1 refused: changed since,
2 refused: not allowed, 3 refused: the game did nothing), version (u16). 7 bytes.

**Edit event** `0x05` (`G64_EVENT_FORGE`), in the confirmed frames:

| Bytes | Field |
| --- | --- |
| 1 | type `0x05` |
| 1 | op in the high 4 bits, player (0 to 15) in the low 4 |
| 0 | enter (2 bytes in all) |
| 12 | leave: x, y, z (f32) (14 in all) |
| 14 | move: ref, x, y, z (16 in all) |
| 14 | turn: ref, qy, qw, yaw (16 in all) |

Version and undo data stay on the host. The game does not need them.

The parsers and writers go in `src/client/imsg.c`: `g64_parse_forge`, `g64_write_forge`, `g64_parse_forge_ack`,
`g64_write_forge_ack`, `g64_parse_forge_event`, `g64_write_forge_event`. `apply_event` gets a branch that calls the
game's functions.

### The host's checks (a pure module)

The queue, the checks and the version table go in `src/client/forgehost.c` (`forgehost.h`). It knows no `Engine`, so
the unit test and the fuzz target reach it. `instances.c` keeps one `g64_forge_host` per instance.

On a forge message from player `from`:

1. `from` is a player of the session, and in an instance whose id equals the message's instance. Otherwise drop it
   quietly, as an old `rb` message is dropped.
2. The parser accepts it: known op, exact length, flags only bit 0, kind below 4, index below 4096.
3. Every float is finite. Places are within ±100,000 on each axis (`G64_FORGE_MAX_COORD`, well below the park lift).
   For a turn: `|qy| <= 1`, `|qw| <= 1`, `|qy² + qw² - 1| < 0.001`, `|yaw| <= 2π`.
4. seq: newer than the player's last (with wrap). The same seq again gets the same acknowledgement again and is not
   queued twice. An older one is dropped.
5. State: enter only when not editing (when editing already: acknowledged as done, no event); leave, move and turn
   only while editing, as the host has it from the events it queued.
6. Undo or redo: the object's version on the host must equal `expect`. Otherwise result 1.
7. Room: at most 8 waiting edits per player and 32 per instance. With no room, no acknowledgement: the player sends
   again later.
8. Coalescing: a move that isn't an undo replaces a waiting move of the same player and ref that has no frame yet.
   The replaced seq is acknowledged with the result of the one that replaced it.

Versions: each queued move or turn adds 1 to its ref's version on the host, in the host's order. The host's order
decides between two players' edits of one object.

### Putting edits on frames

In `g64_ihost_tick`, after the colors and before the script values, an instance with no event on its next frame
takes the first waiting edit. It sets `event_frame` and sets `event_colors` to 1 (rename it `event_keep`), and
progress never replaces it. The host notes the frame and the seq.

`host_on_final` (`instances.c:310`) runs with the reference game in the engine after each confirmed frame. For the
frame that carried an edit, it reads `G64ForgeResult` and sends the forgeack with the game's result. The player
learns what the game did, not only that the host queued it.

### The player's side

`src/client/forge.c` (`forge.h`), pure C:

- Sends each edit with a new seq, and again every 10 frames until its forgeack comes.
- A drag sends a move at most every 3 frames, then one at release.
- Keeps this player's undo and redo stacks: ref, op, the anchor or turn before and after, and the version from the
  forgeack. An undo sends the "before" values with flag bit 0 and `expect` set to that version. A refused undo leaves
  the stacks as they were and shows a refusal mark on the panel.
- Keeps each object's snap, by instance and ref. The snap is this machine's own in stage 1.
- Clears everything when the instance changes.

While a move waits for its frame, the client applies it to the view's copy of the state before it draws
(`G64ForgeMove` on the state that `restore_view` loads again). The picked object follows the stick at once.

`g64_iclient_receive` (`instances.c:1042`) passes forgeack to the forge module and stops refusing type 0x07.

## 5. Picking from the camera

- `gfx_scene_view` and `gfx_scene_project` (`weemitt/src/gfx/gfx.h:119-129`, `gfx_debug.c:52-57`) give the latest
  drawn frame's view and project a world point to window fractions. `draw_object_names` (`weemitt/src/port/menu.cpp:1645`)
  uses them with `port_debug_labels` (`weemitt/src/port/devview.c:318`).
- Picking uses the same view with the Forge's object list (`G64ForgeObjects`), read while the engine holds the local
  view's state (between `netplay_frame` and the next one; the state is the view's until `restore_view`).
- The pick: each object's draw place is projected. The object nearest the aim point wins, within 48 pixels plus its
  radius projected, and nearer to the camera on a tie. The aim point is the window's center for the pad, the mouse
  cursor for the mouse.
- The aimed object gets an outline ring drawn with the background draw list. A picked one gets a filled ring.

## 6. The camera in edit mode

### The free camera now

`src/client/freecam.h` and `freecam.c`: yaw and pitch about the game camera's target, at the game camera's distance.
`g64_freecam_view` gives the eye, `g64_freecam_input` turns the stick by the angle between the two cameras.
`weemitt/src/game/g64camera.c` gives the game camera's place and target (`G64ViewCamera`, `:164`) and sets the view's
eye (`G64SetViewCamera`, `:177`). The view's target stays the game's.

### The edit camera

A new `src/client/editcam.c` (`editcam.h`), pure C, beside the free camera:

- **Fly**: eye, yaw, pitch (−1.5 to 1.5 radians), a speed step (0.25, 0.5, 1, 2, 4 times 20 units per frame). The
  left stick or WASD moves in the camera's plane. LB and RB (Space and Shift) move down and up. The right stick or the
  mouse turns. The target is 100 units ahead of the eye.
- **Orbit**: the target is the picked object's draw place. Yaw, pitch and distance (50 to 3,000) about it. The right
  stick or the mouse orbits. The D-pad left and right or the wheel zoom.
- Entering edit mode starts in fly mode at the game camera's place and angles. Picking moves to orbit at the current
  distance from the object. Dropping goes back to fly from the current eye.
- Its math runs on this machine only. Nothing it computes enters the game, except the place in a leave event.
- `G64SetViewCameraAt(pos, target)` in `g64camera.c` sets both points for the view.

## 7. The panel

- A new ImGui window "Forge" in `menu.cpp`, drawn while `netplay_forge_active()`, also while the menu is closed. The
  early return in `menu_draw` (`menu.cpp:1938-1943`) gets a `forge` term, as it has `tags`.
- Fixed in the top right, with `NoFocusOnAppearing` and `NoNav`. ImGui's navigation is off in this program
  (`menu_init`, `menu.cpp:1743`).
- Contents, labels only:

  | Row | With a pad | With a mouse |
  | --- | --- | --- |
  | Object kind icon and name, lock icon when locked | shown | shown |
  | X, Y, Z (anchor) | shown | `InputFloat` fields; Enter sends a move |
  | Yaw (degrees) | shown | `InputFloat`; Enter sends a turn |
  | Snap: Off, 15, 45, 90 | X cycles | combo |
  | Reset | Y | button |
  | Undo, Redo | D-pad down, D-pad up | buttons |
  | Speed (fly) | shown | shown |
  | Refusal mark after a refused undo, for 2 seconds | shown | shown |

- The pad does not move a focus in the panel. Every row has its own pad button. The mouse uses the panel while the
  cursor is free.
- A small cross marks the aim point at the window's center while a pad is used.
- New strings: "Forge", "X", "Y", "Z", "Yaw", "Snap", "Off", "15", "45", "90", "Reset", "Undo", "Redo", "Speed",
  "Home", and the kind names (platform, enemy, garib, pick-up). The pull request lists them.

## Controls

| Action | Two-stick pad | Keyboard and mouse |
| --- | --- | --- |
| Play / edit | Back (View) | Tab |
| Fly | Left stick | W, A, S, D |
| Down / up (fly) | LB / RB | Shift / Space |
| Look, or orbit the picked object | Right stick | Hold the right button and move the mouse |
| Speed step (fly) | Click the left stick | Wheel while nothing is picked |
| Pick, or drop the picked object | A | Left click on it; left click on nothing drops |
| Drop | B | Right click without moving |
| Move the picked object on the ground plane | Left stick | W, A, S, D |
| Move it down / up | LT / RT | Shift / Space |
| Turn it by its snap (smoothly when Off) | LB / RB | Q / E |
| Reset its turn | Y | R |
| Change its snap | X | G |
| Orbit distance | D-pad left / right | Wheel while picked |
| Undo / redo | D-pad down / up | Ctrl+Z / Ctrl+Y |
| Pause menu | Start | Esc (the menu) |

The ground plane is the plane through the object, turned to the camera's yaw. A move is in steps of
`speed × distance / 500` per frame.

## 8. Tests

| Test | Where | What it checks | Runs |
| --- | --- | --- | --- |
| Messages | `tests/net/forge_test.c` | Each message and event written and read back the same. Refused: every wrong length, unknown op, flags, kind, index 4096, NaN, infinity, places beyond ±100,000, a quaternion off the unit circle. The host module: seq order and repeats, room limits, coalescing, version check of an undo (one player's undo after the other's move is refused), the ack's result | `make test` (add to `test-c`) |
| Edit camera | `tests/net/editcam_test.c` | Fly moves in the camera's plane, pitch limits, orbit distance limits, the switch between fly and orbit keeps the eye | `make test` |
| Fuzz | `tests/fuzz/forge_fuzz.c` | The three parsers and the host module on random bytes: no crash, what is accepted writes back the same, values in range | `make fuzz` (add to `FUZZ_TARGETS`) |
| Game | `tests/rom/instances.c`, a new case `forge_edit` | Two players in HUB1 or the sample pack's level. Player 1 enters edit mode at frame 300: their glove is 1,000,000 up, and player 0's frames go on. Player 1 moves a static platform, a path platform, an enemy, a garib and a pick-up, and turns the platform 90 degrees. The same places in both players' games and the host's reference. Player 0 edits the same platform; player 1's undo is refused. Player 1 undoes another object: the anchor is back exactly. Player 1 leaves edit mode at a place: their glove is there. No desyncs, more than 50 hash checks, 0 mismatches. Then one player alone: parked in the globals, a path platform keeps moving, and the player comes back | `make instances`; here run `build/tests/instances "$GLOVER_ROM"` directly, since the Wine step fails in this container |
| Window | `tests/rom/forge_window.py` | `--try-pack packs/garib-island` under Xvfb on :201, its own HOME. xdotool presses Tab, clicks an object, holds D, presses Tab. The log has `g64coopdx: forge:` lines for enter, pick, move and leave, in that order. With ImageMagick's import, the panel's area is not the background. Then a host and a joiner through a local lobby (as `meet` in startscreen.py): the joiner moves an object, and both logs say 0 desyncs | `make forgewindow` |
| Faithfulness | `weemitt/tools/regress.py` | With the Forge unused: "same as the baseline" for every run | `make regress` |
| Windows | CI | `make -C weemitt studio-windows64` builds. Compile it here too | `.github/workflows/forge.yml` |

The log lines for the window test come from `plog_printf` in `netplay.c`: `g64coopdx: forge: edit on`,
`forge: picked REF`, `forge: moved REF to X Y Z`, `forge: edit off at X Y Z`.

## Files to change

| File | Change |
| --- | --- |
| `weemitt/src/game/g64forge.c`, `g64forge.h` | New: parking, moves, turns, the object list, the result record |
| `weemitt/src/game/main.c` | The gate around the player part of `MainGameLoop` |
| `weemitt/src/game/g64players.c` | Skip parked slots in `G64ExtraPlayersStep`; clear parked bits in `G64RemovePlayer`, `G64StartPlayers`, `G64ExtraPlayersFree`; gate `G64PlayerAction`; free the Forge block |
| `weemitt/src/game/g64camera.c` | `G64SetViewCameraAt`, with the garibs' distances for the view |
| `weemitt/src/port/platform.c` | The toggle, the raw edit input, the mouse in edit mode |
| `weemitt/src/port/menu.cpp` | The Forge panel, the aim mark, the rings |
| `src/client/imsg.c`, `imsg.h` | The messages and the event |
| `src/client/forgehost.c`, `forgehost.h` | New: the host's checks, queue and versions |
| `src/client/forge.c`, `forge.h` | New: the player's edits, resends, undo and redo, snaps |
| `src/client/editcam.c`, `editcam.h` | New: the fly and orbit camera |
| `src/client/instances.c`, `instances.h` | The edit message on the host, the queue on frames, the ack from `host_on_final`, `apply_event`, the client's ack |
| `src/client/netplay.c`, `netplay.h` | Edit mode, picking, the view, the log lines |
| `src/session/session.h` | `G64_PROTOCOL` 16 |
| `Makefile`, `weemitt/studio.mk` | The new sources in the client, the tests, the fuzz target, `forgewindow` |
| `tests/...` | The tests above |
| `ROBOTS.md` | Rows in "Where things go" for the Forge's files |
| `docs/forge.md` | Stage 1's state, and the list of what to try |

Each change to `g64coopdx/` goes in its own commits, starting with "g64coopdx:".

## Risks

| Risk | What could go wrong | What the plan does |
| --- | --- | --- |
| A park misses a reader of the glove | A parked glove takes a garib, holds a platform or is chased | The distance and `obj->platform` handling above; the instances test checks a path platform and a garib near the parked player's old place |
| Alone, enemies aim at the parked glove | Enemies drift or idle while the only player edits | Accepted for stage 1; listed for the playtest |
| One event per frame | Edits from two players wait for frames; progress events come first | The queue, coalescing of drags, a cap per player. At 20 frames a second this is 20 edits a second per level |
| State outside the hash | A desync the host never sees | Parked bits and results on the heap, in `port_ram` |
| Linux and Windows differ | The online game splits | No libm call on the game's side; turn events carry finished numbers. CI builds Windows; Wine can't run here, so `make crossbuild` waits for a machine where it runs |
| Static platform faces | A wrong rebuild breaks collision | Faces moved in place; the test stands a glove on a moved platform |
| Moving objects that a puzzle or script also moves | A Forge move is undone | Listed for the playtest |
| A lost forge message or ack | An edit never lands, or lands twice | seq, resends, the host's repeat of the last ack |
| A malicious player | Bad values in the game | Every field checked on the host; the game checks the ref again; fuzz target |
| Faithfulness | The `main.c` gate changes logic | The gate is a test of a bit that is 0 without the Forge; `make regress` proves it |
| Time | Not everything lands tonight | The cut lines above |

## After the first verification

Four checks of the first build (determinism, a playtest, Windows, usability) found the problems below. This section
says what changed. The sections above stay as the plan.

### Fixed

| Problem | Change |
| --- | --- |
| A queued edit that the host's parser refused stalled the player's queue for good | The player's side checks an edit before it queues it. An edit that can't be sent, or that the host doesn't answer in 600 frames, counts as refused (`g64_forge_client_fail`) |
| A turn a float step over length 1 was refused | A quaternion's parts may be up to 1.0001 |
| A player who wasn't editing could make another player's undo fail | The host takes moves and turns only from a player whose enter the game carried out. An edit the game didn't carry out takes its version back, unless a later edit counted on it. The player's side ignores the version of such an answer |
| Edit mode was refused for about 20 seconds after the hub started | A press waits until the game would park the player (`G64ForgeCanPark`, read on the view's state). A second press takes it back. The game's refusal makes it wait again |
| The glove came back in the air, in water or under the ground and died | `G64ForgeUnpark` puts it 30 units over the floor below the place, or on the floor above it (within 1,500). A place under the level's water, or over nothing, sends it back where the player was parked |
| A turned enemy didn't look turned | `G64ForgeTurn` sets the enemy's quaternion from its angles, as `MoveActor` does |
| The pick's reach was wider than high in a wide window | The pick uses the window's shape |
| From above, the ring and the pick shrank to a spot | An object's size in the picture is the point at its radius to the camera's right |
| Far objects that couldn't be seen were picked | Objects farther than 4,000 or smaller than 0.4% of the picture's height can't be picked |
| A pick kept the far orbit distance | The orbit comes to 3 times the object's radius plus 150, and no nearer than 1.2 times the radius |
| A pick turned the view at once | The view turns over 6 game frames |
| The fog hid the level | The edit view puts the fog's start at the far end, on the view's copy of the state |
| The fly camera was fast | The fly speed at 1x is 12 units a game frame |
| A smooth turn was fast | 0.5 degrees a frame for the first 10 frames, then 3 |
| Nothing showed what could be picked | A dot on each pickable object within 3,000, in its kind's color; a gray square on fixed ones |
| A missed pick looked the same as a click on nothing | A small red cross where the pick aimed, for half a second |
| A refused undo was nearly invisible | A beating red ring round its object for two seconds, beside the red cross |
| The mode wasn't clear | An orange frame round the picture in edit mode, gray while edit mode waits |
| The panel's text was small, and it lay over the HUD or far from the picture | The panel grows with the window's height (1 to 2.5 times). It stands in the black bar right of the picture when it fits, else in the picture's top right corner |
| A typed number was lost on a click in the picture | Leaving a field applies its number. The click that leaves it picks and drops nothing |
| The mouse couldn't drag an object | The left button held after a pick drags it on the ground plane, once the mouse has moved 6 pixels |
| The pad had no link from buttons to rows | With a pad, each row shows its button: LB and RB at Yaw, X at Snap, Y at Reset, the D-pad's down and up at Undo and Redo |
| Nothing in the game named the Forge | The Esc menu's Online game menu has a Forge item |
| The pad's cross showed for a keyboard player | Tab aims with the mouse, Back with the pad. The cross has a dark edge |
| Tips stayed open in edit mode | No tip is drawn in edit mode |
| The log said `-0.0` | Angles under 0.005 degrees read as 0 |
| Alt+Tab and AltGr | Tab with Alt does nothing. AltGr doesn't stop the keys |

The protocol went from 16 to 17: the validator and the return to play changed.

### Left out

| Problem | Why |
| --- | --- |
| The parked bits are outside the compared hash | Savestates hold them, and rollbacks are right. A mistake in a new hash term would show as false mismatches tonight |
| No Windows program runs in CI or here | Wine crashes in this container. Both playtesters on the Windows build run the same program |
| The hub has little to edit | It is the retail hub. The docs tell players to go into a level |
| The game's HUD stays in edit mode | It is drawn by the game's overlays. Hiding it cleanly needs more work than tonight allows. The frame shows the mode instead |
| The other player sees nothing of an editing player | Where an editor's camera is isn't in the game's state. It needs a new message |
| The edit camera moves at the game's frame rate | The picture is drawn once a game frame |
| Camera collision, a pick by the object's shape | Larger changes |
| No Forge item in the controller's pause menu | Its items are counted by tests and by players' habits. The Esc menu has one |
| Copying and deleting | Kept out of this build |

### Strings

New strings: "Tab" (the shortcut beside **Forge** in the Esc menu), and the pad's marks "LB", "RB", "X", "Y". The
Esc menu's "Forge" item reuses the panel's title. Icons: an hourglass, a D-pad, the marks, a red cross for a missed
pick.

Changed: "Speed" shows only with nothing picked. "X", "Y", "Z", "Yaw" and "Snap" stand left of their fields.

The log lines, for tests only: `forge: edit on` now means the player asked. New: `forge: parked`, `forge: edit
waits`, `forge: edit off before it began`.
