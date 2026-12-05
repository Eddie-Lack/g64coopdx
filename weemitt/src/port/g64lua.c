/* g64coopdx: scripts. One Lua state for the game, on a block of memory that is part of the game's own data: a
   savestate holds the block, and a rollback takes the scripts back with the game. The block holds addresses, so its
   bytes differ between machines. The state hash that machines compare covers the game's memory (port_ram) and not
   this block; G64LuaHash gives a number that is the same on every machine for the same script and inputs, and
   the online game adds it to the hash it compares (src/rollback/engine_game.c)
   (docs/discovery/lua-trial.md in the repository around this copy of weemitt).

   This file is C, as Lua is, and is built with Lua's options (g64lua_conf.h). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "g64lua_conf.h"
#include "../../third_party/lua/lua.h"
#include "../../third_party/lua/lauxlib.h"
#include "../../third_party/lua/lualib.h"

unsigned char g64LuaArena[G64_LUA_ARENA] __attribute__((aligned(16)));

/* The allocator: blocks with their size in front, a free list in the order of addresses, first fit. Its whole
   state is here and in the block. The same calls give the same places on every machine. */
typedef struct Block {
    size_t size;
    struct Block *next;
} Block;
#define HEAD 16
static size_t arenaTop;
static Block *arenaFree;
/* Bytes in use, and the allocations and frees so far. */
static unsigned int luaLive, luaAllocs, luaFrees;
static lua_State *luaState;
/* The state of the scripts' random numbers (game.random), and the players the script has been told about
   (on_join, on_leave), one bit each. Both are part of the game's saved state. */
static unsigned long long luaRandom;
static unsigned int luaSeen;
/* What happened inside the game's step since the script last ran (G64LuaEvent): the kind and the player. The script
   hears of it at the start of the next frame. A step that makes more than EVENT_MAX events loses the later ones,
   the same on every machine. */
#define EVENT_MAX 64
static unsigned char luaEvents[EVENT_MAX][2];
static unsigned int luaEventCount;
/* The line of text that the script shows to each player (game.show), and the frame at which it goes away. It's
   part of the game's saved state: after a rollback the screen shows what the script of the corrected frames set. */
/* The session's values for scripts: SESSION_KEYS whole numbers of 32 bits that every level's script reads, and that
   last from level to level. luaSession is this game's copy. A script doesn't write it: it asks for an amount to be
   added (luaRequests, the key and the amount), the host adds it to the session's value, and the new value comes
   back to every game of the session as a session event at a frame (G64LuaSetSession). startSession is what a game
   starts with: the client sets it the same on every machine before the game is built, and nothing resets it. */
#define SESSION_KEYS 16
#define REQUEST_MAX 8
static unsigned int luaSession[SESSION_KEYS];
static unsigned int startSession[SESSION_KEYS];
static int luaRequests[REQUEST_MAX][2];
static int luaRequestCount;
/* 1 while the script's text runs for the first time. A request made then would never reach the host, which reads
   requests after a frame's step. */
static int luaLoading;
#define SHOW_TEXT 60
#define SHOW_FRAMES_MAX 1200
static char luaShown[16][SHOW_TEXT + 1];
static int luaShownUntil[16];

/* The work that is left to the call into the script that runs now: one for each step of Lua and for each byte the
   script asks for. At 0 the script is stopped (spent, below).
   CALL_BUDGET is the work of one call. The script's first run also compiles its text and builds Lua's libraries,
   so it gets LOAD_BUDGET. The hook runs every HOOK_EVERY steps of Lua, and at every call (CALL_COST). */
#define HOOK_EVERY 1000
#define CALL_COST 50
#define CALL_BUDGET 2000000
#define LOAD_BUDGET 50000000
static long long luaBudget;
static void spent(void);

static void *arena_alloc(size_t n) {
    Block **p, *b;
    if (n > G64_LUA_ARENA) {
        return NULL;
    }
    n = (n + 15) & ~(size_t)15;
    for (p = &arenaFree; (b = *p) != NULL; p = &b->next) {
        if (b->size >= n) {
            if (b->size >= n + 2 * HEAD) {
                Block *rest = (Block *)((unsigned char *)b + HEAD + n);
                rest->size = b->size - n - HEAD;
                rest->next = b->next;
                b->size = n;
                *p = rest;
            } else {
                *p = b->next;
            }
            return (unsigned char *)b + HEAD;
        }
    }
    if (arenaTop + HEAD + n > G64_LUA_ARENA) {
        return NULL;
    }
    b = (Block *)(g64LuaArena + arenaTop);
    b->size = n;
    arenaTop += HEAD + n;
    return (unsigned char *)b + HEAD;
}

/* 1 when block b ends where block c starts. */
static int touches(const Block *b, const Block *c) {
    return (const unsigned char *)b + HEAD + b->size == (const unsigned char *)c;
}

/* Puts a block on the free list and joins it with a free block right after it and right before it. Without the
   joining, a script that asks for ever larger blocks fills the 2 MB with small free ones. */
static void arena_free(void *q) {
    Block *b = (Block *)((unsigned char *)q - HEAD), *prev = NULL, *next;
    for (next = arenaFree; next != NULL && next < b; next = next->next) {
        prev = next;
    }
    if (next != NULL && touches(b, next)) {
        b->size += HEAD + next->size;
        next = next->next;
    }
    b->next = next;
    if (prev == NULL) {
        arenaFree = b;
    } else if (touches(prev, b)) {
        prev->size += HEAD + b->size;
        prev->next = next;
    } else {
        prev->next = b;
    }
}

/* Lua's allocator (lua_Alloc). A request the block can't meet gives NULL, and Lua ends the script's call with a
   memory error: at the same point on every machine. Each new byte also counts as work. A function of Lua's
   libraries that builds a large text then can't run past the limit. */
