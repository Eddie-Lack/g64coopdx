/* The level packs the player owns, and their removal from the start screen's MODS page.
 *
 * A pack the player owns lies directly in the packs folder of the program's folder for settings: a pack downloaded
 * from a host (a folder named by its id) or a save of the Forge (a folder whose name starts with forge-). Packs in
 * other folders, such as the program's own packs folder with the sample pack, are never removed.
 *
 * The rules of a removal:
 *   - the pack is named by the packs folder and one folder name, never by a free path
 *   - the name is one part of a path: not empty, not "." or "..", with no "/", "\" or ":"
 *   - the pack's folder is a folder, not a link (a symbolic link, or a junction on Windows)
 *   - every entry in it is a file, not a link and not a folder. Otherwise nothing is removed
 *   - the files go first, then the folder. Nothing is removed outside it
 *
 * Paths are UTF-8, through u8file.h. */
#ifndef G64_PACKDIR_H
#define G64_PACKDIR_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 1 when name may name a pack's folder inside a packs folder: one part of a path, as above. */
int g64_pack_folder_name_ok(const char *name);
/* When dir is packs, then one "/" or "\", then a name that g64_pack_folder_name_ok takes: returns that name, inside
   dir. Otherwise NULL. Only the text is compared: the folders aren't read. */
const char *g64_pack_owned_name(const char *packs, const char *dir);
/* Removes the pack folder packs/name and the files in it, by the rules above. Returns 0, or -1 with a message in
   err; then nothing was removed, or the removal stopped at a file that couldn't be removed. */
int g64_pack_delete(const char *packs, const char *name, char *err, size_t errSize);

#ifdef __cplusplus
}
#endif

#endif
