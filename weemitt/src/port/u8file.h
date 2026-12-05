/* Files named by UTF-8 paths. SDL gives every path in UTF-8 (SDL_GetPrefPath, SDL_GetBasePath). On Windows the C
   library's narrow calls read a path in the ANSI code page, and a folder whose name has letters outside that code
   page can't be opened. These calls turn the path into UTF-16 there and use the wide calls. A path that isn't valid
   UTF-8, such as one from the command line in the ANSI code page, goes to the narrow call as it is. On other systems
   they are the C library's own calls.

   Header only: the window program, g64coopdx's pack tool and its tests each compile it with the code that uses it. */
#ifndef G64_U8FILE_H
#define G64_U8FILE_H

#include <stdio.h>
#include <string.h>
#include <dirent.h>
#ifdef _WIN32
#include <direct.h>
#include <wchar.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#ifdef _WIN32
/* From kernel32. windows.h itself is not included: its names clash with the game's and the port's. */
#ifndef _WINDOWS_
__declspec(dllimport) int __stdcall MultiByteToWideChar(unsigned int codePage, unsigned long flags, const char *text,
                                                        int size, wchar_t *out, int outSize);
__declspec(dllimport) int __stdcall WideCharToMultiByte(unsigned int codePage, unsigned long flags, const wchar_t *text,
                                                        int size, char *out, int outSize, const char *fallback,
                                                        int *usedFallback);
__declspec(dllimport) int __stdcall MoveFileExW(const wchar_t *from, const wchar_t *to, unsigned long flags);
__declspec(dllimport) int __stdcall MoveFileExA(const char *from, const char *to, unsigned long flags);
#endif

/* The longest path the wide calls take here, in UTF-16 units with the end. */
#define U8_WIDE_MAX 1100

/* path in UTF-16 in out. Returns 0 when it isn't valid UTF-8 or is too long. */
static inline int u8_wide(const char *path, wchar_t *out, int size) {
    /* 65001 is CP_UTF8; 8 is MB_ERR_INVALID_CHARS. */
    return MultiByteToWideChar(65001u, 8ul, path, -1, out, size) > 0;
}
#endif

static inline FILE *u8_fopen(const char *path, const char *mode) {
#ifdef _WIN32
    wchar_t w[U8_WIDE_MAX], m[16];
    if (u8_wide(path, w, U8_WIDE_MAX) && u8_wide(mode, m, 16))
        return _wfopen(w, m);
#endif
    return fopen(path, mode);
}

static inline int u8_remove(const char *path) {
#ifdef _WIN32
    wchar_t w[U8_WIDE_MAX];
    if (u8_wide(path, w, U8_WIDE_MAX))
        return _wremove(w);
#endif
    return remove(path);
}

/* Renames from to to. to must not exist on Windows. Returns 0 when it worked. */
static inline int u8_rename(const char *from, const char *to) {
#ifdef _WIN32
    wchar_t a[U8_WIDE_MAX], b[U8_WIDE_MAX];
    if (u8_wide(from, a, U8_WIDE_MAX) && u8_wide(to, b, U8_WIDE_MAX))
        return _wrename(a, b);
#endif
    return rename(from, to);
}

/* Puts the file from in the place of to, in one step, also when to exists. Windows's rename doesn't replace a file;
   MoveFileEx does. Returns 0 when it worked. */
static inline int u8_replace(const char *from, const char *to) {
#ifdef _WIN32
    wchar_t a[U8_WIDE_MAX], b[U8_WIDE_MAX];
    /* 0x1 is MOVEFILE_REPLACE_EXISTING, 0x8 MOVEFILE_WRITE_THROUGH. */
    if (u8_wide(from, a, U8_WIDE_MAX) && u8_wide(to, b, U8_WIDE_MAX))
        return MoveFileExW(a, b, 0x1ul | 0x8ul) != 0 ? 0 : -1;
    return MoveFileExA(from, to, 0x1ul | 0x8ul) != 0 ? 0 : -1;
#else
    return rename(from, to);
#endif
}

/* Makes the folder. Returns 0 when it worked; errno says why not. */
static inline int u8_mkdir(const char *path) {
#ifdef _WIN32
    wchar_t w[U8_WIDE_MAX];
    if (u8_wide(path, w, U8_WIDE_MAX))
        return _wmkdir(w);
    return _mkdir(path);
#else
    return mkdir(path, 0700);
#endif
}

/* Removes an empty folder. Returns 0 when it worked. POSIX's remove takes an empty folder away as rmdir does, and
   needs no unistd.h, whose names clash with the game's. */
static inline int u8_rmdir(const char *path) {
#ifdef _WIN32
    wchar_t w[U8_WIDE_MAX];
    if (u8_wide(path, w, U8_WIDE_MAX))
        return _wrmdir(w);
    return _rmdir(path);
#else
    return remove(path);
#endif
}

/* A folder's entries, with their names in UTF-8. */
typedef struct {
#ifdef _WIN32
    _WDIR *wide;
    char name[U8_WIDE_MAX * 3];
#endif
    DIR *narrow;
} u8_dir;

/* Opens the folder. Returns 0 when it worked. */
static inline int u8_opendir(u8_dir *d, const char *path) {
    memset(d, 0, sizeof *d);
#ifdef _WIN32
    {
        wchar_t w[U8_WIDE_MAX];
        if (u8_wide(path, w, U8_WIDE_MAX)) {
            d->wide = _wopendir(w);
            return d->wide ? 0 : -1;
        }
    }
#endif
    d->narrow = opendir(path);
    return d->narrow ? 0 : -1;
}

/* The next entry's name, or NULL at the end. A name that can't be written in UTF-8 is skipped. */
static inline const char *u8_readdir(u8_dir *d) {
#ifdef _WIN32
    if (d->wide) {
        struct _wdirent *e;
        while ((e = _wreaddir(d->wide)) != NULL)
            if (WideCharToMultiByte(65001u, 0ul, e->d_name, -1, d->name, (int)sizeof d->name, NULL, NULL) > 0)
                return d->name;
        return NULL;
    }
#endif
    if (d->narrow) {
        struct dirent *e = readdir(d->narrow);
        return e ? e->d_name : NULL;
    }
    return NULL;
}

static inline void u8_closedir(u8_dir *d) {
#ifdef _WIN32
    if (d->wide)
        _wclosedir(d->wide);
#endif
    if (d->narrow)
        closedir(d->narrow);
    memset(d, 0, sizeof *d);
}

#ifdef __cplusplus
}
#endif

#endif
