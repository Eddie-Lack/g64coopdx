# One program with every mode

The Forge and the cheats go back into g64coopdx later. The game then gets a new main menu, in the style of Halo:
Reach's menus, with every mode in one program. This file holds the owner's decisions and the plan.

## The owner's decisions

The owner answered on 4 December 2026.

| Question | Answer |
| --- | --- |
| The main menu's entries | Singleplayer, Multiplayer, Level editor, Settings, Mods, Exit |
| The look | Reach's layout: the menu down the left, a panel on the right, a level behind. The game's own font and pills |
| The backgrounds | Scenes from the game's levels, flown through like the intro's fly-through, a different level on each page |
| May players edit in Multiplayer? | No. Only the level editor has edit mode |
| Singleplayer's tools (level select, cheats, the editor): the online game's rules, or the vanilla game's? | The online game's rules: a one-player session |
| The name of the Forge mode | "Level editor" for now |
| When to merge the Forge back into g64coopdx | Not yet, but soon |
| The menus to build | The six mockups made with the game's own bars, pointer and fonts over real levels (4 December 2026) |
| The canvas level, for now | Space boss 1's arena (level 38), with the boss removed, and music picked at random from other levels |
| The wording | Simple: "Edit level", not "Edit a level" |
| May invited friends edit in the level editor? | Yes, as the host can |
| Crystal cave in LEVEL SELECT on CHOSIS, which goes straight to the ending | Keep it in the list |

## What has to change

Today every choice on the start screen is one-way. A game never returns to the menu: leaving it ends the program.
Nothing tears a game down. The work goes in this order.

1. **Merge back as is.** Done in December 2026. Apply `git diff 2c60bb9..HEAD -- g64coopdx/` to g64coopdx and `-- glovebox/` to Glovebox,
   in separate pull requests. Keep g64coopdx's own `BASELINE_REF` (c592b7e), not this repository's. Move the Forge's
   docs into g64coopdx's docs and fix the headers that point to them. Name c592b7e's `weemitt/` as the merge base in
   `weemitt/SOURCE`: weemitt's history was rewritten, and its commit de065e3 no longer exists.
2. **Back to the menu.** Done. A teardown of an online game: the session, the host's and the client's game copies, the
   pack's ROM, the sound table, and the Forge's and the cheats' state. A teardown of solo: write the save, clear
   its state. The program's main loop becomes menu, mode, menu.
3. **The menu with today's modes.** Done, without the level editor's modes: its bars are gray. Singleplayer is SOLO. Multiplayer is HOST GAME and JOIN GAME. The level editor is
   a game alone with edit mode on. Settings opens today's settings. Mods lists the packs. Exit ends the program.
4. **The level editor.** Done. A one-player session with no network port and no input delay. A host flag for edit
   mode: on in the level editor, off in Multiplayer. That changes the protocol. A level and pack picker, edit mode on
   at the start, friends invited by room code, and the canvas as the base. The canvas is made from the ROM's level
   38, so a level saved from it holds game data. It stays on the machine that saved it and is never sent to a
   joiner. Editing the canvas with friends still works: each machine makes the canvas from its own ROM.
5. **Singleplayer with tools.** Done. A one-player session that starts from a save slot and writes its progress back to
   it. Level select and the cheats, with the online game's rules: a death takes no life, and an exit has no end
   screen. Vanilla SOLO and CHOSIS stay.
6. **Mods.** The game's part is done: list, choose, delete and check packs, downloads and the editor's saves.
   Glovebox's Export level pack learns to write a turned platform. Several packs in one game is later work: today a
   game has one pack.
7. **Live backgrounds.** Done. Each background level is built once from the power-on state and kept as a saved state.
   A scripted camera flies through it, with the game's sound off. The menu is drawn over the picture. The intro's
   fly-through has its own level, so it can't be reused for other levels.

## What was built (stage 6, the game's part)

- **A pack's page.** A on a pack on MODS opens its page. A on NONE still takes the choice away. The page's heading is
  the pack's name. Its panel shows FROM (FOLDER, DOWNLOADED or SAVED), LEVEL, GAME DATA (YES for a pack made from a
  level of the ROM), CHECK once checked, and CHOSEN for the chosen pack.
