/* The level editor's canvas (canvas.h). Token numbers are weemitt's enum Token (include/enums.h), as in levcheck.c. */
#include "canvas.h"

#include <stdlib.h>
#include <string.h>

#include "levcheck.h"

enum {
    T_PUZZLE = 4, T_PUZZLE_AND = 5, T_PUZZLE_OR = 6, T_PUZZLE_NUMTIMES = 7, T_PUZZLE_ANY = 8, T_HEADSTART = 92,
    T_DUMMY = 93, T_PLATFORM = 98, T_TERRAIN = 106, T_TAG = 111, T_ENEMY = 131, T_END_ENEMY = 132,
    T_ROPEBRIDGE = 141, T_ORBITBRIDGE = 143, T_SINEBRIDGE = 144, T_BACKGROUND = 145, T_LANDSCAPE = 146,
    T_LANDROT = 147, T_CONDITION = 149, T_ACTION = 150, T_NORMAL = 154, T_CONDITIONAL = 155, T_ATTACK = 156,
    T_CONFINE_ENEMY = 161, T_VENT = 162, T_CAMEO = 170, T_CAMEO_INSTRUCTION = 171, T_MODGE = 179, T_SPARKLY = 180,
    T_NOCAMCOLLIDE = 185, T_DISABLE_REDIRECTION = 186, T_CAMEO_OBJ = 188, T_CAMEO_CAM = 191, T_END = 0x7D00
};

#define LEVEL_MAX (1024 * 1024)
/* The parser's "last thing made" switch (parse.c), as forgelev.c follows it. */
enum { MODE_NONE, MODE_PLATFORM, MODE_VENT, MODE_LAND };

typedef struct {
    size_t at, size;
    int token;
    uint8_t mode; /* the mode after the tokens before this one */
    uint8_t drop;
} tok;

typedef struct {
    tok *t;
    size_t count, room;
    int failed;
} toks;

static void note_token(void *user, size_t offset, int token) {
    toks *w = user;
    if (w->failed)
        return;
    if (w->count == w->room) {
        size_t room = w->room ? w->room * 2 : 256;
        tok *t = realloc(w->t, room * sizeof *t);
        if (!t) {
            w->failed = 1;
            return;
        }
        w->t = t;
        w->room = room;
    }
    memset(&w->t[w->count], 0, sizeof w->t[0]);
    w->t[w->count].at = offset;
    w->t[w->count].token = token;
    w->count++;
}

static int makes_platform(int token) {
    return token == T_PLATFORM || token == T_DUMMY || token == T_ROPEBRIDGE || token == T_ORBITBRIDGE ||
           token == T_SINEBRIDGE;
}

static int by_mode(int token) {
    return token == T_HEADSTART || token == T_TERRAIN || token == T_MODGE || token == T_SPARKLY ||
           token == T_NOCAMCOLLIDE || token == T_LANDROT;
}

/* A token that changes the platform made last (parse.c, TokenAllowed), as in forgelev.c. */
static int platforms_own(int token, int mode) {
    if (by_mode(token))
        return mode == MODE_PLATFORM;
    return (token >= 88 && token <= 91) || (token >= 94 && token <= 97) || (token >= 99 && token <= 105) ||
           (token >= 107 && token <= 130) || (token >= 137 && token <= 139) || token == 142 ||
           (token >= 157 && token <= 159) || token == 164 || (token >= 166 && token <= 168) || token == 184 ||
           (token >= 192 && token <= 200);
}

static int enemys_own(int token) {
    return token == T_END_ENEMY || token == T_NORMAL || token == T_CONDITIONAL || token == T_ATTACK ||
           token == T_CONFINE_ENEMY || token == T_DISABLE_REDIRECTION;
}

static int puzzles_own(int token) {
    return token == T_PUZZLE_AND || token == T_PUZZLE_OR || token == T_PUZZLE_NUMTIMES || token == T_PUZZLE_ANY ||
           token == T_CONDITION || token == T_ACTION;
}

static int cameos_own(int token) { return token == T_CAMEO_INSTRUCTION || token == T_CAMEO_CAM; }

