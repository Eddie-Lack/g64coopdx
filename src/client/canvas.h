/* The level editor's canvas: Space boss 1's arena (level 38) without its boss.
 *
 * Every machine makes the canvas from its own ROM: level 38's own file, with these tokens left out:
 *   - the two enemies (the robot and the evil glove that fight in the arena) and their instructions;
 *   - the puzzle that starts the boss's opening scene, with its conditions and actions;
 *   - the opening scene itself (the cameo and its instructions), which names the enemies;
 *   - the three platforms with tags 1, 2 and 3 (the robot's feet and a ball piece), which stand under the floor and
 *     which only the robot's code moves.
 * The rest stays as level 38 has it: the floor, the walls, the hoop, the lights, the fog and the backdrop.
 *
 * The result is a level file like a pack's. The session puts it in place of level 38 (session.h, G64_FLAG_CANVAS),
 * and the Forge saves a canvas level from it. It is made from the ROM's data: a pack saved from it stays on the
 * machine that saved it (pack.h, g64_pack_rom_derived).
 *
 * Pure functions: no game, no network, no clock. tests/rom/forge.c plays the canvas, and tests/fuzz/forgelev_fuzz.c
 * feeds g64_canvas_strip random bytes. */
#ifndef G64_CANVAS_H
#define G64_CANVAS_H

#include <stddef.h>
#include <stdint.h>

#include "pack.h"

/* The game's level for the canvas: enum Level's SPACEBOSS1. */
#define G64_CANVAS_LEVEL 38
/* The canvas's name, as a pack's. */
#define G64_CANVAS_NAME "Canvas"

/* Leaves the boss's tokens out of a level file (above). Returns NULL, with the new file in *out (the caller frees it)
 * and the count of tokens left out in *dropped; or a message, and *out is NULL. The result passes the structure check
 * (levcheck.h). Every byte of lev is untrusted. */
const char *g64_canvas_strip(const uint8_t *lev, size_t n, uint8_t **out, size_t *outSize, int *dropped);
/* The canvas from a ROM's level 38. */
static inline const char *g64_canvas_level(const uint8_t *rom, size_t romSize, uint8_t **out, size_t *outSize) {
    size_t at = 0, n = 0;
    const char *why;
    *out = NULL;
    *outSize = 0;
    if (!rom)
        return "there's no ROM";
    why = g64_pack_level_from_rom(rom, romSize, G64_CANVAS_LEVEL, &at, &n);
    return why ? why : g64_canvas_strip(rom + at, n, out, outSize, NULL);
}

#endif
