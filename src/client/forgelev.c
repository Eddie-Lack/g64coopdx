/* The Forge's saved level (forgelev.h). Token numbers are weemitt's enum Token (include/enums.h), as in levcheck.c. */
#include "forgelev.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "levcheck.h"

enum {
    T_HEADSTART = 92, T_DUMMY = 93, T_PLATFORM = 98, T_TERRAIN = 106, T_POINT = 107, T_ENEMY = 131,
    T_END_ENEMY = 132, T_GARIB = 134, T_PICKUP = 135, T_ROPEBRIDGE = 141, T_ORBITBRIDGE = 143, T_SINEBRIDGE = 144,
    T_BACKGROUND = 145, T_LANDSCAPE = 146, T_LANDROT = 147, T_NORMAL = 154, T_CONDITIONAL = 155, T_ATTACK = 156,
    T_CONFINE_ENEMY = 161, T_VENT = 162, T_POS = 166, T_MODGE = 179, T_SPARKLY = 180, T_NOCAMCOLLIDE = 185,
    T_DISABLE_REDIRECTION = 186, T_CAMEO_OBJ = 188, T_END = 0x7D00
};

#define LEVEL_MAX (1024 * 1024)
/* What the parser's "last thing made" switch stands at (parse.c, spikeOrPlatformOrVent). */
enum { MODE_NONE, MODE_PLATFORM, MODE_VENT, MODE_LAND };

typedef struct {
    size_t at;    /* the token's offset in the file */
    size_t size;  /* the token's two bytes and its fields */
    int token;
    uint8_t mode; /* the mode after the tokens before this one */
    uint8_t drop;
    uint8_t edited; /* an object of the list has changed this token: a second one is refused */
    /* Bytes that come right after this token in the new file: a LANDROT or a POS for a platform. */
    uint8_t extra[32];
    uint8_t extraSize;
} tok;

typedef struct {
    tok *t;
    size_t count, room;
    int failed;
} toks;

