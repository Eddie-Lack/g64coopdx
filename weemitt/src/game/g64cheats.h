/* g64coopdx: cheats in the online game (g64cheats.c). The host puts each change into a game as a session event on a
   confirmed frame (src/client/cheats.h). Every machine makes it in the same frame. */
#ifndef G64CHEATS_H
#define G64CHEATS_H

/* The cheats of the game's own list (cheat.c, cheatInfo). */
#define G64_CHEATS 26
/* The cheats that hold for the whole session: INFINITE LIVES, INFINITE ENERGY, OPEN PORTALS and OPEN LEVELS. The
   host keeps them on in every game. The others belong to one game. */
#define G64_CHEATS_HELD ((1u << 3) | (1u << 6) | (1u << 24) | (1u << 25))
/* The exit type of a player whom a cheat sends to a level (enum ExitType has no such type). */
#define G64_CHEAT_EXIT 100

/* The session's cheat state in this game: the cheats held on, and 1 when every player may use the cheats. The
   second is only shown: the host decides who may. */
void G64CheatState(u32 held, s32 open);
/* The same for a game that is about to start its level: port_game_start_level turns the held cheats on. */
void G64CheatStart(u32 held, s32 open);
u32 G64CheatHeld(void);
s32 G64CheatOpen(void);
/* Before each frame: the held cheats stay on. */
void G64CheatFrame(void);
/* Turns a cheat of the game's list on or off. The game's flash and message show only when something changed. A cheat that changes the level (LOW GRAVITY) or every ball (BIG BALL)
   holds for everyone in this game. A spell or a camera turn is for the players of the mask, a bit for each player
   number. ALL CHEATS OFF! turns off every cheat of this game. */
void G64CheatSet(s32 num, s32 on, u32 players);
/* Full health for the players of the mask. */
void G64CheatHealth(u32 players);
/* The players of the mask go back to their last checkpoint. */
void G64CheatCheckpoint(u32 players);
/* The players of the mask leave for a level, as by an exit (g64players.c). The host moves them. */
void G64CheatSend(u32 players, s32 level, s32 world);
/* A player who came into a running level, in slot i: their ball gets what the cheats that are on gave the others. */
void G64CheatArrive(s32 i);
/* For the window: the cheats that are on for a player (the spells are each player's own), and the cheats that can
   go on for them now. A cheat of the whole game needs the game's consent for every player in it (CheatAllowed). A
   spell or a camera turn needs it for the player, and waits until the level's opening has ended and every player has
   their glove. 0 for a player who isn't in this game. Call them between two frames. */
u32 G64CheatOn(s32 player);
u32 G64CheatUsable(s32 player);
/* A cheat's name in the game's list, or "". */
const char *G64CheatName(s32 num);
/* A number for the hash that machines compare: 0 while the session has no cheat state. */
u32 G64CheatHash(void);

#endif