- **The bars.** CHOOSE chooses the pack for HOST GAME and goes back to MODS on its row; its value is CHOSEN for the
  chosen pack. PLAY plays it alone, as LOAD PACK does. EDIT opens it in the level editor, as EDIT PACK does; it is
  gray for a level the editor doesn't open. CHECK and DELETE are below. B goes back to MODS on the pack's row.
- **CHECK.** The checks a host runs before it offers a pack (`netplay_check_pack`, src/client/netplay.c):
  the files and models.bin's bank check, the level file's structure, the object ids against the level's banks, the
  retail banks' sprites, and models.bin's rules that need the ROM. It reads the pack into a copy of its own: the
  chosen pack stays. The bar's value is OK, or the failed check's name: FILES, SCRIPT, LEVEL FILE, OBJECTS, SPRITES,
  MODELS or ROM. A red note gives the reason, as a start's error is shown. The pack's row on MODS shows the result
  too: its letters get smaller instead of being cut.
- **DELETE.** It asks DELETE? with YES and NO, and NO is chosen first. YES removes the pack's folder
  (`g64_pack_delete`, src/client/packdir.h). Deleting the chosen pack sets the choice to NONE, and the choice
  isn't kept for the next start.
- **Who may delete.** Only the player's own packs: those directly in `packs` in the settings folder (downloads and the
  Forge's saves). The bar is gray for every other pack, such as the sample pack next to the program. A chosen
  download or save keeps where it comes from in the list (before, the loaded pack always showed as FOLDER).
