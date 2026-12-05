/* g64coopdx: cheats in the online game (g64cheats.h). The game's own cheat code (cheat.c) works on the one player
   in the game's variables. Here each player's part runs with that player swapped in, as a hazard's does
   (g64players.c, G64HazardBegin). */
PORT_C_BEGIN
#include "common.h"
#include "actor.h"
#include "ball.h"
#include "hand.h"
#include "cheat.h"
#include "game.h"
#include "text.h"
#include "sound.h"
#include "g64players.h"
#include "g64cheats.h"

extern s32 cheatActivated;
extern s32 cheatCount;
extern PTR32(struct Text) cheatText;
extern Vec3 cameraUpVectAim;
void SubText(struct Text *text);
void SetFont(u8 type);
struct Text *NEW_TEXT(s16 x, s16 y, u8 r, u8 g, u8 b, u8 a, f32 sx, f32 sy, u8 oneShot, char *str, u8 centre);
void FlashScreen(s16 r, s16 g, s16 b, s16 fadeVal, s16 fadeStep);
void G64CheatBits(u32 clear, u32 set);

/* The cheats that give every ball or glove something: POWERBALL, CONTROL BALL, ENEMY BALL, BIG BALL and FISH EYE.
   Their bit is the game's: they hold for every player in it. */
#define EVERY_PLAYER ((1u << 4) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 10))
/* The ones a player who comes later gets too. CONTROL BALL is left out: it would take the ball out of the hand of a
   glove that has just arrived. */
#define ON_ARRIVAL ((1u << 4) | (1u << 7) | (1u << 9) | (1u << 10))
/* The spells: DEATH SPELL to FROGGY. Each player has their own. */
#define SPELLS (0x7Fu << 14)
#define ALL_OFF 22

/* The session's state as this game has it. It is part of the game's state: the engine's savestates hold it. */
static u32 held;
static s32 everyone;

void G64CheatStart(u32 newHeld, s32 open) {
    held = newHeld & G64_CHEATS_HELD;
    everyone = open != 0;
}

void G64CheatState(u32 newHeld, s32 open) {
    newHeld &= G64_CHEATS_HELD;
    /* A cheat that is no longer held goes off. */
    G64CheatBits(held & ~newHeld, newHeld);
    held = newHeld;
    everyone = open != 0;
}

u32 G64CheatHeld(void) {
    return held;
}

s32 G64CheatOpen(void) {
    return everyone;
}

void G64CheatFrame(void) {
    if (held)
        cheatActivated |= (s32)held;
}

u32 G64CheatHash(void) {
    return held | (everyone ? 0x80000000u : 0);
}

const char *G64CheatName(s32 num) {
    return num >= 0 && num < G64_CHEATS ? cheatInfo[num].msg : "";
}

/* The state a cheat shows for the player in the game's variables, as the pause menu's list shows it (cheat.c): a
   spell follows the spell itself. */
static s32 on_now(s32 num) {
    switch (num) {
        case 14:
            return player.powerups[DEATH] != 0;
        case 15:
            return player.powerups[FROGGY] != 0;
        case 16:
            return player.powerups[HERCULES] != 0;
        case 17:
            return player.powerups[SPEEDUP] != 0;
        case 18:
            return player.powerups[BOOMERANGBALL] != 0;
        case 19:
            return player.powerups[VANISHBALL] != 0;
        case 20:
            return handControl.spellTimer[2] > 50;
    }
    return (cheatActivated & (1 << num)) != 0;
}

/* The game's own switch of a cheat, for the player in the game's variables, to on or off. The game's code flips
   the bit: it is set the other way first. */
static void flip_to(s32 num, s32 on) {
    if (on)
        cheatActivated &= ~(1 << num);
    else
        cheatActivated |= 1 << num;
    ActivateCheat((u8)num, 0);
}

/* The cheats that are each player's own: the spells and the two camera turns. */
#define PER_PLAYER (SPELLS | (1u << 11) | (1u << 12))

/* The cheats that the game takes now for the player in its variables (CheatAllowed). */
static u32 usable_bits(void) {
    u32 r = 0;
    s32 j;
    for (j = 0; j < G64_CHEATS; j++)
        if (CheatAllowed(j))
            r |= 1u << j;
    return r;
}

/* The cheats that the game takes now for every player in this game. */
static u32 usable_all(void) {
    u32 r = usable_bits();
    s32 i;
    for (i = 1; i < g64Players && i < G64_MAX_PLAYERS; i++)
        if (G64HazardBegin(i)) {
            r &= usable_bits();
            G64HazardEnd(i);
        }
    return r;
}

/* One player's part of a cheat, for the player in the game's variables. Returns 1 when something changed. */
static s32 one_player(s32 num, s32 on) {
    if (num == 11 || num == 12) {
        ActivateCheat((u8)num, 0);
        return 1;
    }
    if ((SPELLS >> num) & 1) {
        /* The game's code turns a spell on or off by the spell's own state. Its bit only follows. */
        if (on_now(num) == (on != 0) || !CheatAllowed(num))
            return 0;
        ActivateCheat((u8)num, 0);
        return 1;
    }
    if (num == ALL_OFF) {
        s32 j, changed = 0;
        for (j = 0; j < G64_CHEATS; j++)
            if (((SPELLS >> j) & 1) && on_now(j) && CheatAllowed(j)) {
                ActivateCheat((u8)j, 0);
                changed = 1;
            }
        if (cameraUpVectAim.x != 0.0f || cameraUpVectAim.z != 0.0f || cameraUpVectAim.y != 1.0f)
            changed = 1;
        cameraUpVectAim.x = 0.0f;
        cameraUpVectAim.z = 0.0f;
        cameraUpVectAim.y = 1.0f;
        return changed;
    }
    flip_to(num, on);
    return 1;
}