static void *lua_alloc(void *ud, void *ptr, size_t osize, size_t nsize) {
    void *n;
    (void)ud;
    if (nsize == 0) {
        if (ptr != NULL) {
            arena_free(ptr);
            luaFrees++;
            luaLive -= (unsigned int)osize;
        }
        return NULL;
    }
    if (ptr != NULL) {
        /* A block that already has the room stays where it is. Lua relies on this for a block that shrinks: that
           must not fail. The part that is no longer used goes back to the free list. */
        Block *b = (Block *)((unsigned char *)ptr - HEAD);
        size_t want = (nsize + 15) & ~(size_t)15;
        if (nsize <= G64_LUA_ARENA && want <= b->size) {
            if (b->size >= want + 2 * HEAD) {
                Block *rest = (Block *)((unsigned char *)ptr + want);
                rest->size = b->size - want - HEAD;
                b->size = want;
                arena_free((unsigned char *)rest + HEAD);
            }
            luaLive = luaLive - (unsigned int)osize + (unsigned int)nsize;
            return ptr;
        }
    }
    if (luaBudget <= 0) {
        return NULL;
    }
    luaBudget -= (long long)nsize;
    if (luaBudget <= 0) {
        spent();
        return NULL;
    }
    n = arena_alloc(nsize);
    if (n == NULL) {
        return NULL;
    }
    luaAllocs++;
    if (ptr != NULL) {
        memcpy(n, ptr, osize < nsize ? osize : nsize);
        arena_free(ptr);
        luaLive -= (unsigned int)osize;
    }
    luaLive += (unsigned int)nsize;
    return n;
}

/* Ends the scripts: the block is empty again. */
void G64LuaReset(void) {
    luaState = NULL;
    arenaTop = 0;
    arenaFree = NULL;
    luaLive = luaAllocs = luaFrees = 0;
    luaBudget = 0;
    luaRandom = 0;
    luaSeen = 0;
    luaEventCount = 0;
    memset(luaShown, 0, sizeof luaShown);
    memset(luaShownUntil, 0, sizeof luaShownUntil);
    memset(luaSession, 0, sizeof luaSession);
    luaRequestCount = 0;
}

/* 1 when a script is loaded. */
int G64LuaActive(void) {
    return luaState != NULL;
}

/* Numbers that are the same on every machine for the same script and inputs: the block's high mark, the bytes in
   use, and the allocations and frees so far. */
void G64LuaCounts(unsigned int out[4]) {
    out[0] = (unsigned int)arenaTop;
    out[1] = luaLive;
    out[2] = luaAllocs;
    out[3] = luaFrees;
}

/* One number for the comparison between machines: a hash of the counts above, of the state of the random numbers
   of the players the script has seen, of the events that wait for it, of the text it shows, and of the
   session's values and what the script asked to add to them. The block itself holds addresses and can't be compared. */
unsigned int G64LuaHash(void) {
    unsigned int c[7], k = 2166136261u;
    int i, b;
    G64LuaCounts(c);
    c[4] = (unsigned int)luaRandom;
    c[5] = (unsigned int)(luaRandom >> 32);
    c[6] = luaSeen;
    for (i = 0; i < 7; i++) {
        for (b = 0; b < 32; b += 8) {
            k = (k ^ ((c[i] >> b) & 0xFF)) * 16777619u;
        }
    }
    for (i = 0; i < (int)luaEventCount; i++) {
        k = (k ^ luaEvents[i][0]) * 16777619u;
        k = (k ^ luaEvents[i][1]) * 16777619u;
    }
    for (i = 0; i < SESSION_KEYS; i++) {
        for (b = 0; b < 32; b += 8) {
            k = (k ^ ((luaSession[i] >> b) & 0xFF)) * 16777619u;
        }
    }
    for (i = 0; i < luaRequestCount; i++) {
        k = (k ^ (unsigned int)luaRequests[i][0]) * 16777619u;
        k = (k ^ (unsigned int)luaRequests[i][1]) * 16777619u;
    }
    for (i = 0; i < 16; i++) {
        const char *t = luaShown[i];
        if (t[0] != 0) {
            k = (k ^ (unsigned int)luaShownUntil[i]) * 16777619u;
            for (; *t != 0; t++) {
                k = (k ^ (unsigned char)*t) * 16777619u;
            }
        }
    }
    return k;
}

/* A new, empty state on the block, for the code that loads a script. NULL when the block has no room. */
lua_State *G64LuaNewState(void) {
    G64LuaReset();
    luaBudget = LOAD_BUDGET;
    luaState = lua_newstate(lua_alloc, NULL);
    /* The session's values as they are when this game starts: the script's first run reads them. */
    memcpy(luaSession, startSession, sizeof luaSession);
    return luaState;
}

lua_State *G64LuaState(void) {
    return luaState;
}

/* ---- The power operator */

double g64_lua_pow(lua_State *L, double a, double b) {
    double r = 1.0, x = a;
    long long n;
    if (b == 0.5) {
        return sqrt(a);
    }
    /* A whole exponent of a moderate size: by squaring. Anything else has no exact answer that every system's C
       library agrees on, and is an error in a script. */
    if (!(b >= -1024.0 && b <= 1024.0) || b != (double)(long long)b) {
        if (L != NULL) {
            luaL_error(L, "the power operator takes a whole exponent from -1024 to 1024, or 0.5");
        }
        return 0.0;
    }
    n = (long long)b;
    if (n < 0) {
        n = -n;
        x = 1.0 / x;
    }
    while (n > 0) {
        if (n & 1) {
            r *= x;
        }
        x *= x;
        n >>= 1;
    }
    return r;
}

/* ---- What a script may call */

