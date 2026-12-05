/* The Forge's saved level (docs/forge-stage2.md of the Forge's repository): the level file that a level's own file
 * and the Forge's edits give. Pure functions: no game, no network, no clock. tests/net/forgelev_test.c tests them,
 * and tests/fuzz/forgelev_fuzz.c feeds them random bytes.
 *
 * The level's own file is the base. The game says, for each object, which token of that file made it
 * (G64ForgeObject's fileAt) and what the Forge did to it (its state). The writer changes only what an edit changed:
 *   - an object that was moved gets its new place in its own token (a platform's POS, or every POINT of its path,
 *     shifted; an enemy's, a garib's and a pick-up's own fields);
 *   - a platform that was turned gets a LANDROT token after its PLATFORM token, and an enemy its turn in its token;
 *   - a deleted object's tokens are left out: a platform's with every token that follows for it, an enemy's with
 *     its instructions;
 *   - an added object's tokens come before the end token, as the game itself wrote them (G64ForgeTokens).
 * A level without edits comes back with the same bytes. Objects that the game changed by itself (a taken garib, a
 * beaten enemy, a platform on its way) are written as the level's file has them.
 *
 * The result passes the level file's structure check (levcheck.h), or the writer fails. */
#ifndef G64_FORGELEV_H
#define G64_FORGELEV_H

#include <stddef.h>
#include <stdint.h>

#include "forgegame.h"

/* G64ForgeTokens of the game (weemitt's g64forge.h). */
typedef int (*g64_forge_tokens_fn)(uint16_t what, const float pos[3], float yaw, uint8_t *out, int max);

/* Writes the level. objs are all the level's objects (G64ForgeAll). Returns NULL, with the new file in *out (the
 * caller frees it) and the count of changed, deleted and added objects in *changes; or a message, and *out is
 * NULL. Every byte of lev is untrusted, and so is every field of objs. */
const char *g64_forge_level_write(const uint8_t *lev, size_t n, const G64ForgeObject *objs, int count,
                                  g64_forge_tokens_fn tokens, uint8_t **out, size_t *outSize, int *changes);

/* A folder's name for a pack's name: its letters and digits in lower case, other characters as one '-'. out holds
 * at least 40 bytes. */
void g64_forge_folder_name(const char *name, char *out, size_t outSize);

#endif
