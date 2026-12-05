/* g64coopdx: what a level pack's script may change in the game for a game mode (g64mods.h): a surface drawn over the
   whole level, the level's exits held shut, clones of players' gloves that follow their paths, and the garibs' color.
   The scripts that use them are the packs in packs/ of the repository around this copy of weemitt.

   Everything here is part of the game's state. The variables below are saved with the game's other variables, and
   G64ModsHash puts them in the hash that machines compare. The clones' paths, their actors and the surface's
   vertices are on the game's heap, in its memory: a savestate and the state hash hold them already. */
PORT_C_BEGIN
#include "common.h"
#include "ident.h"
#include "game.h"
#include "jalloc.h"
#include "hand.h"
#include "maths.h"
#include "display.h"
#include "collect.h"
#include "overlay.h"
#include "actor.h"
#include "g64players.h"
#include "g64forge.h"
#include "g64mods.h"

extern s32 frameCount;
extern u8 gamePaused;
extern Actor camera;
void AddActor(Actor *actor);
void SubActor(Actor *actor);
Actor *G64PlayerGlove(s32 who);

/* ---- The surface */

static s32 surfaceKind;
static f32 surfaceY;
/* The surface's grid of vertices on the level's heap, made when a script first sets a surface in a level. That is
   part of the game's step on every machine; a draw never changes the heap. They never change after that: the
   matrix moves the grid with the camera, and the primitive color makes it shimmer. */
#define SURFACE_SIDE 9
#define SURFACE_STEP 2500
static PTR32(Vtx) surfaceVtx;

static void make_surface(void);

void G64SetSurface(s32 kind, f32 y) {
    if (kind < G64_SURFACE_NONE || kind > G64_SURFACE_LAVA)
        return;
    surfaceKind = kind;
    surfaceY = y;
    if (kind != G64_SURFACE_NONE && surfaceVtx == NULL)
        make_surface();
}

static void make_surface(void) {
    Vtx *v = (Vtx *)JallocAlloc(sizeof(Vtx) * SURFACE_SIDE * SURFACE_SIDE, 1, "G64Surface");
    s32 i, j;
    if (v == NULL)
        return;
    for (i = 0; i < SURFACE_SIDE; i++) {
        for (j = 0; j < SURFACE_SIDE; j++) {
            Vtx *p = &v[i * SURFACE_SIDE + j];
            /* A fixed pattern of lighter and darker vertices, so the plane doesn't look flat. */
            u8 c = (u8)(185 + ((i * 7 + j * 13) % 5) * 17);
            p->v.ob[0] = (s16)((j - SURFACE_SIDE / 2) * SURFACE_STEP);
            p->v.ob[1] = 0;
            p->v.ob[2] = (s16)((i - SURFACE_SIDE / 2) * SURFACE_STEP);
            p->v.flag = 0;
            p->v.tc[0] = 0;
            p->v.tc[1] = 0;
            p->v.cn[0] = c;
            p->v.cn[1] = c;
            p->v.cn[2] = c;
            p->v.cn[3] = 0xFF;
        }
    }
    surfaceVtx = v;
}

/* Drawn with the world's translucent things, after the shadows and the footprints. The grid's middle follows the
   camera in steps of the grid's own size: the pattern stays where it is in the level. */