int G64PlayerPosition(int p, float *x, float *y, float *z);
int G64BallPosition(int p, float *x, float *y, float *z);
int G64PlayerBallType(int p);
int G64PlayerGaribs(int p);
int G64LevelGaribs(void);
int G64PlayerHealth(int p);
int G64PlayerLives(int p);
void G64HurtPlayer(int p);
void G64SetPlayerHealth(int p, int health);
void G64GivePlayerLife(int p);
int G64SpawnPickup(int kind, float x, float y, float z, int duration);
int G64PuzzleVar(int n);
void G64SetPuzzleVar(int n, int value);
float port_sinf(float x);
float port_cosf(float x);
void G64PlacePlayer(int p, float x, float y, float z);
int G64PlayerInLevel(int p);
int G64FramesRun(void);
int G64Level(void);
void port_log(const char *fmt, ...);
void port_dma(void *dst, unsigned int devAddr, unsigned int size);
/* For game modes (weemitt's g64players.c and g64mods.c). */
int G64KillPlayer(int p);
int G64PlayerDying(int p);
int G64RespawnPlace(int p, float *x, float *y, float *z);
int G64PlayerToStart(int p);
int G64FindExit(int type, float *x, float *y, float *z);
void G64SetExitLock(int on);
void G64SetSurface(int kind, float y);
void G64SetClone(int k, int player, int delay);
void G64RemoveClone(int k);
int G64ClonePosition(int k, float *x, float *y, float *z);
int G64GaribTotal(void);
int G64GaribState(int k, float *x, float *y, float *z);
int G64TintGarib(int k, unsigned int rgb);

/* A player's number from a script: 0 to 15. */
static int player_arg(lua_State *L, int i) {
    lua_Integer p = luaL_checkinteger(L, i);
    luaL_argcheck(L, p >= 0 && p < 16, i, "a player's number is 0 to 15");
    return (int)p;
}

/* A coordinate from a script: a finite number the level can hold. */
static float coord_arg(lua_State *L, int i) {
    lua_Number v = luaL_checknumber(L, i);
    luaL_argcheck(L, v >= -100000.0 && v <= 100000.0, i, "a coordinate is from -100000 to 100000");
    return (float)v;
}

static int api_frame(lua_State *L) {
    lua_pushinteger(L, G64FramesRun());
    return 1;
}

static int api_level(lua_State *L) {
    lua_pushinteger(L, G64Level());
    return 1;
}

static int api_has_player(lua_State *L) {
    lua_pushboolean(L, G64PlayerInLevel(player_arg(L, 1)));
    return 1;
}

static int api_pos(lua_State *L) {
    float x = 0, y = 0, z = 0;
    if (!G64PlayerPosition(player_arg(L, 1), &x, &y, &z)) {
        return 0;
    }
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    lua_pushnumber(L, z);
    return 3;
}

static int api_ball_pos(lua_State *L) {
    float x = 0, y = 0, z = 0;
    if (!G64BallPosition(player_arg(L, 1), &x, &y, &z)) {
        return 0;
    }
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    lua_pushnumber(L, z);
    return 3;
}

/* A count of a player's: nothing when the player isn't in this level. */
static int count_result(lua_State *L, int p, int v) {
    if (!G64PlayerInLevel(p)) {
        return 0;
    }
    lua_pushinteger(L, v);
    return 1;
}

static int api_ball_type(lua_State *L) {
    int p = player_arg(L, 1);
    return count_result(L, p, G64PlayerBallType(p));
}

static int api_garibs(lua_State *L) {
    int p = player_arg(L, 1);
    return count_result(L, p, G64PlayerGaribs(p));
}

static int api_level_garibs(lua_State *L) {
    lua_pushinteger(L, G64LevelGaribs());
    return 1;
}

static int api_health(lua_State *L) {
    int p = player_arg(L, 1);
    return count_result(L, p, G64PlayerHealth(p));
}

static int api_lives(lua_State *L) {
    int p = player_arg(L, 1);
    return count_result(L, p, G64PlayerLives(p));
}

/* game.hurt(p): one point of harm to the player's glove, by the game's own rules. A glove at its last point dies,
   and on_death follows at the next frame. */
static int api_hurt(lua_State *L) {
    int p = player_arg(L, 1);
    if (G64PlayerInLevel(p)) {
        G64HurtPlayer(p);
    }
    return 0;
}

/* game.set_health(p, n): the player's health, 1 to 3. */
static int api_set_health(lua_State *L) {
    int p = player_arg(L, 1);
    lua_Integer n = luaL_checkinteger(L, 2);
    luaL_argcheck(L, n >= 1 && n <= 3, 2, "health is 1 to 3");
    if (G64PlayerInLevel(p)) {
        G64SetPlayerHealth(p, (int)n);
    }
    return 0;
}

/* game.add_life(p): one more life for the player, as an extra life gives it. A player keeps at most 99. */
static int api_add_life(lua_State *L) {
    int p = player_arg(L, 1);
    if (G64PlayerInLevel(p)) {
        G64GivePlayerLife(p);
    }
    return 0;
}

/* game.spawn_pickup(kind, x, y, z [, frames]): one of the game's pick-ups at a place. Gives true when it's there:
   false for a kind the level's banks lack, and when the level holds 128 pick-ups. */
static int api_spawn_pickup(lua_State *L) {
    lua_Integer kind = luaL_checkinteger(L, 1);
    float x = coord_arg(L, 2), y = coord_arg(L, 3), z = coord_arg(L, 4);
    lua_Integer frames = luaL_optinteger(L, 5, 600);
    luaL_argcheck(L, kind >= 0 && kind <= 14, 1, "a pick-up's kind is 0 to 14");
    luaL_argcheck(L, frames >= 0 && frames <= 30000, 5, "a pick-up lasts 0 to 30000 frames");
    lua_pushboolean(L, G64SpawnPickup((int)kind, x, y, z, (int)frames));
    return 1;
}

/* game.show(p, text): a line of text on player p's screen for three seconds. game.show(p, text, frames): for that
   many frames, 1 to 1200. An empty text takes the line away. The text is cut to 60 characters, and a character
   that is not plain printable ASCII becomes a question mark. */
