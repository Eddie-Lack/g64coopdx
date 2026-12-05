# Guide for agents

g64coopdx is an online co-op version of Glover (N64, USA, NGVE) on PC, with mods. It builds on weemitt, the native
PC port. Read this file, then docs/ (start with docs/discovery/README.md).

The repository holds the design in docs/, g64coopdx's own code in `src/`, `tests/` and `tools/`, the sample pack in
`packs/`, the lobby server and its relay in `server/`, and `weemitt/`. `weemitt/` is g64coopdx's own copy of weemitt
(a `git subtree`; `weemitt/SOURCE` says which weemitt it was last merged with). Co-op changes the game code in the copy. The work
follows docs/discovery/roadmap.md. Each phase's section there says what's done and what's left.

## Rules

- **Never commit a ROM**, anything made from it (banks, textures, sounds, levels, memory dumps, savestates,
  recordings that hold memory), or a save file. The program reads the player's own ROM at start-up.
- **Never send game data over the network.** Only inputs, session messages, hashes, chat and level packs that hold
  no game data cross it.
- **Never use leaked original source code**, the N64 SDK's source (libultra, libaudio, libmus), or code from other
  ports, sm64coopdx and its CoopNet included. Study their design and docs only. Write the code from public
  documentation or your own design. The owner's own projects (weemitt, gloveworld, Glovebox) are not other ports:
  their code may be used.
- **Never commit a secret.** Tokens and keys live in the hosting provider's secrets and in GitHub's repository
  secrets (docs/hosting.md).