void G64ModsDrawSurface(void) {
    Matrix m;
    Vtx *v;
    s32 i, j, pulse;
    f32 x, z;
    if (surfaceKind == G64_SURFACE_NONE)
        return;
    v = surfaceVtx;
    if (v == NULL)
        return;
    pulse = frameCount % 40;
    pulse = pulse < 20 ? pulse : 40 - pulse;
    x = (f32)(s32)(camera.pos.x / SURFACE_STEP) * SURFACE_STEP;
    z = (f32)(s32)(camera.pos.z / SURFACE_STEP) * SURFACE_STEP;
    gDPPipeSync(glistp++);
    gSPClearGeometryMode(glistp++, G_LIGHTING | G_TEXTURE_GEN);
    gSPSetGeometryMode(glistp++, G_SHADE | G_SHADING_SMOOTH);
    if (fog.on) {
        gDPSetRenderMode(glistp++, G_RM_FOG_SHADE_A, G_RM_ZB_CLD_SURF2);
        gDPSetCombineLERP(glistp++, SHADE, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, 0, 0, 0, COMBINED, 0, 0, 0,
                          COMBINED);
    } else {
        gDPSetRenderMode(glistp++, G_RM_ZB_CLD_SURF, G_RM_ZB_CLD_SURF2);
        gDPSetCombineLERP(glistp++, SHADE, 0, PRIMITIVE, 0, 0, 0, 0, PRIMITIVE, SHADE, 0, PRIMITIVE, 0, 0, 0, 0,
                          PRIMITIVE);
    }
    if (surfaceKind == G64_SURFACE_LAVA) {
        gDPSetPrimColor(glistp++, 0, 0, 235 + pulse, 70 + pulse * 3, 10, 235);
    } else {
        gDPSetPrimColor(glistp++, 0, 0, 40 + pulse, 100 + pulse * 2, 200 + pulse * 2, 165);
    }
    guTranslateF(m.m, x, surfaceY, z);
    {
        Mtx *mtx = NextObjectMtx();
        guMtxF2L(m.m, mtx);
        gSPMatrix(glistp++, OS_K0_TO_PHYSICAL(mtx), G_MTX_MODELVIEW | G_MTX_MUL | G_MTX_PUSH);
    }
    /* A strip of two rows at a time. Each square is drawn from both sides. */
    for (i = 0; i + 1 < SURFACE_SIDE; i++) {
        gSPVertex(glistp++, &v[i * SURFACE_SIDE], SURFACE_SIDE * 2, 0);
        for (j = 0; j + 1 < SURFACE_SIDE; j++) {
            s32 a = j, b = j + 1, c = SURFACE_SIDE + j, d = SURFACE_SIDE + j + 1;
            gSP2Triangles(glistp++, a, c, b, 0, b, c, d, 0);
            gSP2Triangles(glistp++, a, b, c, 0, b, d, c, 0);
        }
    }
    gSPPopMatrix(glistp++, G_MTX_MODELVIEW);
    gDPPipeSync(glistp++);
}

/* For tests: the surface's kind, and its height in y. */
s32 G64TestSurface(f32 *y) {
    *y = surfaceY;
    return surfaceKind;
}

/* ---- The exits */

static s32 exitLocked;

void G64SetExitLock(s32 on) {
    exitLocked = on != 0;
}

s32 G64ModsExitLocked(void) {
    return exitLocked;
}

/* ---- Clones */

/* One frame of a player's path: what a clone needs to look as the glove did. */
typedef struct ClonePose {
    Vec3 pos;
    Vec3 rot;
    Quat rotQuat;
    Vec3 scale;
    f32 animTime;
    s16 anim;
    s16 alpha;
    s32 flags;
} ClonePose;

/* Each clone's player plus 1 (0: no clone), delay, and the length of its player's path when the clone was set: a
   clone follows the path from there on. The players whose path is kept, a bit each, and each path's length so far.
   A path is a ring of G64_CLONE_PATH frames. */
static s8 clonePlayer[G64_CLONES];
static s16 cloneDelay[G64_CLONES];
static s32 cloneFrom[G64_CLONES];
static u32 recording;
static s32 pathLen[G64_MAX_PLAYERS];
static PTR32(ClonePose) path[G64_MAX_PLAYERS];
static PTR32(Actor) cloneActor[G64_CLONES];
static PTR32(AnimState) cloneAnim[G64_CLONES];

