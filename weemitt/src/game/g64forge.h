/* g64coopdx: the Forge, an editor inside the running game (docs/forge.md of the Forge's repository).
 *
 * Edit mode: a player who edits is parked. Their glove, ball and cameras stand G64_FORGE_PARK_LIFT above the level,
 * and the game runs no part of the frame for them (g64players.c). They come back at a place the edit names.
 *
 * Objects: a platform, an enemy, a garib or a pick-up that the game made from the level file. A ref names one: its
 * kind in the top 4 bits and its place in the game's list of that kind in the low 12. Every machine has the same
 * lists at the same frame, so a ref names the same object everywhere.
 *
 * Every function that changes the game is called from a session event at a confirmed frame (src/client/instances.c),
 * or on a view's copy of the state that is loaded again after the draw. They use no library math: every machine
 * computes the same bits. */
#ifndef G64FORGE_H
#define G64FORGE_H

#define G64_FORGE_PARK_LIFT 1000000.0f
/* The farthest place an edit may name, on each axis. */
#define G64_FORGE_MAX_COORD 100000.0f

#define G64_FORGE_PLATFORM 0
#define G64_FORGE_ENEMY 1
#define G64_FORGE_GARIB 2
#define G64_FORGE_PICKUP 3
#define G64_FORGE_KINDS 4
#define G64_FORGE_MAX_INDEX 4096
#define G64_FORGE_REF(kind, index) ((u16)(((kind) << 12) | (index)))

#define G64_FORGE_MOVABLE 1
#define G64_FORGE_TURNABLE 2
#define G64_FORGE_PATH 4   /* a platform that follows a path: its anchor is the first path point */
#define G64_FORGE_STATIC 8 /* a platform whose collision faces the game built once */
#define G64_FORGE_DELETABLE 16
#define G64_FORGE_EXIT 32   /* a platform that takes a player out of the level */

/* The most objects of one kind that have a ref. An object's ref never changes and is never given again while the
   level runs: a platform's, a garib's and a pick-up's index is the count of those made before it, and an enemy's is
   its place in the game's table. */
#define G64_FORGE_SLOTS 2048

/* An object's state in the Forge. */
#define G64_FORGE_LOCKED 1  /* no edit changes it until it is unlocked */
#define G64_FORGE_DELETED 2 /* out of the level: hidden, and kept for an undo */
#define G64_FORGE_ADDED 4   /* made by an edit, not by the level file */
#define G64_FORGE_EDITED 8  /* an edit moved or turned it */

/* What an add makes: the kind in the top 4 bits, as in a ref. The low 12 bits are, for a platform, the object's
   place in the level's object banks; for an enemy, a garib or a pick-up, its type. */
#define G64_FORGE_WHAT(kind, index) ((u16)(((kind) << 12) | (index)))
#define G64_FORGE_NO_WHAT 0xFFF
/* The most bytes of one object's tokens (G64ForgeTokens). */
#define G64_FORGE_TOKENS_MAX 96

typedef struct G64ForgeObject {
    u16 ref;
    u8 kind;
    u8 flags;      /* G64_FORGE_MOVABLE and the others */
    s32 type;      /* the actor's type (enum ActorType), a garib's or a pick-up's type */
    f32 anchor[3]; /* the place a move sets: one that the object's own motion doesn't change */
    f32 draw[3];   /* where the object is now */
    f32 radius;
    f32 qy, qw;    /* a platform's turn about the vertical axis, as a quaternion's y and w */
    f32 yaw;       /* an enemy's turn, in radians */
    char name[20];
    u32 fileAt;    /* the offset in the level file of the token that made it, plus 1, or 0 */
    u16 what;      /* what an add of the same thing names (G64_FORGE_WHAT) */
    u8 state;      /* G64_FORGE_LOCKED and the others */
    u8 tagged;     /* the level's puzzles may name it */
    f32 startYaw;  /* an enemy's turn at its start, in radians; -1 for an enemy that has none */
} G64ForgeObject;

/* One thing the palette offers. */
#define G64_FORGE_CHOICE_LEVEL 0x80 /* a model that one of the level's own platforms uses */
typedef struct G64ForgeChoice {
    u16 what;
    u8 fits;       /* an add would be carried out now */
    u8 size;       /* a platform's size class, 0 to 3, and G64_FORGE_CHOICE_LEVEL */
    char name[20];
} G64ForgeChoice;