/* Runs one_player for each player of the mask who is in this game. Returns 1 when something changed.

   A player's own cheat waits for the level: it does nothing until the level's opening has ended and every player has
   their glove (G64PlayersReady). The other players' gloves are made then, as copies of the first player's. A copy of
   a glove that is a frog would share the frog's object with it, and each of the two would free it when its spell
   ends. */
static s32 each_player(u32 players, s32 num, s32 on) {
    s32 i, changed = 0;
    if ((((PER_PLAYER >> num) & 1) || num == ALL_OFF) && !G64PlayersReady())
        return 0;
    for (i = 0; i < g64Players && i < G64_MAX_PLAYERS; i++) {
        if (!((players >> g64Member[i]) & 1))
            continue;
        if (i == 0) {
            changed |= one_player(num, on);
        } else if (G64HazardBegin(i)) {
            changed |= one_player(num, on);
            G64HazardEnd(i);
        }
    }
    return changed;
}

/* The game's message for a cheat, as its code entry shows it, for everyone in the level. */
static void show(s32 num, s32 on) {
    char buf[64];
    if (cheatText != NULL)
        SubText(cheatText);
    SetFont(0);
    if (cheatInfo[num].type == 1)
        sprintf(buf, "%.32s", cheatInfo[num].msg);
    else
        sprintf(buf, "%.32s %s", cheatInfo[num].msg, on ? "ON!" : "OFF!");
    cheatText = NEW_TEXT(320, 120, 255, 255, 255, 255, 1.0f, 1.0f, 0, buf, 0);
    cheatCount = 0;
    PlaySampleNot3D(142, 100, 128, 128);
}

/* Sets one cheat. Returns 1 when something changed. */
static s32 set(s32 num, s32 on, u32 players) {
    u32 bit = 1u << num;
    on = on != 0;
    if (PER_PLAYER & bit)
        return each_player(players, num, on);
    /* A cheat of the game that is already as asked stays as it is. */
    if ((((u32)cheatActivated & bit) != 0) == on)
        return 0;
    /* The game refuses some cheats in some levels and states (CheatAllowed). One that it refuses for a player in
       this game doesn't go on. */
    if (on && !(usable_all() & bit))
        return 0;
    if (EVERY_PLAYER & bit) {
        each_player(0xFFFFu, num, on);
        cheatActivated = on ? (s32)((u32)cheatActivated | bit) : (s32)((u32)cheatActivated & ~bit);
    } else {
        /* A bit alone, or with a change to the level (LOW GRAVITY, MAD GARIBS): once. */
        flip_to(num, on);
    }
    return 1;
}

void G64CheatSet(s32 num, s32 on, u32 players) {
    s32 j, changed = 0;
    if (num < 0 || num >= G64_CHEATS)
        return;
    if (num == ALL_OFF) {
        for (j = 0; j < G64_CHEATS; j++)
            if (cheatInfo[j].type == 0 && !((SPELLS >> j) & 1))
                changed |= set(j, 0, 0xFFFFu);
        changed |= each_player(0xFFFFu, ALL_OFF, 0);
        /* The spells' bits only follow the spells: they are off now. The held cheats stay. */
        cheatActivated = (s32)(((u32)cheatActivated & ~SPELLS) | held);
    } else {
        changed = set(num, on, players);
    }
    /* The game's flash and message, only for a change. */
    if (changed) {
        FlashScreen(255, 255, 255, 255, -30);
        show(num, on);
    }
}

void G64CheatHealth(u32 players) {
    s32 p;
    for (p = 0; p < G64_MAX_PLAYERS; p++)
        if ((players >> p) & 1)
            G64SetPlayerHealth(p, 3);
}

void G64CheatCheckpoint(u32 players) {
    s32 p;
    for (p = 0; p < G64_MAX_PLAYERS; p++)
        if (((players >> p) & 1) && G64HasPlayer(p))
            G64PlayerAction(p, G64_ACTION_CHECKPOINT);
}

static void arrive(void) {
    s32 j;
    for (j = 0; j < G64_CHEATS; j++)
        if (((ON_ARRIVAL >> j) & 1) && (cheatActivated & (1 << j))) {
            flip_to(j, 1);
            cheatActivated |= 1 << j;
        }
}

void G64CheatArrive(s32 i) {
    if (!((u32)cheatActivated & ON_ARRIVAL))
        return;
    if (i >= 1 && G64HazardBegin(i)) {
        arrive();
        G64HazardEnd(i);
    }
}

/* Runs fn for the player with this number, in the game's variables. 0 when the player isn't in this game. */
static u32 for_player(s32 player, u32 (*fn)(void)) {
    s32 i;
    u32 r = 0;
    for (i = 0; i < g64Players && i < G64_MAX_PLAYERS; i++) {
        if (g64Member[i] != player)
            continue;
        if (i == 0) {
            r = fn();
        } else if (G64HazardBegin(i)) {
            r = fn();
            G64HazardEnd(i);
        }
    }
    return r;
}

static u32 on_bits(void) {
    u32 r = (u32)cheatActivated & ~SPELLS & ((1u << G64_CHEATS) - 1);
    s32 j;
    for (j = 14; j <= 20; j++)
        if (on_now(j))
            r |= 1u << j;
    return r;
}

u32 G64CheatOn(s32 player) {
    return for_player(player, on_bits);
}

u32 G64CheatUsable(s32 player) {
    u32 own, r;
    if (!G64HasPlayer(player))
        return 0;
    own = for_player(player, usable_bits);
    r = (own & PER_PLAYER) | (usable_all() & ~PER_PLAYER);
    if (!G64PlayersReady())
        r &= ~PER_PLAYER;
    return r;
}

PORT_C_END