void G64SetClone(s32 k, s32 player, s32 delay) {
    if (k < 0 || k >= G64_CLONES || player < 0 || player >= G64_MAX_PLAYERS || delay < 1 || delay >= G64_CLONE_PATH)
        return;
    clonePlayer[k] = (s8)(player + 1);
    cloneDelay[k] = (s16)delay;
    cloneFrom[k] = (recording & (1u << player)) ? pathLen[player] : 0;
    recording |= 1u << player;
}

void G64RemoveClone(s32 k) {
    if (k < 0 || k >= G64_CLONES)
        return;
    clonePlayer[k] = 0;
    cloneDelay[k] = 0;
    cloneFrom[k] = 0;
}

/* The pose clone k shows now, or NULL. */
static ClonePose *clone_pose(s32 k) {
    s32 p, d, at;
    ClonePose *ring;
    if (k < 0 || k >= G64_CLONES || clonePlayer[k] == 0)
        return NULL;
    p = clonePlayer[k] - 1;
    d = cloneDelay[k];
    ring = path[p];
    if (ring == NULL || pathLen[p] - cloneFrom[k] <= d || G64PlayerGlove(p) == NULL)
        return NULL;
    at = (pathLen[p] - 1 - d) % G64_CLONE_PATH;
    return &ring[at];
}

s32 G64ClonePosition(s32 k, f32 *x, f32 *y, f32 *z) {
    ClonePose *pose = clone_pose(k);
    if (pose == NULL)
        return 0;
    *x = pose->pos.x;
    *y = pose->pos.y;
    *z = pose->pos.z;
    return 1;
}

/* A player's path starts again: their clones follow it from its new start. */
static void forget_path(s32 p) {
    s32 k;
    pathLen[p] = 0;
    for (k = 0; k < G64_CLONES; k++)
        if (clonePlayer[k] == p + 1)
            cloneFrom[k] = 0;
}

/* Once a frame, before the script runs: the gloves of the players whose path is kept go into their paths. A player
   who has no glove here starts a new path when they come back. Nothing is kept while the game is paused. */
void G64ModsFrame(void) {
    s32 p;
    if (recording == 0 || gamePaused || !GameBeingPlayed())
        return;
    for (p = 0; p < G64_MAX_PLAYERS; p++) {
        Actor *g;
        ClonePose *pose;
        if (!(recording & (1u << p)))
            continue;
        g = G64PlayerGlove(p);
        if (g == NULL) {
            forget_path(p);
            continue;
        }
        if (path[p] == NULL) {
            path[p] = (ClonePose *)JallocAlloc(sizeof(ClonePose) * G64_CLONE_PATH, 1, "G64ClonePath");
            if (path[p] == NULL)
                continue;
            forget_path(p);
        }
        pose = &((ClonePose *)path[p])[pathLen[p] % G64_CLONE_PATH];
        pose->pos = g->pos;
        pose->rot = g->rot;
        pose->rotQuat = g->rotQuat;
        pose->scale = g->scale;
        pose->alpha = g->alpha;
        pose->flags = g->flags;
        if (g->anim != NULL) {
            pose->anim = g->anim->current;
            pose->animTime = g->anim->time;
        } else {
            pose->anim = -1;
            pose->animTime = 0.0f;
        }
        /* A path runs for at most 2^31 frames, more than three years of play. */
        if (pathLen[p] < 0x7FFFFFFF)
            pathLen[p]++;
    }
}

/* The actor's links (next, prev, the collision and drawing lists) stay the clone's own, as a player's proxy's do
   (g64players.c). Flags a clone must not have: collisions (8) and the wind (0x400, 0x800). 4 keeps it off the
   collision list. */
#define CLONE_LINKS 0x18
#define CLONE_CLEAR (8 | 0x400 | 0x800)

static void hide_clone(Actor *a) {
    ZERO_VECTOR(&a->scale);
    a->flags &= ~0x100;
}

