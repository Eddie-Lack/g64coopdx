# Flood

A game mode for g64coopdx: a pack of a script alone. Water or lava rises through the level from below. A glove under
it dies. Race to the exit. [playing-online.md](../../docs/playing-online.md#flood) says how it plays.

| File | What |
| --- | --- |
| `pack.txt` | The pack's name. It names no level: the script plays in the game's own levels |
| `script.lua` | The script, written from scratch. Its table `LEVELS` lists the levels with a flood, their kind and how long the flood takes to rise |

Make it again with `g64pack make packs/flood --name Flood --script packs/flood/script.lua`. `make mods` tests it with
two players and the ROM (`tests/rom/mods.c`).