/* Parks a player, by number. Returns 0, and changes nothing, for a player who isn't in play: not in this game,
   parked already, dying, held, in a cameo, or before the level's opening has ended. */
s32 G64ForgePark(s32 player);
/* 1 when G64ForgePark would park the player now. It only reads. */
s32 G64ForgeCanPark(s32 player);
/* Brings a parked player back with the glove at a place. Returns 0 for a player who isn't parked. */
s32 G64ForgeUnpark(s32 player, f32 x, f32 y, f32 z);
s32 G64ForgeParked(s32 player);
/* 1 when the player in the game's own variables is parked (main.c). */
s32 G64ForgeGlobalsParked(void);
/* Moves an object's anchor to a place, for a parked player. Returns 0, and changes nothing, for a ref that names
   no movable object, a place out of range, or a player who isn't parked. */
s32 G64ForgeMove(s32 player, u16 ref, f32 x, f32 y, f32 z);
/* Turns an object about the vertical axis: a platform to the quaternion (0, qy, 0, qw), an enemy to yaw. */
s32 G64ForgeTurn(s32 player, u16 ref, f32 qy, f32 qw, f32 yaw);
/* The level's objects, for picking and the panel. They only read. */
s32 G64ForgeObjects(G64ForgeObject *out, s32 max);
s32 G64ForgeFind(u16 ref, G64ForgeObject *out);
/* Every object that has a ref, the deleted ones too: for saving the level. */
s32 G64ForgeAll(G64ForgeObject *out, s32 max);

/* Locks or unlocks an object, for a parked player. A locked object is not moved, turned or deleted. Returns 0 when
   nothing changed. */
s32 G64ForgeLock(s32 player, u16 ref, s32 on);
/* Takes an object out of the level, or brings a deleted one back. A deleted object keeps its ref and its memory:
   the game no longer draws it, collides with it or runs it. */
s32 G64ForgeDelete(s32 player, u16 ref);
s32 G64ForgeRestore(s32 player, u16 ref);
/* Adds an object at a place, for a parked player. Returns the new object's ref plus 1, or 0 when it doesn't fit:
   the level's banks don't hold it, or the heap, the block list or a list of the game is too full. */
s32 G64ForgeAdd(s32 player, u16 what, f32 x, f32 y, f32 z);
/* Where an object that an edit places on the way from one place to another should stand. The way is walked in
   short steps. Where it goes down through a floor, the place is on that floor, lift above it. Otherwise it is the
   way's end, and above the water when the end is under water. It only reads. Returns 1 when the way met a floor. */
s32 G64ForgeGround(const f32 from[3], const f32 to[3], f32 lift, f32 out[3]);
/* 1 when G64ForgeAdd would add it now. It only reads. */
s32 G64ForgeCanAdd(u16 what);
/* What the palette offers of a kind. It only reads. */
s32 G64ForgePalette(s32 kind, G64ForgeChoice *out, s32 max);
/* The level file's tokens that make an object, without an end token: what G64ForgeAdd reads, and what a saved level
   holds for an added object. yaw is a platform's or an enemy's turn in radians. Returns the bytes, or 0. */
s32 G64ForgeTokens(u16 what, const f32 pos[3], f32 yaw, u8 *out, s32 max);
/* A number of the Forge's own state (parked players, objects' states), for the hash that machines compare. 0 while
   no edit has been made in the level. */
u32 G64ForgeHash(void);

/* The game tells the Forge what it makes and frees (platform.c, collect.c, parse.c). */
void G64ForgeLevelStart(void);
void G64ForgeParseAt(s32 at);
void G64ForgePlatformsReset(void);
void G64ForgePlatformMade(struct Platform *platform);
void G64ForgePlatformGone(struct Platform *platform);
void G64ForgePickupsReset(void);
void G64ForgePickupMade(struct Collectable *pickup);
void G64ForgePickupGone(struct Collectable *pickup);
void G64ForgeEnemyMade(s32 index);
void G64ForgeGaribsReset(void);
void G64ForgeGaribMade(struct Garib *garib);
/* 1 for a garib that an edit deleted (collect.c: a puzzle that drops a group leaves it out). */
s32 G64ForgeGaribDeleted(struct Garib *garib);
s32 G64ForgeEnemyDeleted(s32 index);
/* The parser tells the Forge that the level's file is read (parse.c). */
void G64ForgeParsed(void);
/* 1 while the level's file with every added object would be read to its end: the parser stops a file that takes
   too many blocks. */
s32 G64ForgeSaveFits(void);

#endif