static Actor *new_clone(const Actor *from) {
    Actor *a = (Actor *)JallocAlloc(sizeof(Actor), 1, "G64Clone");
    if (a == NULL)
        return NULL;
    memcpy((u8 *)a + CLONE_LINKS, (const u8 *)from + CLONE_LINKS, sizeof(Actor) - CLONE_LINKS);
    a->flags = (a->flags | 4) & ~CLONE_CLEAR;
    a->link = NULL;
    AddActor(a);
    /* At the back of the list, as a proxy (new_proxy in g64players.c): the outro takes the first actor. */
    if (a->next && a->prev == &actorList.head) {
        a->prev->next = a->next;
        a->next->prev = a->prev;
        a->next = &actorList.head;
        a->prev = actorList.head.prev;
        actorList.head.prev->next = a;
        actorList.head.prev = a;
    }
    return a;
}

/* After the players' proxies (main.c, GraphicsStep): each clone's actor is its player's glove as it is now, moved
   and turned and animated as it was then. A clone that isn't shown is hidden. */
void G64ModsProxies(void) {
    s32 k;
    for (k = 0; k < G64_CLONES; k++) {
        ClonePose *pose = clone_pose(k);
        Actor *g, *a;
        AnimState *an;
        if (pose == NULL) {
            if (cloneActor[k] != NULL)
                hide_clone(cloneActor[k]);
            continue;
        }
        g = G64PlayerGlove(clonePlayer[k] - 1);
        if (cloneActor[k] == NULL) {
            cloneActor[k] = new_clone(g);
            if (cloneActor[k] == NULL)
                continue;
        }
        if (cloneAnim[k] == NULL && g->anim != NULL)
            cloneAnim[k] = (AnimState *)JallocAlloc(sizeof(AnimState), 1, "G64CloneAnim");
        a = cloneActor[k];
        memcpy((u8 *)a + CLONE_LINKS, (const u8 *)g + CLONE_LINKS, sizeof(Actor) - CLONE_LINKS);
        a->flags = (pose->flags | 4) & ~CLONE_CLEAR;
        a->link = NULL;
        a->pos = pose->pos;
        a->prevPos = pose->pos;
        a->vel.x = a->vel.y = a->vel.z = 0.0f;
        a->rot = pose->rot;
        a->rotAim = pose->rot;
        a->rotQuat = pose->rotQuat;
        a->scale = pose->scale;
        a->alpha = pose->alpha;
        an = cloneAnim[k];
        if (g->anim != NULL && an != NULL) {
            *an = *(AnimState *)g->anim;
            if (pose->anim >= 0 && pose->anim < an->numAnims) {
                an->current = pose->anim;
                an->time = pose->animTime;
            }
            an->queueLen = 0;
            a->anim = an;
        } else {
            a->anim = NULL;
        }
    }
}

u32 G64ModsTint(Actor *a) {
    s32 k;
    if (a == NULL)
        return 0;
    for (k = 0; k < G64_CLONES; k++)
        if (cloneActor[k] != NULL && a == cloneActor[k])
            return 0x3A1858;
    return 0;
}

/* ---- Garibs */

/* Garib number k of the level's ordinary garibs, in the order of G64GaribPlace (g64players.c), with the taken ones,
   and the group that holds it. A garib that the Forge deleted isn't counted. */
static Garib *garib_at(s32 k, GaribGroup **group) {
    GaribGroup *g;
    Garib *garib;
    s32 n = 0;
    for (g = garibGroupList.head.prev; g != &garibGroupList.head; g = g->prev) {
        for (garib = g->garibs.head.prev; garib != &g->garibs.head; garib = garib->prev) {
            if (garib->type != NORMAL_GARIB || G64ForgeGaribDeleted(garib))
                continue;
            if (n++ == k) {
                if (group)
                    *group = g;
                return garib;
            }
        }
    }
    return NULL;
}