static int api_show(lua_State *L) {
    int p = player_arg(L, 1);
    size_t n = 0, i;
    const char *s = luaL_checklstring(L, 2, &n);
    lua_Integer frames = luaL_optinteger(L, 3, 60);
    luaL_argcheck(L, frames >= 1 && frames <= SHOW_FRAMES_MAX, 3, "a text shows for 1 to 1200 frames");
    for (i = 0; i < n && i < SHOW_TEXT; i++) {
        luaShown[p][i] = s[i] >= 32 && s[i] < 127 ? s[i] : '?';
    }
    luaShown[p][i] = 0;
    luaShownUntil[p] = G64FramesRun() + (int)frames;
    return 0;
}

/* A number of one of the level's puzzle variables from a script: 0 to 99. */
static int var_arg(lua_State *L, int i) {
    lua_Integer n = luaL_checkinteger(L, i);
    luaL_argcheck(L, n >= 0 && n < 100, i, "a puzzle variable's number is 0 to 99");
    return (int)n;
}

/* game.var(n): the level's puzzle variable number n. */
static int api_var(lua_State *L) {
    lua_pushinteger(L, G64PuzzleVar(var_arg(L, 1)));
    return 1;
}

/* game.set_var(n, v): sets it. The level's puzzles see the new value in this frame's step. */
static int api_set_var(lua_State *L) {
    int n = var_arg(L, 1);
    lua_Integer v = luaL_checkinteger(L, 2);
    luaL_argcheck(L, v >= -1000000 && v <= 1000000, 2, "a puzzle variable is from -1000000 to 1000000");
    G64SetPuzzleVar(n, (int)v);
    return 0;
}

/* A key of the session's values from a script: 0 to 15. */
static int key_arg(lua_State *L, int i) {
    lua_Integer k = luaL_checkinteger(L, i);
    luaL_argcheck(L, k >= 0 && k < SESSION_KEYS, i, "a key of the session's values is 0 to 15");
    return (int)k;
}

/* game.session(k): the session's value number k, as this game has it. */
static int api_session(lua_State *L) {
    lua_pushinteger(L, (lua_Integer)(int)luaSession[key_arg(L, 1)]);
    return 1;
}

/* game.add_session(k, n): asks for n to be added to the session's value number k. The value changes a few frames
   later, in every level of the session, and on_session tells of it. Returns false when the frame's 8 requests are
   used up, and in the script's first run, before the game's first frame. */
static int api_add_session(lua_State *L) {
    int k = key_arg(L, 1);
    lua_Integer n = luaL_checkinteger(L, 2);
    luaL_argcheck(L, n >= -2147483647 && n <= 2147483647, 2, "an amount is within 31 bits");
    if (luaRequestCount >= REQUEST_MAX || luaLoading) {
        lua_pushboolean(L, 0);
        return 1;
    }
    luaRequests[luaRequestCount][0] = k;
    luaRequests[luaRequestCount][1] = (int)n;
    luaRequestCount++;
    lua_pushboolean(L, 1);
    return 1;
}

/* For the host of a session: what this game's script asked to add in its last frame, as pairs of key and amount.
   Returns their count, max at most. */
int G64LuaRequests(int out[][2], int max) {
    int i, n = luaState != NULL ? luaRequestCount : 0;
    if (n > max) {
        n = max;
    }
    for (i = 0; i < n; i++) {
        out[i][0] = luaRequests[i][0];
        out[i][1] = luaRequests[i][1];
    }
    return n;
}

/* The values a game starts with. The client sets them before it builds a game, the same on every machine. */
void G64SetScriptSession(const unsigned int *values) {
    memcpy(startSession, values, sizeof startSession);
}

/* For the program that draws the picture: the text the script shows to a player now, or an empty text. */
const char *G64LuaShown(int player) {
    if (luaState == NULL || player < 0 || player > 15 || G64FramesRun() >= luaShownUntil[player]) {
        return "";
    }
    return luaShown[player];
}

/* The next random number: 64 bits (splitmix64). The state starts from the script's text and the level
   (G64LuaLoad). Every machine draws the same numbers from it. The game's own random numbers aren't touched. */
