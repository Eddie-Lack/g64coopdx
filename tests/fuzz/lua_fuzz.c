/* Fuzz target for the scripts' sandbox: the input is a script's text. The script loads and runs for a few frames.
   It must end within the limit on work, whatever it does, and must not reach memory outside the scripts' block. */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

int G64LuaLoad(const char *source, unsigned int size);
void G64LuaFrame(void);
void G64LuaReset(void);
void G64LuaEvent(int kind, int player);

/* The game's side of the scripts' calls: one player at a place that the script can move. */
static int frames;
static float place[3];

int G64PlayerPosition(int p, float *x, float *y, float *z) {
    if (p != 0) {
        return 0;
    }
    *x = place[0];
    *y = place[1];
    *z = place[2];
    return 1;
}

void G64PlacePlayer(int p, float x, float y, float z) {
    if (p == 0) {
        place[0] = x;
        place[1] = y;
        place[2] = z;
    }
}

int G64PlayerInLevel(int p) {
    return p == 0 || (p == 1 && frames == 1);
}

int G64BallPosition(int p, float *x, float *y, float *z) {
    if (p != 0) {
        return 0;
    }
    *x = place[0] + 1;
    *y = place[1] + 2;
    *z = place[2] + 3;
    return 1;
}

int G64PlayerBallType(int p) {
    return p == 0 ? 2 : -1;
}

int G64PlayerGaribs(int p) {
    return p == 0 ? frames / 10 : -1;
}

int G64LevelGaribs(void) {
    return 11;
}

/* The level's puzzle variables, as the stand-in game keeps them. */
static int puzzleVars[100];

int G64PuzzleVar(int n) {
    return n >= 0 && n < 100 ? puzzleVars[n] : -1;
}

void G64SetPuzzleVar(int n, int value) {
    if (n >= 0 && n < 100) {
        puzzleVars[n] = value;
    }
}

/* A hurt takes a point of the stand-in player's health; the health call sets it. */
static int health = 3;

void G64HurtPlayer(int p) {
    if (p == 0 && health > 0) {
        health--;
    }
}

void G64SetPlayerHealth(int p, int n) {
    if (p == 0) {
        health = n;
    }
}
/* The game's lives and pick-ups: the stand-in counts the calls. */
static int livesGiven, pickupsMade;
void G64GivePlayerLife(int p) {
    if (p == 0) {
        livesGiven++;
    }
}
int G64SpawnPickup(int kind, float x, float y, float z, int duration) {
    (void)x, (void)y, (void)z, (void)duration;
    if (kind == 7 || kind == 9) {
        return 0;
    }
    pickupsMade++;
    return 1;
}

/* The game modes' calls (weemitt's g64mods.c): the stand-in keeps what they set. Player 0's glove dies when it's
   killed and stays dying; its checkpoint is at (5, 6, 7). The level has four garibs, and the third is taken. */
static int dying, killed, toStart, exitLock, surfaceKind = -1, cloneAt[64][2];
static float surfaceY;
static unsigned garibTint[4] = {0xFFFFFF, 0xFFFFFF, 0xFFFFFF, 0xFFFFFF};
int G64KillPlayer(int p) {
    if (p != 0 || dying) {
        return 0;
    }
    dying = 1;
    killed++;
    return 1;
}
int G64PlayerDying(int p) {
    return p == 0 && dying;
}
int G64RespawnPlace(int p, float *x, float *y, float *z) {
    if (p != 0) {
        return 0;
    }
    *x = 5;
    *y = 6;
    *z = 7;
    return 1;
}
int G64PlayerToStart(int p) {
    if (p != 0 || dying) {
        return 0;
    }
    toStart++;
    return 1;
}
int G64FindExit(int type, float *x, float *y, float *z) {
    if (type != 1) {
        return 0;
    }
    *x = 100;
    *y = 200;
    *z = 300;
    return 1;
}
void G64SetExitLock(int on) {
    exitLock = on;
}
void G64SetSurface(int kind, float y) {
    surfaceKind = kind;
    surfaceY = y;
}
void G64SetClone(int k, int p, int delay) {
    cloneAt[k][0] = p + 1;
    cloneAt[k][1] = delay;
}
void G64RemoveClone(int k) {
    cloneAt[k][0] = 0;
}
int G64ClonePosition(int k, float *x, float *y, float *z) {
    if (k < 0 || k >= 64 || cloneAt[k][0] == 0) {
        return 0;
    }
    *x = (float)cloneAt[k][1];
    *y = 0;
    *z = (float)k;
    return 1;
}
int G64GaribTotal(void) {
    return 4;
}
int G64GaribState(int k, float *x, float *y, float *z) {
    if (k < 0 || k >= 4) {
        return -1;
    }
    *x = (float)k * 10;
    *y = 1;
    *z = 2;
    return k != 2;
}
int G64TintGarib(int k, unsigned rgb) {
    if (k < 0 || k >= 4) {
        return 0;
    }
    garibTint[k] = rgb;
    return 1;
}

int G64PlayerHealth(int p) {
    return p == 0 ? health : -100;
}

int G64PlayerLives(int p) {
    return p == 0 ? 5 : -100;
}

/* The game's sine and cosine take their constants from the ROM. These stand in for them here; the test with the
   real game compares the real ones between Linux and Windows (tests/rom/instances.c). */
float port_sinf(float x) {
    return x * 0.5f;
}

float port_cosf(float x) {
    return 1.0f - x * 0.25f;
}

int G64FramesRun(void) {
    return frames;
}

int G64Level(void) {
    return 7;
}

void port_log(const char *fmt, ...) {
    (void)fmt;
}

void port_dma(void *dst, unsigned int devAddr, unsigned int size) {
    (void)devAddr;
    memset(dst, 0, size);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    place[0] = place[1] = place[2] = 0;
    frames = 0;
    if (size == 0 || memchr(data, 0, size) != NULL) {
        return 0;
    }
    G64LuaLoad((const char *)data, (unsigned int)size);
    for (frames = 0; frames < 3; frames++) {
        G64LuaFrame();
        G64LuaEvent(1 + frames % 2, frames % 2);
    }
    G64LuaReset();
    return 0;
}