s32 G64GaribTotal(void) {
    GaribGroup *g;
    Garib *garib;
    s32 n = 0;
    for (g = garibGroupList.head.prev; g != &garibGroupList.head; g = g->prev)
        for (garib = g->garibs.head.prev; garib != &g->garibs.head; garib = garib->prev)
            if (garib->type == NORMAL_GARIB && !G64ForgeGaribDeleted(garib))
                n++;
    return n;
}

s32 G64GaribState(s32 k, f32 *x, f32 *y, f32 *z) {
    Garib *garib;
    if (k < 0)
        return -1;
    garib = garib_at(k, NULL);
    if (garib == NULL)
        return -1;
    *x = garib->sprite.pos.x;
    *y = garib->sprite.pos.y;
    *z = garib->sprite.pos.z;
    /* A group that hangs in the air (suspended) can be taken too: only active matters. */
    return abs(garib->active) == 1;
}

/* The garibs' sprites that a script colored. The garib's picture is red and yellow, with no blue: a color multiplied
   into it alone can't make it purple. PrintSprite draws these with the color multiplied in and the color's blue
   added (G64ModsSpriteTint). Only the drawing reads the list. */
#define TINTED_MAX 256
static PTR32(GameSprite) tinted[TINTED_MAX];
static s32 tintedCount;

s32 G64TintGarib(s32 k, u32 rgb) {
    Garib *garib;
    s32 i;
    if (k < 0)
        return 0;
    garib = garib_at(k, NULL);
    if (garib == NULL)
        return 0;
    garib->sprite.r = (u8)(rgb >> 16);
    garib->sprite.g = (u8)(rgb >> 8);
    garib->sprite.b = (u8)rgb;
    for (i = 0; i < tintedCount && tinted[i] != &garib->sprite; i++)
        ;
    if ((rgb & 0xFFFFFF) == 0xFFFFFF) {
        if (i < tintedCount)
            tinted[i] = tinted[--tintedCount];
    } else if (i == tintedCount && tintedCount < TINTED_MAX) {
        tinted[tintedCount++] = &garib->sprite;
    }
    return 1;
}

s32 G64ModsSpriteTint(GameSprite *sprite, u8 *envBlue) {
    s32 i;
    for (i = 0; i < tintedCount; i++) {
        if (tinted[i] == sprite) {
            *envBlue = (u8)(sprite->b * 3 / 4);
            return 1;
        }
    }
    return 0;
}

/* ---- The level's memory */

/* The level's heap is freed (FreeLevel, through G64ExtraPlayersFree): the clones' actors leave the actor list, and
   nothing here points into the heap any more. What the script set (the surface, the lock, the clones) stays. */
void G64ModsFree(void) {
    s32 k;
    tintedCount = 0;
    for (k = 0; k < G64_CLONES; k++) {
        if (cloneActor[k] != NULL) {
            SubActor(cloneActor[k]);
            JallocFree(&cloneActor[k]);
        }
        if (cloneAnim[k] != NULL)
            JallocFree(&cloneAnim[k]);
    }
    for (k = 0; k < G64_MAX_PLAYERS; k++) {
        if (path[k] != NULL)
            JallocFree(&path[k]);
        forget_path(k);
    }
    if (surfaceVtx != NULL)
        JallocFree(&surfaceVtx);
}

u32 G64ModsHash(void) {
    u32 h = 2166136261u;
    s32 k;
    u32 y;
    s32 used = surfaceKind != 0 || exitLocked || recording != 0;
    if (!used)
        return 0;
    memcpy(&y, &surfaceY, sizeof y);
#define MIX(v) (h = (h ^ (u32)(v)) * 16777619u)
    MIX(surfaceKind);
    MIX(y);
    MIX(exitLocked);
    MIX(recording);
    for (k = 0; k < G64_CLONES; k++) {
        MIX(clonePlayer[k]);
        MIX(cloneDelay[k]);
        MIX(cloneFrom[k]);
    }
    for (k = 0; k < G64_MAX_PLAYERS; k++)
        MIX(pathLen[k]);
#undef MIX
    return h ? h : 1;
}

PORT_C_END