static void note_token(void *user, size_t offset, int token) {
    toks *w = user;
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

static void putbe32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t getbe32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void putf(uint8_t *p, float f) {
    uint32_t v;
    memcpy(&v, &f, 4);
    putbe32(p, v);
}

static float getf(const uint8_t *p) {
    uint32_t v = getbe32(p);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

static void put_place(uint8_t *p, const float v[3]) {
    putf(p, v[0]);
    putf(p + 4, v[1]);
    putf(p + 8, v[2]);
}

/* 1 for a number a level file may hold as a place. NaN fails. */
static int place_ok(const float v[3]) {
    int k;
    for (k = 0; k < 3; k++)
        if (!(v[k] >= -100000.0f && v[k] <= 100000.0f))
            return 0;
    return 1;
}

static int makes_platform(int token) {
    return token == T_PLATFORM || token == T_DUMMY || token == T_ROPEBRIDGE || token == T_ORBITBRIDGE ||
           token == T_SINEBRIDGE;
}

/* 1 for a token whose handler follows the mode. */
static int by_mode(int token) {
    return token == T_HEADSTART || token == T_TERRAIN || token == T_MODGE || token == T_SPARKLY ||
           token == T_NOCAMCOLLIDE || token == T_LANDROT;
}

/* 1 for a token that changes the platform made last (parse.c, TokenAllowed). */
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

static int next_mode(int mode, int token) {
    if (token == T_PLATFORM)
        return MODE_PLATFORM;
    if (token == T_VENT)
        return MODE_VENT;
    if (token == T_BACKGROUND || token == T_LANDSCAPE || token == T_CAMEO_OBJ)
        return MODE_LAND;
    return mode;
}

/* The token at an offset, or -1. */
static long token_at(const toks *w, size_t at) {
    size_t lo = 0, hi = w->count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (w->t[mid].at < at)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo < w->count && w->t[lo].at == at ? (long)lo : -1;
}

static float platform_yaw(const G64ForgeObject *o) {
    return 2.0f * atan2f(o->qy, o->qw);
}

/* A platform's edits, in the copy of the file. i is its PLATFORM token. */
static const char *write_platform(toks *w, uint8_t *work, size_t i, const G64ForgeObject *o) {
    size_t j, pos = 0, firstPoint = 0, rot = 0;
    float d[3], yaw;
    int k;
    for (j = i + 1; j < w->count && !makes_platform(w->t[j].token) && w->t[j].token != T_END; j++) {
        if (w->t[j].token == T_POS && !pos)
            pos = j;
        else if (w->t[j].token == T_POINT && !firstPoint)
            firstPoint = j;
        else if (w->t[j].token == T_LANDROT && w->t[j].mode == MODE_PLATFORM && !rot && !pos && !firstPoint)
            rot = j;
    }
    if (o->flags & G64_FORGE_PATH) {
        if (!firstPoint)
            return "a moved path platform has no path point in the level's file";
        for (k = 0; k < 3; k++)
            d[k] = o->anchor[k] - getf(work + w->t[firstPoint].at + 4 + 4 * (size_t)k);
        for (j = firstPoint; j < w->count && !makes_platform(w->t[j].token) && w->t[j].token != T_END; j++)
            if (w->t[j].token == T_POINT) {
                float p[3];
                for (k = 0; k < 3; k++)
                    p[k] = getf(work + w->t[j].at + 4 + 4 * (size_t)k) + d[k];
                if (!place_ok(p))
                    return "a path point would lie too far out";
                put_place(work + w->t[j].at + 4, p);
            }
        /* The first point is the anchor itself, with no rounding from the sum. */
        put_place(work + w->t[firstPoint].at + 4, o->anchor);
    } else if (pos) {
        put_place(work + w->t[pos].at + 2, o->anchor);
    } else if (firstPoint) {
        return "a moved platform has a path that the game doesn't follow";
    } else {
        /* The file gave it no place: it stood at the level's middle. */
        tok *t = &w->t[i];
        t->extra[0] = 0;
        t->extra[1] = T_POS;
        put_place(t->extra + 2, o->anchor);
        t->extraSize = 14;
    }
    if (!(o->flags & G64_FORGE_TURNABLE))
        return NULL;
    yaw = platform_yaw(o);
    if (!(yaw >= -7.0f && yaw <= 7.0f))
        return "a platform's turn is no number";
    if (rot) {
        putf(work + w->t[rot].at + 2, 0.0f);
        putf(work + w->t[rot].at + 6, yaw);
        putf(work + w->t[rot].at + 10, 0.0f);
    } else if (o->qy != 0.0f) {
        /* The turn comes right after the PLATFORM token, before the token that builds the collision. A POS that
           was added above follows it. */
        tok *t = &w->t[i];
        uint8_t place[14];
        uint8_t had = t->extraSize;
        if (had > sizeof place)
            return "a platform has two changes";
        memcpy(place, t->extra, had);
        t->extra[0] = 0;
        t->extra[1] = T_LANDROT;
        putf(t->extra + 2, 0.0f);
        putf(t->extra + 6, yaw);
        putf(t->extra + 10, 0.0f);
        memcpy(t->extra + 14, place, had);
        t->extraSize = (uint8_t)(14 + had);
    }
    return NULL;
}

const char *g64_forge_level_write(const uint8_t *lev, size_t n, const G64ForgeObject *objs, int count,
                                  g64_forge_tokens_fn tokens, uint8_t **out, size_t *outSize, int *changes) {
    toks w;
    const char *why;
    uint8_t *work = NULL, *added = NULL, *o = NULL;
    size_t at = 0, i, addedSize = 0, addedRoom = 0, size, first, end;
    int k, mode, changed = 0;
    *out = NULL;
    *outSize = 0;
    if (changes)
        *changes = 0;
    memset(&w, 0, sizeof w);
    if (!lev || n < 8 || n > LEVEL_MAX || count < 0 || (count && !objs))
        return "there is no level file";
    why = g64_lev_check(lev, n, note_token, &w, &at);
    if (!why && (w.failed || w.count == 0 || w.t[w.count - 1].token != T_END))
        why = "the level file's tokens couldn't be read";
    if (why)
        goto fail;
    mode = MODE_NONE;
    for (i = 0; i < w.count; i++) {
        w.t[i].size = (i + 1 < w.count ? w.t[i + 1].at : w.t[i].at + 2) - w.t[i].at;
        w.t[i].mode = (uint8_t)mode;
        mode = next_mode(mode, w.t[i].token);
    }
    first = w.t[0].at;
    end = w.t[w.count - 1].at;
    work = malloc(n);
    if (!work) {
        why = "out of memory";
        goto fail;
    }
    memcpy(work, lev, n);
    for (k = 0; k < count; k++) {
        const G64ForgeObject *obj = &objs[k];
        static const int makers[4] = {T_PLATFORM, T_ENEMY, T_GARIB, T_PICKUP};
        long ti;
        size_t j;
        if (obj->kind >= 4)
            continue;
        if (obj->state & G64_FORGE_ADDED) {
            /* An added object that is deleted again leaves nothing. */
            uint8_t bytes[G64_FORGE_TOKENS_MAX];
            float yaw = obj->kind == G64_FORGE_PLATFORM ? platform_yaw(obj)
                        : obj->kind == G64_FORGE_ENEMY  ? obj->startYaw
                                                        : 0.0f;
            int len;
            if (obj->state & G64_FORGE_DELETED)
                continue;
            if (!place_ok(obj->anchor) || !(yaw >= -7.0f && yaw <= 7.0f)) {
                why = "an added object's place is no number or too far out";
                goto fail;
            }
            len = tokens ? tokens(obj->what, obj->anchor, yaw, bytes, (int)sizeof bytes) : 0;
            if (len <= 0 || len > (int)sizeof bytes) {
                why = "an added object has no tokens";
                goto fail;
            }
            if (addedSize + (size_t)len > addedRoom) {
                size_t room = addedRoom ? addedRoom * 2 : 1024;
                uint8_t *a = realloc(added, room);
                if (!a) {
                    why = "out of memory";
                    goto fail;
                }
                added = a;
                addedRoom = room;
            }
            memcpy(added + addedSize, bytes, (size_t)len);
            addedSize += (size_t)len;
            changed++;
            continue;
        }
        if (!(obj->state & (G64_FORGE_DELETED | G64_FORGE_EDITED)))
            continue;
        ti = obj->fileAt ? token_at(&w, (size_t)obj->fileAt - 1) : -1;
        if (ti < 0 || w.t[ti].token != makers[obj->kind]) {
            why = "an edited object isn't one of the level file's";
            goto fail;
        }
        i = (size_t)ti;
        /* Each object has its own token. A list that names one token twice is not the game's. */
        if (w.t[i].edited) {
            why = "two edited objects name one token";
            goto fail;
        }
        w.t[i].edited = 1;
        changed++;
        if (obj->state & G64_FORGE_DELETED) {
            w.t[i].drop = 1;
            if (obj->kind == G64_FORGE_PLATFORM) {
                for (j = i + 1; j < w.count && !makes_platform(w.t[j].token) && w.t[j].token != T_END; j++)
                    if (platforms_own(w.t[j].token, w.t[j].mode))
                        w.t[j].drop = 1;
            } else if (obj->kind == G64_FORGE_ENEMY) {
                for (j = i + 1; j < w.count && w.t[j].token != T_ENEMY && w.t[j].token != T_END; j++)
                    if (enemys_own(w.t[j].token))
                        w.t[j].drop = 1;
            }
            continue;
        }
        if (!place_ok(obj->anchor)) {
            why = "an edited object's place is no number or too far out";
            goto fail;
        }
        switch (obj->kind) {
        case G64_FORGE_PLATFORM:
            why = write_platform(&w, work, i, obj);
            if (why)
                goto fail;
            break;
        case G64_FORGE_ENEMY:
            /* type (2), tag (2), x, y, z, the turn at the start. A turn of -1 means none, and stays. */
            put_place(work + w.t[i].at + 6, obj->anchor);
            if (getf(work + w.t[i].at + 18) != -1.0f && obj->startYaw >= -7.0f && obj->startYaw <= 7.0f &&
                obj->startYaw != -1.0f)
                putf(work + w.t[i].at + 18, obj->startYaw);
            break;
        case G64_FORGE_GARIB:
            put_place(work + w.t[i].at + 2, obj->anchor);
            break;
        default:
            /* type (2), two times (2 each), x, y, z. */
            put_place(work + w.t[i].at + 8, obj->anchor);
            break;
        }
    }
    /* The new file: the start, the kept tokens with what follows them, the added tokens, the end token and what
       the file holds after it. */
    size = n + addedSize;
    for (i = 0; i < w.count; i++)
        size += w.t[i].extraSize;
    o = malloc(size);
    if (!o) {
        why = "out of memory";
        goto fail;
    }
    memcpy(o, work, first);
    size = first;
    mode = MODE_NONE;
    for (i = 0; i + 1 < w.count; i++) {
        tok *t = &w.t[i];
        if (t->drop)
            continue;
        /* A token that follows the mode must mean what it meant: a deleted platform before it may have set the
           mode for it. */
        if (by_mode(t->token) && mode != t->mode) {
            why = "a deleted platform's token decides what a later token means";
            goto fail;
        }
        memcpy(o + size, work + t->at, t->size);
        size += t->size;
        memcpy(o + size, t->extra, t->extraSize);
        size += t->extraSize;
        mode = next_mode(mode, t->token);
    }
    if (addedSize)
        memcpy(o + size, added, addedSize);
    size += addedSize;
    memcpy(o + size, work + end, n - end);
    size += n - end;
    if (size > LEVEL_MAX) {
        why = "the level file would be larger than 1 MB";
        goto fail;
    }
    putbe32(o, (uint32_t)size);
    why = g64_lev_check(o, size, NULL, NULL, &at);
    if (why)
        goto fail;
    free(w.t);
    free(work);
    free(added);
    *out = o;
    *outSize = size;
    if (changes)
        *changes = changed;
    return NULL;
fail:
    free(w.t);
    free(work);
    free(added);
    free(o);
    return why;
}

void g64_forge_folder_name(const char *name, char *out, size_t outSize) {
    size_t n = 0;
    int dash = 1;
    if (!outSize)
        return;
    for (; name && *name && n + 1 < outSize && n < 36; name++) {
        char c = *name;
        if (c >= 'A' && c <= 'Z')
            c = (char)(c - 'A' + 'a');
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
            out[n++] = c;
            dash = 0;
        } else if (!dash) {
            out[n++] = '-';
            dash = 1;
        }
    }
    while (n > 0 && out[n - 1] == '-')
        n--;
    if (n == 0 && outSize > 5) {
        memcpy(out, "level", 5);
        n = 5;
    }
    out[n] = 0;
}