- **This file's rules win over `weemitt/ROBOTS.md`**. That file is weemitt's own, and its rules for an exact copy of
  the original game (the memory layout rule, weemitt's baseline, the frame-rate and emulator checks) do not apply
  here. Its rules on the ROM and on leaked or other ports' code agree with this file.
- **Game changes go in `weemitt/`, and only there.** Keep co-op code in its own functions and files where you can.
  Later fixes from weemitt then merge more easily. Record each pull from weemitt in `weemitt/SOURCE`.
- **Pointers in the game's memory must point into `port_ram`.** On the 64-bit builds a stored pointer is an offset
  into it. Put new players' state on the game's heap. Growing a global means regenerating `gen/`.
- **g64coopdx keeps its own baseline.** It is the commit named by `BASELINE_REF` in `weemitt/tools/regress.py`.
  Today that is the commit that added the copy, so the logic is still weemitt's at one player. Move it only when a
  change is meant to alter the game, and say so in the commit. Recording the baseline needs that commit: in a shallow
  clone, fetch it first (`git fetch origin c592b7efa902907779c1f477ef7b5e236d37ff0b`).
- **The online game is exact.** It runs whole frames only (`deltaTime` 1). Two machines with the same inputs must
  give the same state hash every frame, on Linux and Windows. A change that breaks this is a bug, even if it fixes
  something else.
- **One instance per occupied level.** State shared between levels (the save, the world, who is where) changes only
  through session events that the host puts into an instance's confirmed inputs at a frame.
- **Everything from the network is untrusted.** Check every length, count, index, frame number, string and path
  before use. Clamp inputs to what a controller can give. Every parser has a fuzz target.
- **Scripts are deterministic.** The Lua sandbox gives no clock, no address, no unseeded random number and no
  system call. Lua's state lives in the game's arena, inside the savestate.
- **The Windows program comes first.** Test it under Wine or on Windows.
- Write all prose (docs, comments, commits, pull requests) in plain language (ISO 24495-1): short sentences, one idea
  each, terms defined on first use. American English. No em dashes. No AI model names.
- Do not end sentences with a purpose clause that explains why the preceding detail matters. State the fact and
  stop.
- Comment code where the reason isn't obvious, in plain sentences.
- The project's own code is MIT (`LICENSE`). Vendored code keeps its license; list it in `THIRD_PARTY_NOTICES.md`.

## Pull requests

- Merge your own pull requests once they are ready. No one else reviews them.
- A pull request is ready when CI passes and nothing is left to fix.
- After a merge, restart your branch from the latest `main` before the next change.

## Everyday work

    make client        # the online program: weemitt/build/studio64/weemitt-studio (docs/playing-online.md)
    make headless      # the game without a window: weemitt/build/headless64/weemitt
    make game          # the game for Linux: weemitt/build/linux64/weemitt (needs SDL2)
    make windows       # the game for Windows: weemitt/build/windows64/weemitt.exe (needs MinGW-w64 and SDL2)
    make crossbuild    # the Linux and Windows builds give equal states and hashes (needs the ROM and Wine)
    make savestates    # the brute forcer's engine and savestates at 64 bits, for Linux and Windows
    make savestates-test   # its tests, the Windows program under Wine (needs the ROM)
    make rollback-game # the rollback core with the real game, on Linux and under Wine (needs the ROM)
    make sound         # the online game's sound through rollbacks, on Linux and under Wine (needs the ROM)
    make twoplayers    # players who join and leave a game, the pause menu, the cave, exits; enemies, puzzles, respawns, hazards, garibs, pick-ups, bosses, bonus levels, the look-around mode, tips, cameos, each player's ball texture, each player's glove and ball models and the any-ball rule with two players; the frame's limits with 16; Linux and Wine must print the same (needs the ROM)
    make levelstart    # every level built from the power-on state gives the same hashes, on Linux and Wine (needs the ROM)
    make meshguards    # the game with meshes that have no texture coordinates and no colors, as a pack's; Linux and Wine (needs the ROM)
    make levcheck      # the level file check reads every level as the game's parser does; its object ids are the ones FindObject is asked for, in the banks LoadLevel loads; Linux and Wine (needs the ROM)
    make rombanks      # the index of the ROM's banks and the FLA2 reader against the game's loaders, on Linux and Wine (needs the ROM)
    make bankwalk      # a pack's own banks loaded by the game: the loaders change the shadow walk's words; they play as scenery; the heap with 16 players; the collision planes' limits; Linux and Wine (needs the ROM)
    make packbanks     # retail banks that a pack names, in the game's table: each bank's cost; every bank, 4 at a time, in every level with 16 players; retail objects as scenery; the client's rule for retail object banks against the game; the ball's and hand's names; save and load; the level's end; Linux and Wine (needs the ROM)
    make models        # may a pack's models be platforms: platforms, bridges, debris and water with identity rotation keys give equal output on Linux and Wine (needs the ROM)
    make bots          # every level with 8 and with 16 players who play at random, and level 14 with the seeds that broke the frog's tongue; on Linux and Wine (needs the ROM)
    make forge         # the Forge's edits with two players, a late joiner and a player alone: moves, turns, adds, deletes, locks and undo with equal states and 0 hash mismatches; every level written without edits; Pirates 3 edited, saved and played from the saved file; edits refused without edit mode; the canvas played by two players, and its save kept on the machine; Linux and Wine must print the same (needs the ROM)
    make forgewindow   # the Forge's edit mode in the window: keyboard and mouse, a virtual two-stick pad, the palette, a save and the saved pack played, then a level editor that invites a joiner through a local lobby, a saved canvas that keeps the canvas's song, and a game of MULTIPLAYER without edit mode; Linux, under Xvfb (needs the ROM and xdotool)
    make cheats        # the start level and the cheats with three players and a late joiner: each cheat of the game's list, the session's cheats, health, checkpoints and the level select give equal states and 0 hash mismatches; a player who may not use cheats is refused, also with a forged message; a save file's start progress, and a host with cheats off; a cheat on one machine alone shows as mismatches; Linux and Wine must print the same (needs the ROM)
    make cheatswindow  # HOST GAME's LEVEL bar and the Cheats window in the window: a host and a joiner through a local lobby, the start screen's keys and the mouse; a pack with a start level; Linux, under Xvfb (needs the ROM and xdotool)
    make instances     # players moving between instances of the real game, on Linux and Wine (needs the ROM)
    make swaps         # every level with every other level's file in its place: played or stopped, never a crash (needs the ROM)
    make scenery       # level files with hundreds of scenery objects, in 10 levels, also with 16 players: played or stopped, never a crash; Linux and Wine must print the same (needs the ROM)
    make solosave      # solo keeps its save: play, save, quit, start again; CHOSIS comes back; damaged files; LEVEL SELECT and CHEATS write a file's progress back, and the vanilla game takes it; CONTINUE and NEW GAME; B and QUIT GAME back to the start screen; solo's sound; Linux and Wine, under Xvfb (needs the ROM)
    make startscreen   # the start screen's wait pages, chat typed after the start screen and with the chat key, a removed player, a host who leaves, the controller's letters, a room code with stray letters, a pack alone from HOST GAME, the questions of Leave and of Esc on HOSTING, F11 and an old Menu music setting, the glove's depth, the menu music, a glove model changed in a game, the Escape menu during play; Linux, under Xvfb, through a local lobby (needs the ROM and xdotool)
    make menu          # the start screen's menu: every page (MENU_SHOTS=DIR takes a picture of each, and adds a listed game's host and joiner), EXIT, ten rounds of host, SINGLEPLAYER's NEW GAME and join with equal hashes and no growth in memory, the level editor's pages and each of its starts, SINGLEPLAYER's LEVEL SELECT, CHEATS and LOAD PACK, a start that fails, MODS's pack pages with CHECK on a good and a broken pack and a pack of a script alone, DELETE of a download and a Forge save, EDIT, and PLAY of a pack of a script alone, the mouse; Linux, under Xvfb (needs the ROM and xdotool)
    make mods          # the game-mode packs Flood and Clones with two players over a lossy network: death under the flood and its drain below the checkpoint, a level without a flood, a clone's touch, the lives limit, the purple garibs that remove the clones and open the exit; 0 hash mismatches; Linux and Wine must print the same (needs the ROM)
    make regress       # the game's logic against g64coopdx's baseline (needs the ROM; records it on the first run)
    make server        # the lobby server: build/lobby (needs Go)
    make test          # the server's checks, the rollback core's loopback tests and the UDP tests; no ROM needed
    make test-windows  # the loopback tests as a Windows program under Wine; its hash must equal Linux's
    make fuzz          # the message parsers, the bank check, solo's save file and the scripts' sandbox under libFuzzer (needs clang)
    make image         # the lobby server's container image (needs Docker)

CI (`.github/workflows/ci.yml`) runs the tests, also under Wine, and fuzzes the parsers. It builds the server and the
game's headless and Windows library builds on every pull request, and publishes the image from `main`. The ROM checks
run locally: set `GLOVER_ROM`.

## Where things go

| What | Where |
| --- | --- |
| The lobby server | `server/` |
| Where the services run, and how to deploy them | docs/hosting.md |
| The design and the roadmap | docs/discovery/ |
| The Forge (the level editor in the game) and the main menu: their design, plans and what was built | docs/forge/ (start with `forge.md`) |
| A change to the game's logic (from phase 0) | `weemitt/`, g64coopdx's copy |
| The rollback core, and the real game behind it | src/rollback (`rollback.h`, `engine_game.h`) |
| The toy game, the loopback tests, fuzz targets | tests/toy, tests/net, tests/fuzz |
| Tests that need the ROM (they skip without it) | tests/rom |
| More than one player in the game (the swap prototype) | weemitt/src/game/g64players.c |
| The UDP transport (direct mode) | src/net (`udp.h`) |
| The direct-mode session (hello, welcome, start, game messages) | src/session (`session.h`) |
| The session's encryption, and the library it uses | src/session (`seal.h`), `third_party/monocypher` |
| The online mode of the window program | src/client (`netplay.h`), built into weemitt's studio (`make client`) |
| Instances: one game per occupied level, and moving players between them | src/client (`instances.h`, `imsg.h`) |
| The online game's sound: the reader and the real sound player | src/client (`sound.h`, `soundout.h`); the table in weemitt/src/port/soundtable.h |
| Level packs: the reader, the format, and the tool that makes them | src/client (`pack.h`), docs/discovery/level-pack.md, tools/g64pack.c (`make packtool`) |
| The sample pack, Garib Island: its files, its Glovebox source (`level.xml`, written from scratch) and its raft model (`models/make_raft.py`, drawn from scratch) | packs/garib-island; docs/discovery/model-banks.md ("The sample pack"); the test `sample_pack` in tests/rom/instances.c |
| The check of a level file's structure, and what a level file must not do | src/client (`levcheck.h`), docs/discovery/level-file-safety.md |
| The bounded reader of compressed (FLA2) banks, and the index of the ROM's banks (ids and hashes) | src/client (`fla2.h`, `rombanks.h`; the game's ranges in `rombanks_game.c`), docs/discovery/model-banks.md; the test tests/rom/rombanks.c |
| The check of a pack's models.bin (its header, texture bank and object bank), and its rules that need the ROM | src/client (`bankcheck.h`), docs/discovery/model-banks.md; the test tests/net/bankcheck_test.c, the fixture tests/fixtures/cube.models.bin |
| The game's bank switch as a table, for programs that don't link the game (the pack tool, tests) | src/client (`bankranges.h`, `bankranges_table.c` written by tools/gen_bankranges.py); `make rombanks` compares it with the game |
| The level file's object ids against the banks the level will have, and each level's object banks | src/client (`g64_pack_check_ids` in `pack.h`; with the committed tables, as the pack tool and the host before its offer run it, `packrom.h`; the table `g64_level_object_banks` in `bankranges.c`), weemitt/src/game/g64packbanks.c (`G64LevelBankNumbers`), docs/discovery/model-banks.md; `make levcheck` |
| The shadow walk (a copy of the game's bank loaders that stops at any access outside the bank), and the maker of test banks | tests/fuzz (`bankwalk.h`, `bankcheck_fuzz.c`), tests/net/bankbuild.h |
| A pack's own models in the game: where its banks are, their load into free slots, and the test against the shadow walk | weemitt/src/game/g64packbanks.c (`G64SetPackModels`, `G64LoadPackBanks`), src/client (`instances.h`, `g64_instances_pack_models`); the test tests/rom/bankwalk.c |
| Retail banks a pack names: the table on the game's heap, its load, and the lookups in it | weemitt/src/game/g64packbanks.c (`G64SetPackRetail`, `G64PackTexture`, `G64PackObject`), the hooks in weemitt/src/game/banks.c (`FindTexture`, `FindObject`), src/client (`g64_instances_pack_retail`; the rule for their sprites' textures, `g64_pack_check_retail_sprites` in `packrom.h`, with `g64_level_texture_banks` in `bankranges.c`); the test tests/rom/packbanks.c |
| Scripts: Lua in the game, what a script may call, and the sandbox's test | weemitt/src/port/g64lua.c, `weemitt/third_party/lua`, docs/scripts.md, tests/net/lua_test.c |
| The start screen's menu: its pages (first page, singleplayer, multiplayer, level editor and its level and pack lists, settings, mods, host, join), its panels and level tag, and the game's title screen that draws them | weemitt/src/port/g64launcher.cpp (`build_page`), weemitt/src/game/g64title.c (`G64TitleLayout`, `G64TitlePanel`, `G64TitlePanelsDraw`); the reset after it in weemitt/src/port/platform.c (`g64_title_begin`, `g64_title_end`); tests/rom/menu.py (`make menu`) |
| The start screen's mouse: the bars' places, the hit test and the glove pointer | weemitt/src/game/g64title.c (`G64TitleHit`, `G64TitlePointer`), weemitt/src/port/g64launcher.cpp (`launcher_run`, `mouse_picture`); the `mouse` round of tests/rom/menu.py |
| The levels behind the menu: each built once from power-on and kept as a saved state, drawn from a circling camera before the page | weemitt/src/port/platform.c (`g64_backdrop`, `backdrop_draw`), `G64MenuBackdropView` in weemitt/src/game/g64camera.c, the frame in parts in weemitt/src/gfx/gfx.c (`gfx_draw_frame_begin`, `gfx_draw_frame_part`, `gfx_draw_frame_end`) |
| Back to the menu: the end of an online game (everything netplay_begin made) and of solo, and the main loop of menu, mode, menu | src/client/netplay.c (`netplay_end`), weemitt/src/port/platform.c (`main`, `menu_again`), weemitt/src/port/menu.cpp (`menu_offer_leave`, solo's **Game**, **Leave**) |
| A game from the menu that fails to start: back to the menu with the reason | weemitt/src/port/platform.c (after `netplay_begin`), `g64_launcher_error` in weemitt/src/port/g64launcher.cpp; `no_start` in tests/rom/menu.py (`G64_TEST_NO_START`) |
| MODS's pack pages: CHOOSE, PLAY, EDIT, CHECK (the checks a host runs before its offer) and DELETE; the packs the player owns and the safe removal of their folders | weemitt/src/port/g64launcher.cpp (`PAGE_MOD`, `refresh_packs`, `check_pack`, `delete_pack`), src/client/netplay.c (`netplay_check_pack`, `netplay_pack_game_data`), src/client/packdir.h (`g64_pack_delete`, `g64_pack_owned_name`); tests/net/packdir_test.c, `mods` in tests/rom/menu.py |
| Files named by UTF-8 paths, with the wide calls on Windows | weemitt/src/port/u8file.h (`u8_fopen`, `u8_replace`, `u8_opendir`, `u8_rmdir` and the others) |
| The glove and ball models a player chooses, drawn only in views online | weemitt/src/game/g64models.c (`G64ActorModel`, the lists), the hook in weemitt/src/game/object.c (`DrawActor`); the test tests/rom/playermodels.c |
| Solo from the start screen: straight to the file select, the complete file CHOSIS, and solo's save file | weemitt/src/game/g64solo.c, the hooks in weemitt/src/game/main.c (`RunGameInit`) and weemitt/src/game/frontend.c (`DrawScreen`, the file names); the save file in weemitt/src/port/platform.c (`load_solo_save`, `write_save`); the test tests/rom/solosave.py (`make solosave`) |
| Singleplayer's tools: CONTINUE (the last file, pressed in the game's file select), LEVEL SELECT, CHEATS and LOAD PACK as one-player sessions, the save file read and written from outside the game | src/client/netplay.c (`netplay_start_single`, `single_write_back`), src/client/soloslots.h (`g64_slots_read`, `g64_slots_merge`), the start progress in src/client/instances.h (`g64_instances_start_progress`), the host's cheat switch (`g64_ihost_set_cheats`); weemitt/src/game/g64solo.c (`G64SoloContinue`), the hook in weemitt/src/game/frontend.c (`SlotSelRun`), the file in weemitt/src/port/platform.c (`port_solo_save_read`, `port_solo_save_write`); tests/net/soloslots_test.c, tests/rom/solosave.py, tests/rom/menu.py, tests/rom/cheats.c |
| The free camera: this machine's own camera, which draws only its player's view and turns the stick; the view's hold on the game's camera | src/client/freecam.h, weemitt/src/game/g64camera.c, the view in src/client/netplay.c (`netplay_frame`); tests/net/freecam_test.c, `free_camera` in tests/rom/instances.c |
| The player's choices during a game: the Esc menu's Player window, and the profile message that takes them to the host | weemitt/src/port/menu.cpp (`player_window`), weemitt/src/port/g64launcher.h (`g64_set_model` and the others), src/session/session.h (profile) |
| Mouse and keyboard: the mapper from mouse and keys to controller input, the wheel's zoom as C-down presses, and its tests | weemitt/src/port/mouselook.c (`mouselook.h`, `ml_wheel`), the events and the grab in weemitt/src/port/platform.c; each player's zoom step in weemitt/src/game/g64players.c (`G64PlayerCameraZoom`) and src/client/netplay.c (`netplay_camera_zoom`); tests/net/mouselook_test.c, tests/rom/mouselook.c (`make twoplayers`) |
| The Forge's game side: parked players (edit mode), each object's ref and state, moves, turns, adds, deletes, locks, the palette, the Forge's hash | weemitt/src/game/g64forge.c (`g64forge.h`), the parking in weemitt/src/game/g64players.c (`G64ForgePark`, `G64ForgeUnpark`), the gate in weemitt/src/game/main.c; the hooks that give refs in platform.c (`AddPlatform`, `SubPlatform`) and collect.c (`AddGarib`, `AddCollectable`, `SubCollectable`); an added object's tokens through the parser in parse.c (`G64ParseObject`, `ParseTokenMake`, `ParseTokenPlatformTurn`) |
| The Forge's saved level: the level file from the level's own file and the edits, the pack it goes into, and the rule that a level made from the ROM's never travels | src/client (`forgelev.h`; `g64_pack_make`, `g64_pack_save`, `g64_pack_rom_derived` in `pack.h`; `forge_save` in `netplay.c`), docs/discovery/level-pack.md ("Packs that the Forge saves"); tests/net/forgelev_test.c, tests/fuzz/forgelev_fuzz.c (`make fuzz-forgelev`), `saving` in tests/rom/forge.c |
| The Forge's edits on the network: the forge and forgeack messages, event 0x05, the host's checks and versions, each player's undo and redo | src/client (`forge.h`; on frames in `instances.c`: `apply_forge`, `g64_ihost_tick`, `host_on_final`); tests/net/forge_test.c, tests/fuzz/forge_fuzz.c (`make fuzz-forge`), tests/rom/forge.c (`make forge`) |
| The level editor: the session alone with no socket, the edit and canvas flags and the seed, the host's refusal without edit mode, the pause menu's Invite | src/client (`netplay_start_editor`, `netplay_invite` in `netplay.c`; `g64_ihost_set_edit` in `instances.h`), src/session (`G64_FLAG_EDIT`, `G64_FLAG_CANVAS`, `G64_FLAG_CANVAS_SONG`, `g64_session_seed`, `g64_session_set_socket` in `session.h`); the options `--canvas` and `--edit-level` in weemitt/src/port/platform.c; tests/net/session_test.c, tests/rom/forge.c, tests/rom/forge_window.py |
| The canvas: level 38 without its boss, made on every machine from its own ROM, and its song from the session's seed | src/client (`canvas.h`), weemitt/src/game/g64forge.c (`G64SetCanvas`, `G64LevelSong`), the hook in weemitt/src/game/game.c (`PrepareSong`); `canvas` in tests/rom/forge.c, tests/fuzz/forgelev_fuzz.c |
| The Forge's edit mode in the window: the toggle, the edit camera, the pick, the drag, the panel, the palette | src/client (`netplay.h`, the `netplay_forge_` functions; `editcam.h`), weemitt/src/port/platform.c (`forge_key_event`, `forge_mouse_event`, `forge_poll`), weemitt/src/port/menu.cpp (`forge_panel`); tests/net/editcam_test.c, tests/rom/forge_window.py (`make forgewindow`) |
| The Forge's back sides: culled faces drawn see-through in edit mode, on this machine only | src/client/netplay.c (`netplay_forge_back_faces`), weemitt/src/gfx (`gfx_set_back_faces`; `flush_back` in gfx_render.c), the Back sides box in weemitt/src/port/menu.cpp; the `back` round of tests/rom/forge_window.py |
| The level an online game starts in: HOST GAME's LEVEL bar, `--start-level`, and the world and progress that go with a level | weemitt/src/port/g64launcher.cpp (`R_LEVEL`), weemitt/src/port/platform.c, src/client (`netplay_set_host_level`, `netplay_set_start_level` in `netplay.h`; `g64_level_world`, `g64_start_progress` in `imsg.h`); `start_level` in tests/rom/cheats.c, tests/rom/cheats_window.py |
| Cheats in the game: the session's held cheats, a cheat for one game, health, checkpoints, a player sent to a level, the cheats' hash | weemitt/src/game/g64cheats.c (`g64cheats.h`), `G64CheatSend` and `player_sent` in weemitt/src/game/g64players.c, `G64CheatBits` in weemitt/src/game/game.c, the level's start in weemitt/src/port/frame.c |
| Cheats on the network: the cheat and cheatack messages, event 0x06, who may ask, the host's cheat state in a move | src/client (`cheats.h`; in `instances.c`: `g64_ihost_cheat`, `apply_cheat`, `g64_iclient_cheat`; `G64_MOVE_CHEATS` in `imsg.h`); tests/fuzz/cheats_fuzz.c (`make fuzz-cheats`), tests/rom/cheats.c (`make cheats`) |
| The Cheats window | src/client (`netplay.h`, the `netplay_cheat_` functions), weemitt/src/port/menu.cpp (`online_cheats_window`); docs/playing-online.md ("Cheats"); tests/rom/cheats_window.py (`make cheatswindow`) |
| Game modes: what a script may change for one (a surface drawn over the level, the exits held shut, clones that follow a player's path, the garibs' state and color, a kill, a glove sent to the level's start) and their hash | weemitt/src/game/g64mods.c (`g64mods.h`), `G64KillPlayer`, `G64PlayerDying`, `G64PlayerToStart` in weemitt/src/game/g64players.c, the calls in weemitt/src/port/g64lua.c, the colored garibs' drawing in weemitt/src/game/overlay.c (`PrintSprite`); docs/scripts.md ("Calls for game modes"); tests/net/lua_test.c, tests/rom/mods.c (`make mods`) |
| Packs of a script alone (no level of their own), and the game modes Flood and Clones | src/client/pack.c (a manifest without `level`), the offer in src/session/session.c (`level_sizes_ok`), `ALL LEVELS` in weemitt/src/port/g64launcher.cpp; packs/flood, packs/clones; docs/discovery/level-pack.md ("A pack of a script alone"), docs/playing-online.md ("Game modes") |
| How players host and join | docs/playing-online.md |