- **The delete's safety.** The pack is named by the packs folder and one folder name, never by a free path. The name
  is one part of a path: not empty, not `.` or `..`, with no `/`, `\` or `:`, and with no dot or space at its end.
  The packs folder and the pack's folder must be folders, not links (`lstat` on Linux; on Windows a reparse point,
  which covers a junction, is refused). Every entry in the pack's folder must be a file. A link or a folder in it
  stops the delete before anything is removed. The files go first, then the folder, with the wide calls on Windows
  (`u8_remove`, the new `u8_rmdir`). tests/net/packdir_test.c tests the names, the escapes and the links.
- **The list stays in sync.** MODS, LOAD PACK, EDIT PACK, MY LEVELS, LEVEL EDITOR and SINGLEPLAYER read the packs
  again when they open, and so does a delete and the end of a wait (a download may have come in before a failed
  start). The menu already read them again after each game, so a new save shows. The choice and the checks' results
  stay with their packs. The packs of each folder are listed in the order of their folders' names.

## What was built (stage 5)

- **CONTINUE and NEW GAME.** Both are vanilla SOLO, the game as it is. CONTINUE goes on with the file played last,
  at once: the start screen presses CONTINUE and the file's slot in the game's own file select
  (`G64SoloContinue`, weemitt/src/game/g64solo.c). Its value is that file's name. It is gray until a file
  has been played. NEW GAME presses the game's own NEW GAME in its file select (`G64SoloNewGame`): the glove goes to
  the first empty file, and the player picks the file and types the name. The file played last is kept in
  `solo-last.txt` (1 to 6). Solo, LEVEL SELECT and CHEATS write it.
- **Solo's way back and sound.** Solo skips the game's title menu. When the game would start it again (B on the file
  select's bars, or QUIT GAME in the game's pause menu), solo goes back to the start screen as Leave does
  (`G64SoloBack`). Solo plays the game's music and effects through the online game's sound reader and sound player
  (`netplay_solo_sound_begin`, `netplay_solo_sound_frame`), with the player's volumes; `--no-sound` turns it off.
  The skip sets the game's master volumes where the title menu would leave them. The sound table's recording
  doesn't change solo's game: its memory hash is the same with and without it.
- **LEVEL SELECT.** Its page SAVE FILE lists the six files of solo's save, `eeprom-solo.bin`, with each file's levels
  done ("12/30"). An empty file is gray. CHOSIS is always there. The page opens on the file played last. Then the
  level page lists the levels as EDIT LEVEL does, without Space boss 2 (39). On CHOSIS, Crystal cave (8) goes on to the
  closing scene (level 47) within 200 frames, as in the game. On a file with 10 levels done it stays. A level starts a one-player session with no socket and no input
  delay (`netplay_start_single`, src/client/netplay.c). It has the online game's rules: a death takes no
  life, and an exit has no end screen. Edit mode is off. The session has no Invite. LEVEL SELECT offers no cheats:
  the Esc menu has no Cheats, and the host refuses every cheat request (`g64_ihost_set_cheats`).
- **CHEATS.** The same, with cheats. The Esc menu and its Cheats window open when the game starts.
- **LOAD PACK.** Lists every pack, with its level. A pack plays alone in the same kind of session, at its level. No
  save file takes part. It is gray with no pack.
- **The start.** The session starts with the file's progress, on the host and on the client: the levels done, the
  levels with all garibs, the hub's target and level, and the worlds done (`g64_instances_start_progress`). The file
  is read when the level is picked (`g64_slots_read`, src/client/soloslots.c).
- **What is written back.** The session's progress: the level bits, the all-garib bits, the hub's target and the hub's
  level. The bits are joined with the file's (OR), and the hub's two numbers take the larger value. Nothing else
  changes: not the name, the score, the lives, the difficulty, the visited bits or the sound. The file's checksum is
  made again with the game's own CRC. The vanilla game then takes the file as its own.
- **Cheats.** A cheat changes no progress by itself: the progress comes only from the game's save at an exit. A level
  finished with a cheat's help still counts. "Unlock all levels" changes where an exit to the hub leads, not the file's
  bits.
- **Any level on any file.** LEVEL SELECT opens every level on every file. A level finished there counts for the file,
  even one the file hadn't reached. That is the design: the file is the player's own.
- **When.** After each exit of the session, and once more when the session ends. Each write reads the file again
  first. A write that changes nothing writes nothing. The first write of a session keeps the file as it was, as
  `eeprom-solo.bin.bak`. CHOSIS, an empty file and a file with a wrong checksum are never written.
- **The canvas's song.** A save from the canvas gets `canvas.txt` in its folder. A pack of level 38 with that file
  plays a song chosen by the session's seed, as the canvas does. Only the host reads the file. Its session flag
  `G64_FLAG_CANVAS_SONG` gives the song to every machine.
- **The backgrounds.** The first page's camera looks from side to side over Atlantis 1's beach. The level editor's
  circles Pirates 3's start and shows its walkways.

## What was built (stage 4)

- **The bars.** LEVEL EDITOR has CANVAS, EDIT LEVEL, EDIT PACK and MY LEVELS. CANVAS starts the canvas. EDIT LEVEL
  lists the game's levels from Hub 1 to Space 3, without Space boss 2 (39). Level 39 is a scene: the game goes
  on to level 40 by itself, at about frame 650, and edit mode never starts there. Edit mode starts in Crystal cave
  (8) at once, and in Atlantis bonus (14) after its opening, about 150 frames in. EDIT LEVEL puts the player's own pack away: the game's own level is edited, and the
  pack comes back after the game. EDIT PACK lists every pack, and MY LEVELS the Forge's saves (folders named
  `forge-`). A pack of a level the editor doesn't open is gray. EDIT PACK and MY LEVELS are gray with no pack. B on
  the game's wait goes back to the bar that started it.
- **The session.** `netplay_start_editor` (src/client/netplay.c) hosts a session with no socket: no
  network port, no relay, input delay 0. It starts at once, with 8 places. Every edit is still a session event on a
  confirmed frame, through the host's local queue. The command line has the same: `--canvas`, `--edit-level N` and
  `--try-pack DIR`.
- **Edit mode.** The session's flags have `G64_FLAG_EDIT` (the level editor), `G64_FLAG_CANVAS` (the canvas) and
  `G64_FLAG_CANVAS_SONG` (a save of the canvas, with the canvas's song). The
  host refuses every Forge message without the edit flag. The flag comes from the start bar: MULTIPLAYER never sets
  it, and a joiner can't change it. The protocol is 20. In the level editor the player is in edit mode at the start,
  as soon as the game lets them. Tab, Back and the Esc menu's Forge work only there.
- **Invite.** The pause menu has Invite in the level editor, for the host. It opens a socket and a room at the relay
  for the running session, and gives the room code in the chat and on the item ("Room ABC123"). Friends join it with
  JOIN GAME, as a game that has started, and start in edit mode too. The host's input delay stays 0. A friend plays
  with their own input delay. The room is never on the list of open games, even with LISTED on YES. A session with a
  pack that can't be sent has no Invite.
- **The canvas.** Level 38's file without the boss: its two enemies (the robot and the evil glove), the puzzle that
  starts the boss's scene, the scene, and the three platforms that only the robot moves (tags 1 to 3, the robot's feet
  and a ball piece, under the floor). The floor, the walls, the doors, the hoop, the lights, the fog and the backdrop
  stay. Every machine makes it from its own ROM (`g64_canvas_strip`, src/client/canvas.c), so it is the
  same everywhere and inside the hash. What stays is one platform (the spinning hoop, without collision), 14
  landscape pieces (the floor, the walls and the doors), two lights, the backdrop and the fog. The doors are
  scenery: they stay shut, and no puzzle is left to open them. The level has no exit and no trigger. With the puzzle
  gone, the camera keeps the level's own height and distance. Two players played it for 5400 frames with no desync:
  the glove walks and the camera follows.
- **The canvas's music.** The session's start message carries a seed. The canvas plays one of the songs of the
  game's ordinary levels (the hubs, the worlds' levels, the cave and the training course), chosen by the seed. Each
  machine gets the same song.
- **Saves.** A save from the canvas is a normal pack named "Forge Canvas", with level 38. It holds most of level 38
  of the ROM, so it is ROM-derived and stays on this machine.

## What was built (stages 2, 3 and 7)

- **The way back.** `netplay_end` (src/client/netplay.c) ends an online game: the session, the instances,
  the boot and view states, the pack's ROM, the sound reader and its songs, the Forge's and the cheats' state, and the
  per-game settings of the instances. The engine reads the player's own ROM again. Solo writes its save. The game's
  own state comes back from the state saved before the first start screen. `main` in platform.c loops: menu, mode,
  menu. The pause menu's Leave and solo's new Esc menu **Game**, **Leave** go back to the menu.
- **A start that fails.** A game from the menu that fails to start (`netplay_begin`) goes back to the menu. The way
  back ends what the start made, and the first page shows the reason in red. A game from the command line still ends
  the program. `G64_TEST_NO_START` makes the first start fail, for `make menu`.
- **The pause menu in a game's first seconds.** The online game takes the controller as read once for each window
  frame. Each game frame writes the game's own input into `port_buttons`, and a second game frame in the same window
  frame read that input. A held Start then came back as a new press, and the pause menu closed as it opened. Letting
  go of the mouse when the menu opens is slow enough for two game frames: in the level editor's opening it happened
  almost every time.
- **Paths on Windows.** SDL gives paths in UTF-8. `weemitt/src/port/u8file.h` opens them with the wide calls on
  Windows: solo's save with its `.tmp` and `.bak` files, the start screen's files, the pack folders' list, the
  canvas's mark and the packs' own files. A folder name with letters outside the ANSI code page works.
- **What was never undone before:** the session's quit flag, the instances, the boot and view states, the copies of
  the sound and the rollback checks, the engine's ROM (it stayed on the pack's), the instances' globals, the start
  screen's fast mode, the level seen by the online game's view (kept by the engine's address), and the state from
  before the start screen (freed after the first visit).
- **The menu.** The first page has SINGLEPLAYER, MULTIPLAYER, LEVEL EDITOR, SETTINGS, MODS and EXIT on the game's
  bars, down the left. The screen shows up to five bars, with a clear gap between them. A page with more scrolls: its
  bars follow the choice, the wheel and the mouse. Dark glass panels at the right show the player and the friends (the
  players of the last online game, kept in `friends.txt`), the room and its players while a game waits, and the packs
  on MODS. A tag at the top right names the level behind the page.
- **The backgrounds.** Each page has a level: the first page Atlantis 1, SINGLEPLAYER and its pages Prehistoric 1, MULTIPLAYER and
  its pages Carnival 1, LEVEL EDITOR Pirates 3, SETTINGS Fear 1 and MODS Space 1. A level is built the first time
  its page shows: power-on, the level's start, then 240 frames without input. Its state is kept. Each frame loads it,
  draws it from a scripted camera, and loads the start screen's state again. Each level has its own camera. Most
  stand above the level's start, drift on a small circle and turn slowly, looking out and down. Fear 1's circles the
  start. The glove, the ball and the counts aren't drawn. The level's logic never runs again, so it makes no sound.
  All of it is freed when a game starts.
- **The cost.** About 7.2 to 7.5 MB and 22 to 65 ms for each level, the first time its page shows. Six levels are
  44 MB.

## Game modes: Flood and Clones

Two game modes, written from scratch as packs of a script alone (`packs/flood`, `packs/clones`).
A pack of a script alone has no level of its own: its `pack.txt` names no level, and its script plays in the game's
own levels. MODS shows ALL LEVELS as its level. docs/playing-online.md ("Game modes") says how the modes
play, and docs/scripts.md ("Calls for game modes") lists the new script calls.

- **The game's part** (`g64mods.c`): a flat surface of water or lava drawn over the whole level, the level's exits
  held shut, up to 64 clones that follow a player's path, the garibs' state and color, a kill, and a glove sent back
  to the level's start. Their state is part of the hash that machines compare. Rollbacks take it back.
- **Flood.** The flood rises from 150 below the start to just below the exit. A glove under it dies. A death drops
  the flood to 150 below that player's checkpoint, 150 deeper for each death there. All players in a level share
  one flood.
- **Clones.** Each player has three clones, 4, 7 and 10 seconds behind. A clone's touch kills its own player. 6
  purple garibs at most, picked with the script's seeded random numbers. Taking all of them removes every clone and
  opens the exit. 3 lives per level; with none left, the player starts the level again with 3 lives.
- **Tests.** `make mods` (tests/rom/mods.c) plays both with two players over a lossy network.

### Open questions for the owner

| Question | Today |
| --- | --- |
| Which levels get a flood | 8 levels that climb from the start to the exit: Atlantis 1 and 2, Carnival 1, Pirates 2 (water); Prehistoric 3, Fear 2 and 3, Space 3 (lava). The others play as usual |
| How fast each flood rises | 2200 to 3400 frames (about 2 to 3 minutes) from the start to the exit, after 10 seconds. Not tuned by play |
| What a death under the flood does | The glove goes back to its checkpoint, and the flood drops below it. Another choice: the player leaves the level |
| How a flood is drawn | A flat grid of our own, colored and pulsing. The Prehistoric bonus's death plane is a turning cylinder in that level's own banks: it can't be used in other levels |
| What happens when a player's lives run out in Clones | The player starts the level again from its start, with 3 lives. Another choice: back to the hub |
| Whose path the clones follow | Each player's own clones follow that player and touch only that player |
| Purple garibs | Shared: anyone can take them, and the clones go for everyone when all are taken |
| Clones at the start | They start once the glove has moved a few steps from where it came into play |
| Clones' look | The glove's model, dark purple. The legs keep their own colors |

## What is left

- LEVEL SELECT starts at the level's start. It has no checkpoint picker.
- The score, the lives and the garib counts aren't written back: the session's progress has only the levels and the
  hub.
- A file's difficulty plays no part in LEVEL SELECT: the online game's rules have no lives.
- LOAD PACK plays one pack. Several packs in one game is later work.
- The canvas is level 38 for now. A flat canvas with a grid and a death plane is stage 5 of [forge.md](forge.md).
- Invite needs the relay. Without it, the pause menu's Invite says that the relay didn't answer.
- A pack's folder that holds a folder or a link can't be deleted from MODS. The player removes it by hand.
- CHECK runs when the bar is pressed, and the results are forgotten after a game. A pack isn't checked on its own.
- JOIN GAME's bar for a listed game is narrower than before: a long title is cut short.
- Under Xvfb a host's window draws black once a second program's window opens over it. The old start screen does
  the same. The test reads the host's count of players from its log.

## Risks

- A later pull from weemitt must be merged by hand in `src/port/platform.c` and `src/port/menu.cpp`.
- Each new host flag or message changes the protocol. Older builds can't join.
- The Windows program has not been tested in the container: Wine crashes there. The ROM tests ran their Linux halves
  only.
