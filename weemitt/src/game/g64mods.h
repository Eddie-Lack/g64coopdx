/* g64coopdx: what a level pack's script may change in the game for a game mode (g64mods.c, docs/scripts.md in the
   repository around this copy of weemitt). */
#ifndef G64MODS_H
#define G64MODS_H

struct Actor;

/* The surface: a flat plane over the whole level at a height, drawn as water (1) or lava (2), or none (0). It is only
   a picture: what it does to a glove is the script's. */
#define G64_SURFACE_NONE 0
#define G64_SURFACE_WATER 1
#define G64_SURFACE_LAVA 2
void G64SetSurface(s32 kind, f32 y);
/* While on, the level's exits take no player (G64CheckExit in g64players.c). */
void G64SetExitLock(s32 on);
s32 G64ModsExitLocked(void);

/* Clones: up to G64_CLONES copies of players' gloves. Clone k follows player p's path from the frame it is set, delay
   frames behind, 1 to G64_CLONE_PATH - 1: it shows once the player has gone on for that many frames, where the glove
   was then. The game keeps the path of a player that a clone has named, from the first such frame, until the player
   leaves the level. */
#define G64_CLONES 64
#define G64_CLONE_PATH 600
void G64SetClone(s32 k, s32 player, s32 delay);
void G64RemoveClone(s32 k);
/* 1 and the clone's place when clone k is shown now. */
s32 G64ClonePosition(s32 k, f32 *x, f32 *y, f32 *z);

/* The level's garibs, the ordinary ones only, numbered from 0 in the order of the level's lists. A garib taken stays
   in the list. G64GaribState gives 1 and its place when it can be taken now, 0 and its place when it is taken or not
   out yet, and -1 when there's no garib with that number. */
s32 G64GaribTotal(void);
s32 G64GaribState(s32 k, f32 *x, f32 *y, f32 *z);
/* Sets the garib's color as 0xRRGGBB. The game multiplies it into the garib's picture, and adds three quarters of its
   blue: the picture has none. 0xFFFFFF is its own. */
s32 G64TintGarib(s32 k, u32 rgb);
/* For PrintSprite: 1 and the blue to add when a script colored this sprite's garib. */
struct GameSprite;
s32 G64ModsSpriteTint(struct GameSprite *sprite, u8 *envBlue);

/* The game's side: once a frame before the script runs (the clones' paths), after the players' proxies are updated
   (the clones' actors), in the world's drawing (the surface), and when the level's memory is freed. */
void G64ModsFrame(void);
void G64ModsProxies(void);
void G64ModsDrawSurface(void);
void G64ModsFree(void);
/* A clone's color, which DrawActor multiplies into the glove's (G64ActorTint), or 0 for an actor that isn't one. */
u32 G64ModsTint(struct Actor *a);
/* A number for the comparison between machines: the surface, the lock and the clones. 0 while no script has used
   them. The paths and the clones' actors are in the game's memory, which the state hash covers already. */
u32 G64ModsHash(void);

#endif
