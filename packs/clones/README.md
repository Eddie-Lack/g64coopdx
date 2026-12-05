# Clones

A game mode for g64coopdx: a pack of a script alone. Dark copies of your glove follow your path. A clone that touches
you kills you. Take every purple garib: the clones go away and the exit opens.
[playing-online.md](../../docs/playing-online.md#clones) says how it plays.

| File | What |
| --- | --- |
| `pack.txt` | The pack's name. It names no level: the script plays in the game's own levels |
| `script.lua` | The script, written from scratch. Its first lines hold the levels, the clones' delays, the lives and the number of purple garibs |

Make it again with `g64pack make packs/clones --name Clones --script packs/clones/script.lua`. `make mods` tests it
with two players and the ROM (`tests/rom/mods.c`).