static unsigned long long random_next(void) {
    unsigned long long z = (luaRandom += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

/* game.random(): a number from 0 up to, not including, 1. game.random(n): a whole number from 1 to n.
   game.random(a, b): a whole number from a to b. Both ends are within 31 bits. */
static int api_random(lua_State *L) {
    lua_Integer lo = 1, hi;
    unsigned long long r = random_next();
    if (lua_gettop(L) == 0) {
        /* 53 bits, as many as a number holds exactly. */
        lua_pushnumber(L, (lua_Number)(r >> 11) * (1.0 / 9007199254740992.0));
        return 1;
    }
    if (lua_gettop(L) == 1) {
        hi = luaL_checkinteger(L, 1);
    } else {
        lo = luaL_checkinteger(L, 1);
        hi = luaL_checkinteger(L, 2);
    }
    luaL_argcheck(L, lo >= -2147483647 && hi <= 2147483647 && lo <= hi, 1,
                  "a range goes from a lower to a higher whole number, both within 31 bits");
    lua_pushinteger(L, lo + (lua_Integer)(r % (unsigned long long)(hi - lo + 1)));
    return 1;
}

/* math.sin and math.cos: the game's own, which every machine computes to the same bits. They work in single
   precision, as the game does. */
static float angle_arg(lua_State *L) {
    lua_Number v = luaL_checknumber(L, 1);
    luaL_argcheck(L, v >= -1000000.0 && v <= 1000000.0, 1, "an angle is from -1000000 to 1000000");
    return (float)v;
}

static int api_sin(lua_State *L) {
    lua_pushnumber(L, port_sinf(angle_arg(L)));
    return 1;
}

static int api_cos(lua_State *L) {
    lua_pushnumber(L, port_cosf(angle_arg(L)));
    return 1;
}

static int api_place(lua_State *L) {
    int p = player_arg(L, 1);
    float x = coord_arg(L, 2), y = coord_arg(L, 3), z = coord_arg(L, 4);
    if (G64PlayerInLevel(p)) {
        G64PlacePlayer(p, x, y, z);
    }
    return 0;
}

/* ---- Calls for game modes (docs/scripts.md, "Game modes") */

static int push_place(lua_State *L, int ok, float x, float y, float z) {
    if (!ok) {
        return 0;
    }
    lua_pushnumber(L, x);
    lua_pushnumber(L, y);
    lua_pushnumber(L, z);
    return 3;
}

/* game.kill(p): the player's glove dies now, by the game's own death. Gives true when it died: false for a glove
   that is dying or coming back already, or that the game holds out of play (edit mode, a cameo, a tip). */
static int api_kill(lua_State *L) {
    int p = player_arg(L, 1);
    lua_pushboolean(L, G64PlayerInLevel(p) && G64KillPlayer(p));
    return 1;
}

/* game.dying(p): true while the player's glove dies or comes back at its checkpoint. */
static int api_dying(lua_State *L) {
    int p = player_arg(L, 1);
    if (!G64PlayerInLevel(p)) {
        return 0;
    }
    lua_pushboolean(L, G64PlayerDying(p));
    return 1;
}

/* game.checkpoint(p): where the player's glove comes back after a death. */
static int api_checkpoint(lua_State *L) {
    int p = player_arg(L, 1);
    float x = 0, y = 0, z = 0;
    int ok = G64PlayerInLevel(p) && G64RespawnPlace(p, &x, &y, &z);
    return push_place(L, ok, x, y, z);
}

/* game.to_start(p): the player starts the level again: back to its first checkpoint, with the later ones new again. */
static int api_to_start(lua_State *L) {
    int p = player_arg(L, 1);
    lua_pushboolean(L, G64PlayerInLevel(p) && G64PlayerToStart(p));
    return 1;
}

/* game.exit_pos(): where the level's exit is, the one that finishes the level. Nothing for a level without one. */
static int api_exit_pos(lua_State *L) {
    float x = 0, y = 0, z = 0;
    int ok = G64FindExit(1, &x, &y, &z);
    return push_place(L, ok, x, y, z);
}

/* game.lock_exit(on): while on, the level's exits take no player. */
static int api_lock_exit(lua_State *L) {
    luaL_checkany(L, 1);
    G64SetExitLock(lua_toboolean(L, 1));
    return 0;
}

/* game.set_surface(kind, y): a flat surface over the whole level at height y: "water", "lava", or "none". */
static int api_set_surface(lua_State *L) {
    static const char *const kinds[] = {"none", "water", "lava", NULL};
    int kind = luaL_checkoption(L, 1, NULL, kinds);
    float y = kind ? coord_arg(L, 2) : 0.0f;
    G64SetSurface(kind, y);
    return 0;
}

/* A clone's number from a script: 0 to 63. */
static int clone_arg(lua_State *L, int i) {
    lua_Integer k = luaL_checkinteger(L, i);
    luaL_argcheck(L, k >= 0 && k < 64, i, "a clone's number is 0 to 63");
    return (int)k;
}

/* game.clone(k, p, frames): clone k follows player p's path from now on, that many frames behind, 1 to 599: it shows
   once p has gone on for that long. game.clone(k) takes the clone away. */
static int api_clone(lua_State *L) {
    int k = clone_arg(L, 1);
    int p;
    lua_Integer d;
    if (lua_isnoneornil(L, 2)) {
        G64RemoveClone(k);
        return 0;
    }
    p = player_arg(L, 2);
    d = luaL_checkinteger(L, 3);
    luaL_argcheck(L, d >= 1 && d < 600, 3, "a clone is 1 to 599 frames late");
    G64SetClone(k, p, (int)d);
    return 0;
}

/* game.clone_pos(k): where clone k is, while it shows. */
static int api_clone_pos(lua_State *L) {
    int k = clone_arg(L, 1);
    float x = 0, y = 0, z = 0;
    int ok = G64ClonePosition(k, &x, &y, &z);
    return push_place(L, ok, x, y, z);
}

/* game.garib_count(): the level's ordinary garibs, the taken ones too. */
static int api_garib_count(lua_State *L) {
    lua_pushinteger(L, G64GaribTotal());
    return 1;
}

/* A garib's number from a script: 0 to 9999. A number with no garib gives nothing. */
static int garib_arg(lua_State *L, int i) {
    lua_Integer k = luaL_checkinteger(L, i);
    luaL_argcheck(L, k >= 0 && k < 10000, i, "a garib's number is 0 to 9999");
    return (int)k;
}

/* game.garib(k): garib k's place and whether it can be taken now: x, y, z, true or false. */
static int api_garib(lua_State *L) {
    float x = 0, y = 0, z = 0;
    int state = G64GaribState(garib_arg(L, 1), &x, &y, &z);
    if (state < 0) {
        return 0;
    }
    push_place(L, 1, x, y, z);
    lua_pushboolean(L, state);
    return 4;
}

/* game.tint_garib(k, color): garib k's color as 0xRRGGBB. 0xFFFFFF is its own. */
static int api_tint_garib(lua_State *L) {
    int k = garib_arg(L, 1);
    lua_Integer c = luaL_checkinteger(L, 2);
    luaL_argcheck(L, c >= 0 && c <= 0xFFFFFF, 2, "a color is 0 to 0xFFFFFF");
    lua_pushboolean(L, G64TintGarib(k, (unsigned int)c));
    return 1;
}

static int api_log(lua_State *L);

static const luaL_Reg api[] = {{"frame", api_frame},         {"level", api_level},   {"has_player", api_has_player},
                               {"pos", api_pos},             {"place", api_place},   {"log", api_log},
                               {"ball_pos", api_ball_pos},   {"ball_type", api_ball_type},
                               {"garibs", api_garibs},       {"health", api_health}, {"lives", api_lives},
                               {"level_garibs", api_level_garibs},
                               {"random", api_random},       {"hurt", api_hurt},
                               {"set_health", api_set_health}, {"show", api_show},
                               {"add_life", api_add_life},   {"spawn_pickup", api_spawn_pickup},
                               {"session", api_session},     {"add_session", api_add_session},
                               {"var", api_var},             {"set_var", api_set_var},
                               {"kill", api_kill},           {"dying", api_dying},
                               {"checkpoint", api_checkpoint}, {"to_start", api_to_start},
                               {"exit_pos", api_exit_pos},   {"lock_exit", api_lock_exit},
                               {"set_surface", api_set_surface},
                               {"clone", api_clone},         {"clone_pos", api_clone_pos},
                               {"garib_count", api_garib_count}, {"garib", api_garib},
                               {"tint_garib", api_tint_garib},
                               {NULL, NULL}};

/* ---- The sandbox */

/* What a script must not reach: files, other code, the collector's controls, and anything whose result depends on
   the machine (the C library's transcendental functions, random numbers, the text of an address). */
static void remove_field(lua_State *L, const char *table, const char *name) {
    if (table != NULL) {
        lua_getglobal(L, table);
    } else {
        lua_pushglobaltable(L);
    }
    lua_pushnil(L);
    lua_setfield(L, -2, name);
    lua_pop(L, 1);
}

static void count_hook(lua_State *L, lua_Debug *ar);

/* The work is used up. From here the hook runs at every step of Lua and raises an error each time, and nothing
   new is allocated. A script that catches the error with pcall gets it again at its next step, so the call ends. */
static void spent(void) {
    luaBudget = 0;
    if (luaState != NULL) {
        lua_sethook(luaState, count_hook, LUA_MASKCOUNT | LUA_MASKCALL, 1);
    }
}

static void count_hook(lua_State *L, lua_Debug *ar) {
    /* A call costs CALL_COST units, whether the function is Lua or C. Some calls do much more than one step of Lua:
       a pcall whose function fails builds an error text each time. */
    int cost = ar->event == LUA_HOOKCOUNT ? HOOK_EVERY : CALL_COST;
    if (luaBudget > cost) {
        luaBudget -= cost;
        return;
    }
    spent();
    luaL_error(L, "the script ran too long");
}

/* Work that a function of this file does outside Lua's steps. */
static void spend(lua_State *L, unsigned long long cost) {
    if (luaBudget <= 0 || cost >= (unsigned long long)luaBudget) {
        spent();
        luaL_error(L, "the script ran too long");
    }
    luaBudget -= (long long)cost;
}

/* How many times a script of this game has stopped, and the log's line of the last stop. The online program shows
   that line to the player (G64LuaStops). A new game starts with none. Nothing in the game reads them. */
static unsigned int luaStops;
static char luaStopLine[200];

unsigned int G64LuaStops(void) {
    return luaStops;
}

const char *G64LuaStopLine(void) {
    return luaStopLine;
}

/* A text for the log from a script: its printable characters, cut to one line. */
static void log_text(const char *what, const char *s, size_t n) {
    char line[200];
    size_t i;
    for (i = 0; i < n && i + 1 < sizeof line; i++) {
        line[i] = s[i] >= 32 && s[i] < 127 ? s[i] : '?';
    }
    line[i] = 0;
    port_log("script: %s%s", what, line);
    snprintf(luaStopLine, sizeof luaStopLine, "script: %s%s", what, line);
}

/* A line for the program's log. It's for the eyes only: nothing in the game reads it. */
static int api_log(lua_State *L) {
    size_t n = 0;
    const char *s = luaL_checklstring(L, 1, &n);
    log_text("", s, n);
    return 0;
}

/* Calls the wrapped function of Lua's library (this function's first upvalue) with the arguments on the stack. */
static int call_wrapped(lua_State *L) {
    lua_pushvalue(L, lua_upvalueindex(1));
    lua_insert(L, 1);
    lua_call(L, lua_gettop(L) - 1, LUA_MULTRET);
    return lua_gettop(L);
}

/* string.format without the conversions whose text differs between machines: %p gives an address, %a and %q
   write a number in a form that the Windows and Linux C libraries spell differently, and %s of a table or a
   function gives its address. */
static int safe_format(lua_State *L) {
    size_t n = 0, i;
    const char *f = luaL_checklstring(L, 1, &n);
    int arg = 1;
    for (i = 0; i < n; i++) {
        if (f[i] != '%') {
            continue;
        }
        i++;
        if (i < n && f[i] == '%') {
            continue;
        }
        while (i < n && f[i] != 0 && strchr("-+ #0123456789.", f[i]) != NULL) {
            i++;
        }
        if (i >= n) {
            break;
        }
        arg++;
        if (f[i] == 'p' || f[i] == 'a' || f[i] == 'A' || f[i] == 'q') {
            return luaL_error(L, "string.format has no %%%c here", f[i]);
        }
        if (f[i] == 's' && lua_type(L, arg) != LUA_TSTRING && lua_type(L, arg) != LUA_TNUMBER) {
            return luaL_argerror(L, arg, "%s takes a text or a number");
        }
    }
    return call_wrapped(L);
}

/* string.find for plain text only. Lua's patterns can take a time that grows without limit in one call, which the
   count of steps doesn't see. The search counts as work. */
static int safe_find(lua_State *L) {
    size_t ls = 0, lp = 0;
    lua_Integer init = luaL_optinteger(L, 3, 1);
    luaL_checklstring(L, 1, &ls);
    luaL_checklstring(L, 2, &lp);
    spend(L, (unsigned long long)ls * (1 + lp / 64));
    lua_settop(L, 2);
    lua_pushinteger(L, init);
    lua_pushboolean(L, 1);
    return call_wrapped(L);
}

/* string.rep. Lua's own loops once for each copy even when the text and the separator are both empty. */
static int safe_rep(lua_State *L) {
    size_t l = 0, lsep = 0;
    luaL_checklstring(L, 1, &l);
    luaL_checkinteger(L, 2);
    luaL_optlstring(L, 3, "", &lsep);
    if (l + lsep == 0) {
        lua_pushliteral(L, "");
        return 1;
    }
    return call_wrapped(L);
}

/* The table library for plain tables only. With a metatable, a table can claim any length and answer every read
   from a C function, and Lua's own then loops that many times in one call, which the count of steps doesn't see. */
static int safe_table(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    if (lua_getmetatable(L, 1)) {
        return luaL_argerror(L, 1, "a table with a metatable can't be used here");
    }
    return call_wrapped(L);
}

/* setmetatable without __gc. Lua runs such a function when it frees the object, with the count of steps off. */
static int safe_setmetatable(lua_State *L) {
    if (lua_type(L, 2) == LUA_TTABLE) {
        lua_pushliteral(L, "__gc");
        if (lua_rawget(L, 2) != LUA_TNIL) {
            return luaL_argerror(L, 2, "a metatable can't have __gc");
        }
        lua_pop(L, 1);
    }
    return call_wrapped(L);
}

/* Puts a function of this file around table.name (the global table when table is NULL). */
static void wrap_field(lua_State *L, const char *table, const char *name, lua_CFunction with) {
    if (table != NULL) {
        lua_getglobal(L, table);
    } else {
        lua_pushglobaltable(L);
    }
    lua_getfield(L, -1, name);
    lua_pushcclosure(L, with, 1);
    lua_setfield(L, -2, name);
    lua_pop(L, 1);
}

/* The part of the script that runs now, for the log. */
static const char *luaWhat;

/* Calls the function on the stack with no arguments, with the given work to spend. An error ends the scripts for
   this game: on every machine at the same point, since they all run the same script on the same game. So does a
   call that used up its work, also when the script caught that error itself. */
static int call_script(lua_State *L, const char *what, long long budget) {
    int failed;
    luaBudget = budget;
    luaWhat = what;
    failed = lua_pcall(L, 0, 0, 0) != LUA_OK;
    if (luaBudget <= 0) {
        port_log("script: %s failed: the script ran too long", luaWhat);
        snprintf(luaStopLine, sizeof luaStopLine, "script: %s failed: the script ran too long", luaWhat);
    } else if (failed) {
        size_t n = 0;
        const char *why = lua_tolstring(L, -1, &n);
        char head[64];
        snprintf(head, sizeof head, "%s failed: ", luaWhat);
        if (why == NULL) {
            why = "(no message)";
            n = strlen(why);
        }
        log_text(head, why, n);
    } else {
        return 0;
    }
    luaStops++;
    G64LuaReset();
    return -1;
}

/* The script's source for load_script. */
static const char *loadSource;
static unsigned int loadSize;

/* Builds the sandbox, then compiles and runs the script's text. It runs under call_script: an error anywhere in
   it, a memory error too, ends there. */
static int load_script(lua_State *L) {
    static const char *const base_out[] = {"collectgarbage", "dofile", "load",  "loadfile",
                                           "print",          "tostring", "warn", NULL};
    static const char *const math_out[] = {"random", "randomseed", "sin",  "cos", "tan", "asin",
                                           "acos",   "atan",       "exp",  "log", NULL};
    /* dump gives compiled code. pack, unpack and packsize depend on the sizes of the machine's C types. match,
       gmatch and gsub take patterns (safe_find). */
    static const char *const string_out[] = {"dump", "pack", "unpack", "packsize", "match", "gmatch", "gsub", NULL};
    int i;
    luaL_requiref(L, "_G", luaopen_base, 1);
    luaL_requiref(L, "table", luaopen_table, 1);
    luaL_requiref(L, "string", luaopen_string, 1);
    luaL_requiref(L, "math", luaopen_math, 1);
    lua_pop(L, 4);
    for (i = 0; base_out[i] != NULL; i++) {
        remove_field(L, NULL, base_out[i]);
    }
    for (i = 0; math_out[i] != NULL; i++) {
        remove_field(L, "math", math_out[i]);
    }
    for (i = 0; string_out[i] != NULL; i++) {
        remove_field(L, "string", string_out[i]);
    }
    /* table.move walks a range of any size in one call. */
    remove_field(L, "table", "move");
    wrap_field(L, "string", "format", safe_format);
    wrap_field(L, "string", "find", safe_find);
    wrap_field(L, "string", "rep", safe_rep);
    {
        static const char *const plain[] = {"insert", "remove", "sort", "concat", "unpack", NULL};
        for (i = 0; plain[i] != NULL; i++) {
            wrap_field(L, "table", plain[i], safe_table);
        }
    }
    wrap_field(L, NULL, "setmetatable", safe_setmetatable);
    luaL_newlib(L, api);
    lua_setglobal(L, "game");
    lua_getglobal(L, "math");
    lua_pushcfunction(L, api_sin);
    lua_setfield(L, -2, "sin");
    lua_pushcfunction(L, api_cos);
    lua_setfield(L, -2, "cos");
    lua_pop(L, 1);
    /* Source only: a script's compiled form is never taken. */
    if (luaL_loadbufferx(L, loadSource, loadSize, "script", "t") != LUA_OK) {
        return lua_error(L);
    }
    lua_call(L, 0, 0);
    return 0;
}

/* Loads and runs a script's source. Returns 0, or -1 when it doesn't load or its first run fails. */
int G64LuaLoad(const char *source, unsigned int size) {
    lua_State *L;
    unsigned int i;
    int r;
    luaBudget = LOAD_BUDGET;
    L = G64LuaNewState();
    if (L == NULL) {
        G64LuaReset();
        return -1;
    }
    lua_sethook(L, count_hook, LUA_MASKCOUNT | LUA_MASKCALL, HOOK_EVERY);
    /* The random numbers start from the script's text and the level. */
    luaRandom = 14695981039346656037ull;
    for (i = 0; i < size; i++) {
        luaRandom = (luaRandom ^ (unsigned char)source[i]) * 1099511628211ull;
    }
    luaRandom ^= (unsigned long long)(unsigned int)G64Level() << 32;
    loadSource = source;
    loadSize = size;
    lua_pushcfunction(L, load_script);
    luaLoading = 1;
    r = call_script(L, "the script's start", LOAD_BUDGET);
    luaLoading = 0;
    loadSource = NULL;
    loadSize = 0;
    return r;
}

/* Calls the script's global function of that name with a player's number, if the script has it. The name is
   looked up without metamethods. */
static void call_event(lua_State *L, const char *name, int p) {
    lua_pushglobaltable(L);
    lua_pushstring(L, name);
    if (lua_rawget(L, -2) == LUA_TFUNCTION) {
        luaWhat = name;
        if (p >= 0) {
            lua_pushinteger(L, p);
        }
        lua_call(L, p >= 0 ? 1 : 0, 0);
    }
    lua_settop(L, 0);
}

/* The script's functions for the events of the game's step, by kind (G64LuaEvent). Kind 0 is unused. Kind 3 is a
   session event, and carries a key in the place of a player. */
static const char *const eventName[] = {NULL, "on_garib", "on_death", "on_session", "on_checkpoint", "on_pickup"};
#define EVENT_KINDS ((int)(sizeof eventName / sizeof eventName[0]))

/* From the game, inside its step: something happened to a player. The script must not run here, since one
   player's state is in the game's variables at this point. The event waits for the next frame. */
void G64LuaEvent(int kind, int player) {
    if (luaState == NULL || kind < 1 || kind >= EVENT_KINDS || player < 0 || player > 15 ||
        luaEventCount >= EVENT_MAX) {
        return;
    }
    luaEvents[luaEventCount][0] = (unsigned char)kind;
    luaEvents[luaEventCount][1] = (unsigned char)player;
    luaEventCount++;
}

/* A session event, before a frame's step: the session's value number key is now value. The script hears of it in
   this frame, through on_session with the key. */
void G64LuaSetSession(int key, unsigned int value) {
    if (key < 0 || key >= SESSION_KEYS || luaState == NULL) {
        return;
    }
    luaSession[key] = value;
    G64LuaEvent(3, key);
}

/* One frame of the script: on_leave for each player who is gone since the last frame, on_join for each who is
   new, the events of the last step in their order, then on_frame. All of it runs under one call_script, and so
   within one frame's work. */
static int frame_call(lua_State *L) {
    unsigned int now = 0;
    int p;
    for (p = 0; p < 16; p++) {
        if (G64PlayerInLevel(p)) {
            now |= 1u << p;
        }
    }
    for (p = 0; p < 16; p++) {
        if ((luaSeen & ~now) & (1u << p)) {
            luaSeen &= ~(1u << p);
            call_event(L, "on_leave", p);
        }
    }
    for (p = 0; p < 16; p++) {
        if ((now & ~luaSeen) & (1u << p)) {
            luaSeen |= 1u << p;
            call_event(L, "on_join", p);
        }
    }
    /* The list is emptied first: the events are the last step's, whatever the script does with them. */
    {
        unsigned char events[EVENT_MAX][2];
        unsigned int n = luaEventCount, i;
        memcpy(events, luaEvents, sizeof events);
        luaEventCount = 0;
        for (i = 0; i < n; i++) {
            call_event(L, eventName[events[i][0]], events[i][1]);
        }
    }
    call_event(L, "on_frame", -1);
    return 0;
}

/* Once a frame, before the game's own step. */
void G64LuaFrame(void) {
    lua_State *L = luaState;
    if (L == NULL) {
        return;
    }
    /* The last frame's requests have been read by now (the host reads them after each confirmed frame). */
    luaRequestCount = 0;
    lua_pushcfunction(L, frame_call);
    call_script(L, "on_frame", CALL_BUDGET);
}

/* For tests: the number in the script's global variable of that name, or -1 when there's none. It walks the
   global table and compares the names, which asks Lua for no memory: the script's state and its counts stay as
   they are. */
double G64LuaGlobal(const char *name) {
    lua_State *L = luaState;
    double v = -1;
    if (L == NULL || !lua_checkstack(L, 4)) {
        return v;
    }
    lua_pushglobaltable(L);
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        if (lua_type(L, -2) == LUA_TSTRING && lua_type(L, -1) == LUA_TNUMBER &&
            strcmp(lua_tostring(L, -2), name) == 0) {
            v = lua_tonumber(L, -1);
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return v;
}

/* ---- A level pack's script */

/* Where the pack's script is in the ROM buffer, after the ROM's own bytes, and its size (0: none). The client sets
   them the same on every machine (G64SetPackScript). */
static unsigned int packScriptRom, packScriptSize;

void G64SetPackScript(unsigned int rom, unsigned int size) {
    packScriptRom = size ? rom : 0;
    packScriptSize = size;
}

/* At the start of a game: the pack's script, if the pack has one. */
void G64LuaStart(void) {
    char *source;
    G64LuaReset();
    if (packScriptSize == 0 || packScriptSize > (256u << 10)) {
        return;
    }
    source = malloc(packScriptSize);
    if (source == NULL) {
        return;
    }
    port_dma(source, packScriptRom, packScriptSize);
    G64LuaLoad(source, packScriptSize);
    free(source);
}
