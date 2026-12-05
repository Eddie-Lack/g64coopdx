/* The level packs the player owns, and their removal (packdir.h). */
#if !defined(_WIN32) && !defined(_DEFAULT_SOURCE)
/* lstat and S_ISLNK. */
#define _DEFAULT_SOURCE
#endif

#include "packdir.h"

#include <stdio.h>
#include <string.h>

#include "../../weemitt/src/port/u8file.h"

#ifdef _WIN32
#ifndef _WINDOWS_
__declspec(dllimport) unsigned long __stdcall GetFileAttributesW(const wchar_t *path);
__declspec(dllimport) unsigned long __stdcall GetFileAttributesA(const char *path);
#endif
#endif

/* What a path names, without following a link. */
enum { KIND_NONE, KIND_FILE, KIND_FOLDER, KIND_OTHER };

static int kind_of(const char *path) {
#ifdef _WIN32
    /* 0xFFFFFFFF is INVALID_FILE_ATTRIBUTES, 0x10 FILE_ATTRIBUTE_DIRECTORY, 0x400 FILE_ATTRIBUTE_REPARSE_POINT: a
       symbolic link or a junction. A device's name gives other attributes; it isn't a file of the pack. */
    wchar_t w[U8_WIDE_MAX];
    unsigned long a = u8_wide(path, w, U8_WIDE_MAX) ? GetFileAttributesW(w) : GetFileAttributesA(path);
    if (a == 0xFFFFFFFFul)
        return KIND_NONE;
    if (a & 0x400ul)
        return KIND_OTHER;
    if (a & 0x10ul)
        return KIND_FOLDER;
    if (a & 0x40ul) /* FILE_ATTRIBUTE_DEVICE */
        return KIND_OTHER;
    return KIND_FILE;
#else
    struct stat st;
    if (lstat(path, &st) != 0)
        return KIND_NONE;
    if (S_ISLNK(st.st_mode))
        return KIND_OTHER;
    if (S_ISDIR(st.st_mode))
        return KIND_FOLDER;
    if (S_ISREG(st.st_mode))
        return KIND_FILE;
    return KIND_OTHER;
#endif
}

int g64_pack_folder_name_ok(const char *name) {
    size_t i;
    if (!name || !name[0] || !strcmp(name, ".") || !strcmp(name, ".."))
        return 0;
    for (i = 0; name[i]; i++)
        if (name[i] == '/' || name[i] == '\\' || name[i] == ':' || (unsigned char)name[i] < 0x20)
            return 0;
    /* Windows drops dots and spaces at a name's end: "..." or ". " would name the folder above. */
    if (name[i - 1] == '.' || name[i - 1] == ' ')
        return 0;
    return i < 256;
}

const char *g64_pack_owned_name(const char *packs, const char *dir) {
    size_t n;
    if (!packs || !dir || !packs[0])
        return NULL;
    n = strlen(packs);
    if (strncmp(dir, packs, n) != 0 || (dir[n] != '/' && dir[n] != '\\'))
        return NULL;
    return g64_pack_folder_name_ok(dir + n + 1) ? dir + n + 1 : NULL;
}

#define PATH_MAX_U8 1100

int g64_pack_delete(const char *packs, const char *name, char *err, size_t errSize) {
    char dir[PATH_MAX_U8], path[PATH_MAX_U8];
    u8_dir d;
    const char *e;
    int pass;
    if (!packs || !packs[0] || !g64_pack_folder_name_ok(name)) {
        snprintf(err, errSize, "the pack's folder isn't one of the packs folder's");
        return -1;
    }
    if (snprintf(dir, sizeof dir, "%s/%s", packs, name) >= (int)sizeof dir) {
        snprintf(err, errSize, "the pack's path is too long");
        return -1;
    }
    if (kind_of(packs) != KIND_FOLDER) {
        snprintf(err, errSize, "the packs folder isn't a folder");
        return -1;
    }
    if (kind_of(dir) != KIND_FOLDER) {
        snprintf(err, errSize, "the pack's folder isn't a folder");
        return -1;
    }
    /* The first pass only looks: a folder with anything but files in it is left as it is. The second removes. */
    for (pass = 0; pass < 2; pass++) {
        if (u8_opendir(&d, dir) != 0) {
            snprintf(err, errSize, "the pack's folder couldn't be read");
            return -1;
        }
        while ((e = u8_readdir(&d)) != NULL) {
            if (!strcmp(e, ".") || !strcmp(e, ".."))
                continue;
            if (!g64_pack_folder_name_ok(e) ||
                snprintf(path, sizeof path, "%s/%s", dir, e) >= (int)sizeof path || kind_of(path) != KIND_FILE) {
                u8_closedir(&d);
                snprintf(err, errSize, "the pack's folder holds more than files");
                return -1;
            }
            if (pass == 1 && u8_remove(path) != 0) {
                u8_closedir(&d);
                snprintf(err, errSize, "a file of the pack couldn't be removed");
                return -1;
            }
        }
        u8_closedir(&d);
    }
    if (u8_rmdir(dir) != 0) {
        snprintf(err, errSize, "the pack's folder couldn't be removed");
        return -1;
    }
    return 0;
}