static int next_mode(int mode, int token) {
    if (token == T_PLATFORM)
        return MODE_PLATFORM;
    if (token == T_VENT)
        return MODE_VENT;
    if (token == T_BACKGROUND || token == T_LANDSCAPE || token == T_CAMEO_OBJ)
        return MODE_LAND;
    return mode;
}

static void putbe32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

const char *g64_canvas_strip(const uint8_t *lev, size_t n, uint8_t **out, size_t *outSize, int *dropped) {
    toks w;
    size_t i, j, at, first, end, size;
    const char *why;
    uint8_t *o = NULL;
    int mode = MODE_NONE, count = 0;
    *out = NULL;
    *outSize = 0;
    if (dropped)
        *dropped = 0;
    memset(&w, 0, sizeof w);
    if (!lev || n > LEVEL_MAX)
        return "the level file is too large";
    why = g64_lev_check(lev, n, note_token, &w, &at);
    if (!why && w.failed)
        why = "out of memory";
    if (!why && (w.count == 0 || w.t[w.count - 1].token != T_END))
        why = "the level file has no end token";
    if (why) {
        free(w.t);
        return why;
    }
    /* Each token's size, and the mode it is read in. */
    for (i = 0; i + 1 < w.count; i++) {
        w.t[i].size = w.t[i + 1].at - w.t[i].at;
        w.t[i].mode = (uint8_t)mode;
        mode = next_mode(mode, w.t[i].token);
    }
    first = w.t[0].at;
    end = w.t[w.count - 1].at;
    /* What the boss is made of: its enemies, the puzzle and the scene, and the platforms with tags 1 to 3. */
    for (i = 0; i + 1 < w.count; i++) {
        int t = w.t[i].token;
        if (t == T_ENEMY) {
            w.t[i].drop = 1;
            for (j = i + 1; j + 1 < w.count && enemys_own(w.t[j].token); j++)
                w.t[j].drop = 1;
        } else if (t == T_PUZZLE) {
            w.t[i].drop = 1;
            for (j = i + 1; j + 1 < w.count && puzzles_own(w.t[j].token); j++)
                w.t[j].drop = 1;
        } else if (t == T_CAMEO) {
            w.t[i].drop = 1;
            for (j = i + 1; j + 1 < w.count && cameos_own(w.t[j].token); j++)
                w.t[j].drop = 1;
        } else if (t == T_PLATFORM) {
            int tagged = 0;
            for (j = i + 1; j + 1 < w.count && !makes_platform(w.t[j].token); j++)
                if (w.t[j].token == T_TAG && w.t[j].size >= 4) {
                    int tag = lev[w.t[j].at + 2] << 8 | lev[w.t[j].at + 3];
                    tagged |= tag >= 1 && tag <= 3;
                }
            if (tagged) {
                w.t[i].drop = 1;
                for (j = i + 1; j + 1 < w.count && !makes_platform(w.t[j].token); j++)
                    if (platforms_own(w.t[j].token, w.t[j].mode))
                        w.t[j].drop = 1;
            }
        }
    }
    o = malloc(n);
    if (!o) {
        free(w.t);
        return "out of memory";
    }
    memcpy(o, lev, first);
    size = first;
    mode = MODE_NONE;
    for (i = 0; i + 1 < w.count; i++) {
        tok *t = &w.t[i];
        if (t->drop) {
            count++;
            continue;
        }
        /* A token read by the mode must mean what it meant: a platform left out before it may have set the mode. */
        if (by_mode(t->token) && mode != t->mode) {
            free(w.t);
            free(o);
            return "a token left out decides what a later token means";
        }
        memcpy(o + size, lev + t->at, t->size);
        size += t->size;
        mode = next_mode(mode, t->token);
    }
    memcpy(o + size, lev + end, n - end);
    size += n - end;
    free(w.t);
    if (size >= 4)
        putbe32(o, (uint32_t)size);
    why = g64_lev_check(o, size, NULL, NULL, &at);
    if (why) {
        free(o);
        return why;
    }
    *out = o;
    *outSize = size;
    if (dropped)
        *dropped = count;
    return NULL;
}
