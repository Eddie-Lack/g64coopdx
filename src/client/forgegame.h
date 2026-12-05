/* The Forge's side of the game (weemitt/src/game/g64forge.h), for the programs here, which don't use the game's
 * types. */
#ifndef G64_FORGEGAME_H
#define G64_FORGEGAME_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define G64_FORGE_PLATFORM 0
#define G64_FORGE_ENEMY 1
#define G64_FORGE_GARIB 2
#define G64_FORGE_PICKUP 3
#define G64_FORGE_MOVABLE 1
#define G64_FORGE_TURNABLE 2
#define G64_FORGE_PATH 4
#define G64_FORGE_STATIC 8
#define G64_FORGE_DELETABLE 16
#define G64_FORGE_EXIT 32
#define G64_FORGE_SLOTS 2048
#define G64_FORGE_LOCKED 1
#define G64_FORGE_DELETED 2
#define G64_FORGE_ADDED 4
#define G64_FORGE_EDITED 8
#define G64_FORGE_WHAT(kind, index) ((uint16_t)(((kind) << 12) | (index)))
#define G64_FORGE_NO_WHAT 0xFFF
#define G64_FORGE_TOKENS_MAX 96
#define G64_FORGE_PARK_LIFT 1000000.0f
#define G64_FORGE_CHOICE_LEVEL 0x80

typedef struct {
    uint16_t ref;
    uint8_t kind;
    uint8_t flags;
    int32_t type;
    float anchor[3];
    float draw[3];
    float radius;
    float qy, qw;
    float yaw;
    char name[20];
    uint32_t fileAt;
    uint16_t what;
    uint8_t state;
    uint8_t tagged;
    float startYaw;
} G64ForgeObject;

typedef struct {
    uint16_t what;
    uint8_t fits;
    uint8_t size; /* a platform's size class in the low 2 bits, and G64_FORGE_CHOICE_LEVEL */
    char name[20];
} G64ForgeChoice;

int G64ForgeParked(int player);
int G64ForgeCanPark(int player);
int G64ForgeMove(int player, uint16_t ref, float x, float y, float z);
int G64ForgeTurn(int player, uint16_t ref, float qy, float qw, float yaw);
int G64ForgeObjects(G64ForgeObject *out, int max);
int G64ForgeFind(uint16_t ref, G64ForgeObject *out);
int G64ForgeAll(G64ForgeObject *out, int max);
int G64ForgeLock(int player, uint16_t ref, int on);
int G64ForgeDelete(int player, uint16_t ref);
int G64ForgeRestore(int player, uint16_t ref);
int G64ForgeAdd(int player, uint16_t what, float x, float y, float z);
int G64ForgeCanAdd(uint16_t what);
int G64ForgePalette(int kind, G64ForgeChoice *out, int max);
int G64ForgeTokens(uint16_t what, const float pos[3], float yaw, uint8_t *out, int max);
unsigned int G64ForgeHash(void);
int G64ForgeGround(const float from[3], const float to[3], float lift, float out[3]);
int G64ForgeSaveFits(void);
int G64Level(void);

#ifdef __cplusplus
}
#endif

#endif
