PORT_C_BEGIN
#include "common.h"
#include "ident.h"
#include "actor.h"
#include "platform.h"
#include "cameo.h"
#include "jalloc.h"
#include "collect.h"
#include "debug.h"
#include "texture.h"
#include "maths.h"
#include "spike.h"
#include "vent.h"
#include "blur.h"
#include "buzzer.h"
#include "save.h"
#include "game.h"
#include "hand.h"
#include "camera.h"
#include "puzzle.h"
#include "tip.h"
#include "wind.h"
#include "water.h"
#include "light.h"
#include "ball.h"
#include "overlay.h"
#include "banks.h"
#include "debris.h"
#include "sound.h"
#include "parse.h"
#include "anim.h"
#include "collision.h"
#include "enemy.h"
#include "nmeprocess.h"
#include "object.h"
#include "personal.h"
#include "delta.h"

extern char tempName[];
extern Quat zeroQuat;

extern PTR32(Cameo) lastCameo;
extern PTR32(GaribGroup) parseGaribGroup;
extern SpriteAnim garibAnimation[];
extern s32 cheatActivated;
extern s32 numGaribs;
void InitSpriteAnimation(GameSprite *sprite, SpriteAnim *temp, s16 lifespan);
struct Collectable *CreateNewPickup(s32 type, Vec3 *pos, s16 time, s16 duration);
Platform *TagToFirstPlatform(s32 tag);
extern s16 spikeOrPlatformOrVent;
extern PTR32(Vent) lastVent;
extern PTR32(Actor) lastLandscape;
extern s16 ropeTag;
extern s16 numRopeBridges;
void AnimateActor(Actor *actor, s32 animNum, s32 loop, s32 queue, f32 speed);
extern f32 offsetY;
extern PTR32(Buzzer) buzzer;
extern s16 numRestartGates;
extern s16 currentSaveSlot;
extern PTR32(Puzzle) parsePuzzle;
extern f32 gravity;
extern Vec3 handStart;
extern Vec3 ballStart;
extern s32 ballLeftBehind;
extern s32 ballWithHand;
extern Fog originalFog;
extern s16 farPlaneDist;
extern u8 hubBackdropColour[][4];
extern PTR32(CollSphere) cameoExtraSphere;
extern CollSphere cameoCameraSphere;
extern CollSphere cameoCameraTargetSphere;
extern s16 numCamExtraSpheres;
extern PTR32(Texture) tipTexture;
// s16 delays: the call passes them without the u16 zero-extension that sound.c's definition implies.
void AddAmbientSfxAtPoint(s32 num, s32 volume, Vec3 *pos, s16 radius, s16 freq, s16 randFreq, s16 onTime, s16 platTag,
                          s16 tag, f32 range);
void SetupLight(GameLight *light, u8 initR, u8 initG, u8 initB, u8 r, u8 g, u8 b, f32 x, f32 y, f32 speed);
void AddBackgroundLight(GameLight *light);
extern PTR32(PuzzleAction) parseAction;
extern PTR32(PuzzleCond) parseCondition;

INCLUDE_RODATA("asm/nonmatchings/parse", D_80108BC4);

extern s32 ballStatic;
extern PTR32(GaribGroup) NMEGaribGroup;
extern s32 numSmallBubbles;
extern s32 numBubbles;
extern Vec3 ballEnd;
extern s32 numberOfEnemies;
extern char outputMessageBuffer[];
u32 UpdateCRC(char *ptr);
void NMEGetNewInstruction(Enemy *enemy, s32 instructionNum, s32 overrideConditions);
void DestroyAndFreeActor(Actor *actor);
/* g64coopdx: a test's record of the tokens read (g64players.c). */
void G64ParseTrace(s32 offset, s32 token);
/* g64coopdx: marks the level as one that can't be played (g64players.c). The parser's loop stops at its next
   token. */
void G64Unplayable(const char *what);
/* g64coopdx: the Forge's record of what the parser makes (g64forge.c). */
void G64ForgeLevelStart(void);
void G64ForgeParseAt(s32 at);
void G64ForgeParsed(void);
void G64ForgeEnemyMade(s32 index);
/* g64coopdx: 1 when an object's instance is there, has a mesh, and each of its sprites has a texture. The parser
   used what the lookup gave without a test; a level file that names an object the level's banks don't hold made
   it use a null pointer. An object bank can hold objects whose sprite textures are in a texture bank of another
   level. The lookup of such a texture gives NULL (FindTexture, banks.c), and AddActor reads the texture's size with
   no test (AddObjectsSpritesToSpriteList, actor.c). */
s32 G64SpriteTextureMissing(Object *obj);
#define G64_USABLE(inst) \
    ((inst) != NULL && (inst)->obj != NULL && (inst)->obj->mesh != NULL && !G64SpriteTextureMissing((inst)->obj))

/* g64coopdx: 1 when the parser has what a token's handler uses. The handlers use a platform, an orbit, a spin, a
   path's points, a puzzle, an enemy, a vent, a landscape piece, a group of garibs, a cameo or a buzzer without a
   test, and the parser kept its pointers to them from the level before. A level file whose tokens come in another
   order than the game's own levels' made a handler write through a pointer that wasn't set, or through one into
   memory that was freed. ParseLandscapeFile notes which of them this level's file has made, and asks here
   before each token. The notes are apart from the pointers: the pointers stay as the game left them, since they're
   in the game's memory, which the tests compare with the original's. */
/* g64coopdx: what a level file may use of the game's memory while it's read, and the most pieces of one broken
   platform. */
#define G64_PARSE_FREE (4 * 1024 * 1024)
#define G64_PARSE_BLOCKS 1100
#define G64_DEBRIS_MAX 64
/* g64coopdx: the most work the collision planes of one level may take at its start. For each landscape actor that
   has collision, the game compares every face of its mesh with every later face (CheckForInnerEdges in
   collision.c). The work is counted as the sum of the squares of those face counts. */
#define G64_PLANES_WORK 40000000LL
/* g64coopdx: what the collision planes of the last level start would take, before they were made: the blocks, the
   bytes and the work. Also the last static block's number before them. For tests. */
s32 g64PlanesBlocks, g64PlanesLastStatic;
s64 g64PlanesBytes, g64PlanesWork;
static s32 madePuzzle, madeVent, madeLandscape, madeCameo, madeGaribGroup, madeBuzzer;

/* g64coopdx: 1 when the collision planes that the loop after the parse makes fit the game's heap and its list of
   blocks, and take no more work than G64_PLANES_WORK. Otherwise the level stops as unplayable. The parse's own test
   (G64_PARSE_FREE and G64_PARSE_BLOCKS) runs before each token, so it can't see the planes. Each landscape or water
   actor takes one more block and 120 bytes for each face of its mesh. A level file that names an object many times
   filled the heap or the list here, and the game stopped the program. The test runs before any plane is made: a
   level that stops has no actor with planes, as when the parse stops. The sums are 64-bit integers: a mesh of a
   retail bank may have up to 32,767 faces. With 16 players the game's own levels need at most 101 blocks, 288,048
   bytes and work 340,884 here (make bankwalk). */
static s32 G64PlanesFit(void) {
    Actor *actor;
    s64 faces;
    s32 free = jallocControl.heapSize - jallocControl.staticUsed - jallocControl.dynamicUsed;

    g64PlanesLastStatic = jallocControl.lastStatic;
    g64PlanesBlocks = 0;
    g64PlanesBytes = 0;
    g64PlanesWork = 0;
    for (actor = actorList.head.next; actor != &actorList.head; actor = actor->next) {
        if ((actor->type == LANDSCAPE_ACTOR || actor->type == WATER_ACTOR) && actor->inst->obj->mesh->numFaces > 0) {
            faces = actor->inst->obj->mesh->numFaces;
            g64PlanesBlocks++;
            g64PlanesBytes += (faces * (s64)sizeof(CollFace) + 15) / 16 * 16;
            if (actor->type == LANDSCAPE_ACTOR && !(actor->flags & 4)) {
                g64PlanesWork += faces * faces;
            }
        }
    }
    if ((s64)free - g64PlanesBytes < G64_PARSE_FREE || jallocControl.lastStatic + g64PlanesBlocks >= G64_PARSE_BLOCKS) {
        G64Unplayable("TOO LARGE");
        return 0;
    }
    if (g64PlanesWork > G64_PLANES_WORK) {
        G64Unplayable("COLLISION");
        return 0;
    }
    return 1;
}

static s32 TokenAllowed(s16 token, Platform *platform) {
    s32 points = platform != NULL && platform->path != NULL ? platform->path->numPoints : 0;

    switch (token) {
        case TOKEN_PUZZLE_AND:
        case TOKEN_PUZZLE_OR:
        case TOKEN_PUZZLE_NUMTIMES:
        case TOKEN_PUZZLE_ANY:
        case TOKEN_CONDITION:
        case TOKEN_ACTION:
            return madePuzzle && parsePuzzle != NULL;
        case TOKEN_END_ENEMY:
        case TOKEN_NORMAL_INSTRUCTION:
        case TOKEN_CONDITIONAL_INSTRUCTION:
        case TOKEN_ATTACK_INSTRUCTION:
        case TOKEN_CONFINE_ENEMY:
        case TOKEN_DISABLE_REDIRECTION:
            return numberOfEnemies > 0;
        case TOKEN_VENT_PATTERN:
            return madeVent && lastVent != NULL && lastVent->numCycles < 6;
        case TOKEN_LANDROT:
            /* g64coopdx: after a platform's token, the turn is the platform's (ParseTokenPlatformTurn). */
            if (spikeOrPlatformOrVent == 0x62) {
                return platform != NULL && G64_USABLE(platform->actor.inst) && platform->path == NULL;
            }
            return madeLandscape && lastLandscape != NULL;
        case TOKEN_LANDSCALE:
            return madeLandscape && lastLandscape != NULL;
        case TOKEN_GARIB:
            return madeGaribGroup && parseGaribGroup != NULL;
        case TOKEN_CAMEO_INSTRUCTION:
            return madeCameo && lastCameo != NULL;
        case TOKEN_BUZZER_PATTERN:
            return madeBuzzer && buzzer != NULL && buzzer->numTimes < 6;
        case TOKEN_HEADSTART:
            return spikeOrPlatformOrVent == 0x62 ? platform != NULL
                   : spikeOrPlatformOrVent == 0xA2 ? madeVent && lastVent != NULL : TRUE;
        case TOKEN_TERRAIN:
        case TOKEN_MODGE:
            /* A platform's or a landscape piece's, by what was made last. Both handlers use the object. */
            /* A platform's TERRAIN writes into its list of faces, which NOCOLLISION, SPIKE and an EXITDOOR that
               is not shown have freed. */
            return spikeOrPlatformOrVent == 0x62
                       ? platform != NULL && G64_USABLE(platform->actor.inst)
                             && (token != TOKEN_TERRAIN || platform->actor.faces != NULL)
                       : madeLandscape && lastLandscape != NULL && G64_USABLE(lastLandscape->inst);
        case TOKEN_SPARKLY:
        case TOKEN_NOCAMCOLLIDE:
            return spikeOrPlatformOrVent == 0x62 ? platform != NULL
                   : spikeOrPlatformOrVent == 0x92 ? madeLandscape && lastLandscape != NULL : TRUE;
        case TOKEN_ORBITPAUSE:
        case TOKEN_ORBITFLIP:
        case TOKEN_ORBIT_SOUND:
        case TOKEN_ORBIT_STOP_SOUND:
            return platform != NULL && platform->orbit != NULL;
        case TOKEN_SYMMETRY:
        case TOKEN_SPINPAUSE:
        case TOKEN_SPINFLIP:
        case TOKEN_MAXROT:
        case TOKEN_SPIN_SOUND:
        case TOKEN_SPIN_STOP_SOUND:
            return platform != NULL && platform->motion != NULL;
        case TOKEN_STOP_SOUND:
        case TOKEN_STARTPOINT:
            return points >= 1;
        case TOKEN_LOOKATPOINT:
        case TOKEN_GOFORWARDS:
            return points >= 2;
        case TOKEN_CRUMBLE_SOUND:
            return platform != NULL && platform->crumble != NULL;
        case TOKEN_DESTROY_SOUND:
            return platform != NULL && platform->destruct != NULL;
    }
    /* Every other token that is a platform's. */
    if ((token >= TOKEN_SPINTOMOVE && token <= TOKEN_HEADSTART) || (token >= TOKEN_LOOKATPOINT && token <= TOKEN_LOOKATBALL)
        || (token >= TOKEN_RESTART && token <= TOKEN_CATAPULT) || (token >= TOKEN_POINT && token <= TOKEN_SPIKE)
        || (token >= TOKEN_TELEPORT && token <= TOKEN_MAGNET) || token == TOKEN_ELECTRIC
        || (token >= TOKEN_GRAVITY && token <= TOKEN_TILTY) || token == TOKEN_FLOATS
        || (token >= TOKEN_POS && token <= TOKEN_EXITDOOR) || token == TOKEN_RECALC
        || (token >= TOKEN_ANIMATE_PLATFORM && token <= TOKEN_DESTROY_SOUND)) {
        return platform != NULL;
    }
    return TRUE;
}

/* g64coopdx: 1 when a token's first fields hold values the game can use. data points at the fields. The handlers
   used an axis, a count, a type and an index from the file as they came: an axis picks one of three numbers and
   SPIN and PENDULUM write the file's bytes at the place it picks, a count filled a list of a fixed size, a type and
   a sound's number picked an entry of a table. */
static s32 ValuesAllowed(s16 token, u8 *data, Platform *platform) {
    s16 a = port_read_token(data);
    s16 c = port_read_token(data + 4);
    NMEBrain *br;

    switch (token) {
        case TOKEN_SPIN:
        case TOKEN_PENDULUM:
        case TOKEN_SEESAW:
        case TOKEN_TOPPLE:
        case TOKEN_ORBIT:
            return a >= 0 && a <= 2;
        case TOKEN_ROPEBRIDGE:
            /* Its planks, the planks' inertia, the axis they turn on. The level holds 10 rope bridges, and the
               game's own code for a bridge has room for 100 planks. */
            return a >= 1 && a <= 100 && c >= 0 && c <= 2 && numRopeBridges < 10;
        case TOKEN_SINEBRIDGE:
            return a >= 1 && a <= 100;
        case TOKEN_ORBITBRIDGE:
            /* The axis, then the planks. The handler knows the axes 0x58, 0x59 and 0x5A; with any other value the
               planks orbit around no axis, which OrbitPlatform has room for now. */
            return ((a >= 0 && a <= 2) || (a >= 0x58 && a <= 0x5A)) && port_read_token(data + 2) >= 1
                   && port_read_token(data + 2) <= 100;
        case TOKEN_GARIB:
            a = port_read_token(data + 12);
            return a >= 0 && a <= 3;
        case TOKEN_AMBIENT_SOUND:
        case TOKEN_SOUND:
        case TOKEN_MOVE_SOUND:
        case TOKEN_STOP_SOUND:
        case TOKEN_SPIN_SOUND:
        case TOKEN_ORBIT_SOUND:
        case TOKEN_SPIN_STOP_SOUND:
        case TOKEN_ORBIT_STOP_SOUND:
        case TOKEN_CRUMBLE_SOUND:
        case TOKEN_DESTROY_SOUND:
            return a >= 0 && a <= 419;
        case TOKEN_STARTPOINT:
            return a >= 0 && a < platform->path->numPoints;
        case TOKEN_NORMAL_INSTRUCTION:
        case TOKEN_CONDITIONAL_INSTRUCTION:
        case TOKEN_ATTACK_INSTRUCTION:
            /* An instruction's type is 0 to 24: the parser reads fewer fields for another. An enemy's lists hold 30,
               10 and 30. */
            br = &enemies[numberOfEnemies - 1].brain;
            return a >= 0 && a <= 24
                   && (token == TOKEN_NORMAL_INSTRUCTION ? br->normalCount < 30
                       : token == TOKEN_CONDITIONAL_INSTRUCTION ? br->conditionalCount < 10 : br->attackCount < 30);
        case TOKEN_CAMEO_INSTRUCTION:
            return a >= 0 && a <= 6 && lastCameo->count < 20;
        case TOKEN_TIP:
            /* The tip's number, after its place. The game has tips 0 to 32, and walks its table of tip texts from
               the start to the number it is given. */
            a = port_read_token(data + 12);
            return a >= 0 && a <= 32;
    }
    return TRUE;
}

/* g64coopdx: the tokens that make a platform or an enemy, which the parser's loop handled itself. The Forge reads
   an added object's tokens through the same code (G64ParseObject). */
static void ParseTokenMake(s16 token, u8 **data, Platform **platformRef) {
    s16 tag[4];
    u32 ival;
    s16 nme;
    f32 x;
    f32 y;
    f32 z;
    f32 w;

    if (token == TOKEN_PLATFORM) {
        offsetY = 0.0f;
        spikeOrPlatformOrVent = 0x62;
        *platformRef = (Platform *)JallocAlloc(sizeof(Platform), 1, "Platform");
        AddPlatform((*platformRef));
        InitActorStructures(&(*platformRef)->actor, 0);
        PORT_COPY(&ival, data, 4);
        PORT_COPY(tempName, data, 8);
        FindObject(&(*platformRef)->actor.inst, ival, tempName, 1);
        if (!G64_USABLE((*platformRef)->actor.inst)) {
            G64Unplayable("PLATFORM OBJECT");
            return;
        }
        if (ival == UpdateCRC("exitpost.ndo")) {
            (*platformRef)->actor.radius = 20.0f;
            InitActorStructures(&(*platformRef)->actor, 4);
            AnimateActor(&(*platformRef)->actor, 0, 1, 0, 0);
            (*platformRef)->actor.scale.x = (*platformRef)->actor.scale.z = 1.5f;
            (*platformRef)->actor.scale.y = 2.0f;
        }
        (*platformRef)->actor.faces =
            (CollFace *)JallocAlloc((*platformRef)->actor.inst->obj->mesh->numFaces * sizeof(CollFace), 1, "Plat_Plane");
        (*platformRef)->actor.flags = 0x10004;
        (*platformRef)->actor.type = PLAT_ACTOR;
        AddActor(&(*platformRef)->actor);
        (*platformRef)->actor.rotQuat = zeroQuat;
        (*platformRef)->actor.friction = 1.0f;
    } else if (token == TOKEN_DUMMY) {
        *platformRef = (Platform *)JallocAlloc(sizeof(Platform), 1, "Platform");
        (*platformRef)->actor.rotQuat = zeroQuat;
        AddPlatform((*platformRef));
        (*platformRef)->actor.type = PLAT_ACTOR;
        (*platformRef)->flags |= 0x80;
        InitActorStructures(&(*platformRef)->actor, 0);
        (*platformRef)->actor.friction = 1.0f;
    } else if (token == TOKEN_ENEMY) {
        PORT_COPY(&nme, data, 2);
        PORT_COPY(tag, data, 2);
        PORT_COPY(&x, data, 4);
        PORT_COPY(&y, data, 4);
        PORT_COPY(&z, data, 4);
        PORT_COPY(&w, data, 4);
        /* g64coopdx: the type picks one of the game's 59 enemy kinds, and the level holds 30 enemies. An enemy
           whose object the level's banks don't hold has marked the level as one that can't be played. */
        if (nme < 0 || nme > 58 || numberOfEnemies >= 30) {
            G64Unplayable("ENEMY");
            return;
        }
        LoadEnemy(nme, x, y, z, tag[0], w);
        if (gameInfo.mode == 13) {
            return;
        }
        G64ForgeEnemyMade(numberOfEnemies - 1);
        enemies[numberOfEnemies - 1].brain.area.size.x = -1.0f;
        if (enemyStats[nme].flags & 0x40) {
            numGaribs++;
        }
    } else if (token == TOKEN_CONFINE_ENEMY) {
        PORT_COPY(&enemies[numberOfEnemies - 1].brain.area, data, 0x18);
    } else if (token == TOKEN_DISABLE_REDIRECTION) {
        enemies[numberOfEnemies - 1].brain.flags |= 4;
    } else if (token == TOKEN_END_ENEMY) {
        NMEGetNewInstruction(&enemies[numberOfEnemies - 1], 0, 0);
    } else if (token == TOKEN_NORMAL_INSTRUCTION) {
        NMEAddNormalInstruction(data);
    } else if (token == TOKEN_CONDITIONAL_INSTRUCTION) {
        NMEAddConditionalInstruction(data);
    } else if (token == TOKEN_ATTACK_INSTRUCTION) {
        NMEAddAttackInstruction(data);
    }
}

/* g64coopdx: a LANDROT that follows a platform's token turns the platform, before the token that gives it its
   place builds its collision. The game gave every LANDROT to the last landscape piece. None of the game's own
   levels has one after a platform. The Forge writes one for a platform that it turned. */
static s32 ParseTokenPlatformTurn(s16 token, u8 **data, Platform *platform) {
    Vec3 vec;

    if (token != TOKEN_LANDROT || spikeOrPlatformOrVent != 0x62 || platform == NULL) {
        return FALSE;
    }
    PORT_COPY(&vec, data, 12);
    GetQuaternionFromXYZRot(&platform->actor.rotQuat, &vec);
    return TRUE;
}

s32 ParseTokenCollectable(s16 token, u8 **data);
s32 ParseTokenPlatformPath(s16 token, u8 **data, Platform *platform);

/* g64coopdx: reads the tokens of one object that the Forge adds while the level runs (g64forge.c, G64ForgeTokens),
   through the handlers that read the level file. data ends with the end token. Only the tokens that the Forge
   writes are read. Returns the platform that was made, if any, in *made, and 1 when every token was read. */
s32 G64ParseObject(u8 *data, Platform **made) {
    Platform *platform = NULL;
    s16 token;

    *made = NULL;
    while ((token = port_read_token(data)) != 0x7D00) {
        data += 2;
        if (gameInfo.mode == 13) {
            return 0;
        }
        switch (token) {
            case TOKEN_PLATFORM:
            case TOKEN_POS:
            case TOKEN_LANDROT:
            case TOKEN_ENEMY:
            case TOKEN_NORMAL_INSTRUCTION:
            case TOKEN_END_ENEMY:
            case TOKEN_GARIB:
            case TOKEN_PICKUP:
                break;
            case TOKEN_GARIBGROUP:
                madeGaribGroup = 1;
                break;
            default:
                return 0;
        }
        if (!TokenAllowed(token, platform) || !ValuesAllowed(token, data, platform)) {
            return 0;
        }
        if (ParseTokenPlatformTurn(token, &data, platform) || ParseTokenCollectable(token, &data)
            || ParseTokenPlatformPath(token, &data, platform)) {
            continue;
        }
        ParseTokenMake(token, &data, &platform);
        *made = platform;
    }
    return gameInfo.mode != 13;
}

void ParseLandscapeFile(s32 num) {
    s16 tag[4]; // an 8-byte buffer: it is given the first stack slot, as in the original
    u8 *data;
    u32 ival;
    s16 nme;
    f32 x;
    f32 y;
    f32 z;
    f32 w;
    u8 *file;
    Platform *platform;
    GaribGroup *garibGroup;
    s32 i;
    s16 token;
    Actor *actor;
    Actor *actor2;
    Collectable *collectable;
    Garib *garib;
    GaribGroup *garibGroup2;
    Tip *tip;
    f32 dist;
    f32 radius;

    /* g64coopdx: the Forge's record of the level's objects starts again. */
    G64ForgeLevelStart();
    /* g64coopdx: nothing of the level before is the parser's (TokenAllowed). */
    platform = NULL;
    madePuzzle = madeVent = madeLandscape = madeCameo = madeGaribGroup = madeBuzzer = 0;
    ropeTag = 10000;
    numRopeBridges = 0;
    numRestartGates = 0;
    ballStatic = 0;
    NMEGaribGroup = NULL;
    handControl.fakeball = NULL;
    numSmallBubbles = 0;
    numBubbles = 0;
    if (num == 42 && ballLeftBehind >= 42) {
        ballLeftBehind = num;
    }
    if (ballLeftBehind == num) {
        ball.pos = ballEnd;
        ballWithHand = FALSE;
        ballStatic = 0;
    } else if (ballLeftBehind != -1) {
        ballStatic = 2;
        ball.pos.x = 0.0f;
        ball.pos.z = 0.0f;
        ballStart.x = 0.0f;
        ballStart.z = 0.0f;
        ball.link = NULL;
        ballWithHand = FALSE;
        ballStart.y = ball.pos.y = -5000.0f;
    } else {
        ballWithHand = TRUE;
    }
    if (num == 9) {
        ballLeftBehind = -1;
        ballWithHand = TRUE;
    }
    data = (u8 *)LoadLandscapeFile(num);
    for (i = 0; i < 10; i++) {
        memclear(&ropeBridge[i], sizeof(RopeBridge));
    }
    InitCollectableList();
    InitDebris();
    if (data == NULL) {
        return;
    }
    file = data;
    data += 4;
    PRINTF("\nParsing landscape file %s\n", data);
    data += strlen((char *)data) + 1;
    while ((token = port_read_token(data)) != 0x7D00) {
        /* g64coopdx: a test's record of where each token starts (g64players.c). */
        G64ParseTrace((s32)(data - file), token);
        /* g64coopdx: the Forge notes which token makes each object. */
        G64ForgeParseAt((s32)(data - file) + 1);
        data += 2;
        if (gameInfo.mode == 13) {
            break;
        }
        /* g64coopdx: the game stops the program when its heap or its list of memory blocks is full. A level file
           with far more in it than the game's own levels would fill them. The largest of the game's levels leaves
           more than 21 MB of 22 free here and uses 957 of the 1,280 blocks. */
        if ((s32)(jallocControl.heapSize - jallocControl.staticUsed - jallocControl.dynamicUsed) < G64_PARSE_FREE
            || jallocControl.lastStatic >= G64_PARSE_BLOCKS) {
            G64Unplayable("TOO LARGE");
            break;
        }
        if (!TokenAllowed(token, platform)) {
            G64Unplayable("TOKEN ORDER");
            break;
        }
        if (!ValuesAllowed(token, data, platform)) {
            G64Unplayable("TOKEN VALUE");
            break;
        }
        switch (token) {
            case TOKEN_PUZZLE:
                madePuzzle = 1;
                break;
            case TOKEN_VENT:
                madeVent = 1;
                break;
            case TOKEN_LANDSCAPE:
            case TOKEN_BACKGROUND:
            case TOKEN_CAMEO_OBJ:
                madeLandscape = 1;
                break;
            case TOKEN_CAMEO:
                madeCameo = 1;
                break;
            case TOKEN_GARIBGROUP:
                madeGaribGroup = 1;
                break;
            case TOKEN_BUZZER:
                madeBuzzer = 1;
                break;
        }
        if (ParseTokenPlatformTurn(token, &data, platform)) {
            continue;
        }
        if (ParseTokenGeneric(token, &data) || ParseTokenCameo(token, &data) || ParseTokenPuzzle(token, &data)
            || ParseTokenCollectable(token, &data) || ParseTokenPlatformInteraction(token, &data, platform)
            || ParseTokenPlatformFeatures(token, &data, platform) || ParseTokenPlatformOrbit(token, &data, platform)
            || ParseTokenPlatformSpin(token, &data, platform) || ParseTokenPlatformPath(token, &data, platform)
            || ParseTokenPlatformGeneric(token, &data, platform) || ParseTokenBridge(token, &data)) {
            continue;
        }
        if (token == TOKEN_VENT) {
            spikeOrPlatformOrVent = 0xA2;
            lastVent = (Vent *)JallocAlloc(sizeof(Vent), 1, "Vent");
            PORT_COPY(&lastVent->type, &data, 2);
            PORT_COPY(&lastVent->tag, &data, 2);
            PORT_COPY(tag, &data, 2);
            if (tag[0]) {
                lastVent->parent = TagToFirstPlatform(tag[0]);
            }
            PORT_COPY(&lastVent->origin, &data, 12);
            PORT_COPY(&lastVent->velocity, &data, 12);
            lastVent->active = TRUE;
            switch (lastVent->type) {
                case 9:
                    lastVent->bulletType = CANNONBALL_BULLET;
                    break;
                case 0:
                    lastVent->bulletType = FLAME_BULLET;
                    if (lastVent->parent != NULL) {
                        ADD_VECTORS(&lastVent->soundPos, &lastVent->origin, &lastVent->parent->actor.pos);
                    } else {
                        lastVent->soundPos = lastVent->origin;
                    }
                    PlayContinuousSample(&lastVent->sound, 36, 100, &lastVent->soundPos, 100);
                    break;
                case 1:
                case 2:
                    lastVent->bulletType = STEAM_BULLET;
                    break;
                case 3:
                    lastVent->bulletType = SMOKE_BULLET;
                    break;
                case 4:
                    lastVent->bulletType = SNOWBALL_BULLET;
                    break;
                case 5:
                    lastVent->bulletType = BOULDER_BULLET;
                    break;
                case 6:
                    lastVent->bulletType = ICICLE_BULLET;
                    break;
                case 7:
                    lastVent->bulletType = FLOATY_BULLET;
                    break;
                case 10:
                    lastVent->bulletType = WATER_BULLET;
                    break;
            }
            AddVent(lastVent);
        } else if (token == TOKEN_VENT_PATTERN) {
            PORT_COPY(&lastVent->framesOff[lastVent->numCycles], &data, 2);
            PORT_COPY(&lastVent->framesOn[lastVent->numCycles], &data, 2);
            if (lastVent->numCycles == 0) {
                if (lastVent->framesOn[0] == -1) {
                    lastVent->on = TRUE;
                }
                lastVent->timer = lastVent->framesOff[0];
            }
            lastVent->numCycles++;
        } else {
            ParseTokenMake(token, &data, &platform);
        }
    }
    G64ParseTrace((s32)(data - file), token);
    G64ForgeParseAt(0);
    JallocFree(&file);
    if (gameInfo.mode == 13) {
        return;
    }
    if (!G64PlanesFit()) {
        return;
    }
    for (actor = actorList.head.next; actor != &actorList.head; actor = actor2) {
        actor2 = actor->next;
        if (actor->type == LANDSCAPE_ACTOR || actor->type == WATER_ACTOR) {
            if (actor->inst->obj->mesh->numFaces > 0) {
                actor->faces = (CollFace *)JallocAlloc(actor->inst->obj->mesh->numFaces * sizeof(CollFace), 1, "Obj_Planes");
                actor->radius = InitPlanes(actor->inst->obj->mesh, &actor->pos, actor->faces, &actor->scale,
                                           &actor->rotQuat, actor->type == LANDSCAPE_ACTOR && !(actor->flags & 4));
                if (actor->type == LANDSCAPE_ACTOR) {
                    SetActorTerrain(actor, actor->lifeTimer);
                } else {
                    JallocFree(&actor->faces);
                }
            } else {
                PRINTF("WARNING - zero poly object %s\n\n", actor->inst->obj->name);
                /* g64coopdx: a water's record keeps its pointer to this actor, and the game writes through it
                   when the water's level changes. */
                if (actor->type == WATER_ACTOR) {
                    G64Unplayable("WATER OBJECT");
                }
                DestroyAndFreeActor(actor);
            }
        }
    }
    for (platform = platformList.head.next; platform != &platformList.head; platform = platform->next) {
        if (platform->flags & 0x20000) {
            platform->flags &= ~0x20000;
        } else if (!platform->path && !platform->motion && !platform->orbit && !platform->push && !platform->scale
                   && !platform->link && !platform->crumble && !platform->parent) {
            platform->flags |= 0x20000;
        }
    }
    for (collectable = collectableList.head.next; collectable != &collectableList.head; collectable = collectable->next) {
        collectable->actor.shadow->altitude = Altitude(&collectable->actor.pos, PORT_OUT(Vec3, &collectable->actor.shadow->floor), &platform, 0);
    }
    for (garibGroup = garibGroupList.head.prev; garibGroup != &garibGroupList.head; garibGroup = garibGroup2) {
        garibGroup2 = garibGroup->prev;
        if (garibGroup->garibs.count == 0) {
            SubGaribGroup(garibGroup);
            JallocFree(&garibGroup);
        } else {
            ZERO_VECTOR(&garibGroup->pos);
            for (garib = garibGroup->garibs.head.prev; garib != &garibGroup->garibs.head; garib = garib->prev) {
                ADD_TO_VECTOR(&garibGroup->pos, &garib->sprite.pos);
                if (garib->active) {
                    garib->altitude = Altitude(&garib->sprite.pos, PORT_OUT(Vec3, &garib->normal), &platform, 0);
                }
            }
            SCALE_VECTOR(&garibGroup->pos, 1.0f / garibGroup->garibs.count);
            radius = 1.0f;
            for (garib = garibGroup->garibs.head.prev; garib != &garibGroup->garibs.head; garib = garib->prev) {
                dist = DistanceBetweenPoints(&garibGroup->pos, &garib->sprite.pos);
                if (radius < dist) {
                    radius = dist;
                }
            }
            garibGroup->radius = radius + 30.0f;
        }
    }
    for (tip = tipList.head.next; tip != &tipList.head; tip = tip->next) {
        tip->altitude = Altitude(&tip->pos, PORT_OUT(Vec3, &tip->normal), &platform, 0);
    }
    /* g64coopdx: the Forge notes how many blocks the level's file took. */
    G64ForgeParsed();
}

void SetPlatformTerrain(Platform *platform, s8 terrainType) {
    s32 k;
    CollFace *face;

    for (k = 0; k < platform->actor.inst->obj->mesh->numFaces; k++) {
        face = &platform->actor.faces[k];
        face->terrain = terrainType;
    }
}

void SetActorTerrain(Actor *actor, u8 terrainType) {
    s32 k;
    CollFace *face;

    for (k = 0; k < actor->inst->obj->mesh->numFaces; k++) {
        face = &actor->faces[k];
        face->terrain = terrainType;
    }
}

void PlatformAddPoint(Platform *platform, f32 x, f32 y, f32 z, s32 counter) {
    if (!platform->path) {
        platform->path = (PlatformPath *)JallocAlloc(sizeof(PlatformPath), 1, "Plat_Path");
    }
    if (platform->path->numPoints < 20) {
        platform->path->dir = 1;
        if (!platform->orbit) {
            platform->path->points[platform->path->numPoints] = (PathPoint *)JallocAlloc(sizeof(PathPoint), 1, "Path_Point");
            if (!counter) {
                platform->path->points[platform->path->numPoints]->time = 1;
            } else {
                platform->path->points[platform->path->numPoints]->time = counter;
            }
            platform->path->points[platform->path->numPoints]->pos.x = x;
            platform->path->points[platform->path->numPoints]->pos.y = y;
            platform->path->points[platform->path->numPoints]->pos.z = z;
            platform->path->numPoints++;
            if (platform->path->numPoints == 1) {
                SetPlatformPos(platform, &platform->path->points[0]->pos, 0.0f);
                platform->path->moving = counter;
                if (!platform->path->moving) {
                    platform->path->moving++;
                }
            }
        } else {
            PRINTF("WARNING!! Platform %d cannot follow path - it is an orbiter\n", platformList.count);
        }
    } else {
        PRINTF("WARNING!! Platform %d has too many POINTS!\n", platformList.count);
    }
}

void SetPlatformPos(Platform *platform, Vec3 *pos, f32 offsetY) {
    platform->actor.pos = *pos;
    if (platform->parent) {
        ADD_TO_VECTOR(&platform->actor.pos, &platform->parent->actor.pos);
    }
    platform->actor.prevPos = platform->actor.pos;
    InitPlatformInfo(platform, offsetY);
}

void CopyFromData(void *dst, u8 **src, s32 size) {
    memcpy(dst, *src, size);
    *src += size;
}

void InitActor2(Actor *tempActor, u32 obj, f32 x, f32 y, f32 z, s32 initFlags) {
    FindObject(&tempActor->inst, obj, tempName, 1);
    if (!G64_USABLE(tempActor->inst)) {
        /* g64coopdx */
        G64Unplayable("OBJECT");
        tempActor->inst = NULL;
    }
    if (tempActor->inst) {
        InitActorStructures(tempActor, initFlags);
        tempActor->pos.x = x;
        tempActor->pos.y = y;
        tempActor->pos.z = z;
        tempActor->scale.x = tempActor->scale.y = tempActor->scale.z = 1.0f;
        tempActor->rotQuat = zeroQuat;
        if (!(tempActor->flags & 4) && tempActor->inst->obj->mesh->numFaces == 0) {
            tempActor->flags |= 4;
        }
    }
}

s32 ParseTokenCameo(s16 token, u8 **data) {
    CameoItem *inst;

    if (token == TOKEN_CAMEO) {
        lastCameo = (Cameo *)JallocAlloc(sizeof(Cameo), 1, "Cameo");
        AddCameo(lastCameo);
        return TRUE;
    }
    if (token == TOKEN_CAMEO_INSTRUCTION) {
        inst = (CameoItem *)JallocAlloc(sizeof(CameoItem), 1, "CameoInst");
        PORT_COPY(&inst->type, data, 2);
        switch (inst->type) {
            case 0:
                PORT_COPY(&inst->target, data, 2);
                PORT_COPY(&inst->u.args[0], data, 2);
                PORT_COPY(&inst->u.args[1], data, 2);
                PORT_COPY(&inst->speed, data, 4);
                break;
            case 1:
                PORT_COPY(&inst->target, data, 2);
                PORT_COPY(&inst->u.pos, data, 12);
                break;
            case 5:
                PORT_COPY(&inst->target, data, 2);
                break;
            case 2:
                PORT_COPY(&inst->target, data, 2);
                PORT_COPY(&inst->u.pos, data, 12);
                PORT_COPY(&inst->speed, data, 4);
                break;
            case 3:
                PORT_COPY(&inst->target, data, 2);
                PORT_COPY(&inst->u.pos.x, data, 4);
                break;
            case 4:
                PORT_COPY(&inst->target, data, 2);
                PORT_COPY(&inst->u.args[0], data, 2);
                PORT_COPY(&inst->u.args[1], data, 2);
                break;
            case 6:
                PORT_COPY(&inst->u.args[0], data, 2);
                PORT_COPY(&inst->u.args[1], data, 2);
                break;
        }
        PORT_COPY(&inst->duration, data, 2);
        PORT_COPY(&inst->trigger, data, 2);
        lastCameo->items[lastCameo->count] = inst;
        lastCameo->count++;
        return TRUE;
    }
    return FALSE;
}

s32 ParseTokenGeneric(s16 token, u8 **data) {
    s16 buf[8];
    Vec3 vec;
    f32 x;
    f32 y;
    f32 z;
    u32 crc2;
    s32 crc;
    Tip *tip;
    GameLight *light;
    Object *tempObj;
    Actor *tempActor;
    Wind *wind;
    Water *water;
    Backdrop *backdrop;

    if (token == TOKEN_AMBIENT_SOUND) {
        PORT_COPY(buf, data, 6);
        if (gameInfo.mode != 15) {
            AddAmbientSfx(buf[0], buf[1], buf[2]);
        }
        return TRUE;
    }
    if (token == TOKEN_SOUND) {
        PORT_COPY(buf, data, 16);
        PORT_COPY(&vec, data, 12);
        PORT_COPY(&x, data, 4);
        if (gameInfo.mode != 15) {
            AddAmbientSfxAtPoint(buf[0], buf[1], &vec, buf[2], buf[3], buf[4], buf[5], buf[6], buf[7], x);
        }
        return TRUE;
    }
    if (token == TOKEN_LEVEL_GRAVITY) {
        PORT_COPY(&gravity, data, 4);
        return TRUE;
    }
    if (token == TOKEN_TIP) {
        PORT_COPY(&x, data, 4);
        PORT_COPY(&y, data, 4);
        PORT_COPY(&z, data, 4);
        PORT_COPY(buf, data, 2);
        tip = (Tip *)JallocAlloc(sizeof(Tip), 1, "tip");
        tip->state = 0;
        tip->tag = buf[0];
        if (saveSlot[currentSaveSlot].difficultyLevel == DIFFICULTY_EASY && tip->tag == 14) {
            tip->tag = 32;
        }
        tip->pos.x = x;
        tip->pos.y = y;
        tip->pos.z = z;
        tip->timer = Random(100);
        tip->shadowAlpha = 255;
        tip->sprite.flags |= 1;
        if (saveSlot[currentSaveSlot].difficultyLevel != DIFFICULTY_EASY || tip->tag != 31) {
            AddTip(tip);
            tip->sprite.tex = tipTexture;
            tip->sprite.pos = tip->pos;
            tip->sprite.scaleX = tip->sprite.scaleY = 44;
            tip->sprite.r = tip->sprite.g = tip->sprite.b = tip->sprite.alpha = 255;
            tip->sprite.offsetX = -tip->sprite.tex->width / 2;
            tip->sprite.offsetY = -tip->sprite.tex->height / 2;
            AddSprite(&tip->sprite, NULL);
        }
        return TRUE;
    }
    if (token == TOKEN_LIGHT) {
        PORT_COPY(buf, data, 6);
        PORT_COPY(&x, data, 4);
        PORT_COPY(&y, data, 4);
        light = (GameLight *)JallocAlloc(sizeof(GameLight), 1, "Light");
        SetupLight(light, buf[0], buf[1], buf[2], buf[0], buf[1], buf[2], x, y, 1.0f);
        AddBackgroundLight(light);
        light->timer = -1;
        light->type = 0;
        light->turnSpeed = 0.2f;
        return TRUE;
    }
    if (token == TOKEN_AMBIENT_LIGHT) {
        PORT_COPY(buf, data, 6);
        SetupAmbientLight(&backgroundLightList.ambient, buf[0], buf[1], buf[2]);
        return TRUE;
    }
    if (token == TOKEN_HAND_START) {
        PORT_COPY(&handStart, data, 12);
        hand.pos = handStart;
        return TRUE;
    }
    if (token == TOKEN_BALL_START) {
        PORT_COPY(buf, data, 2);
        if (ballLeftBehind != gameInfo.level
            && (buf[0] != 2 || saveSlot[currentSaveSlot].hubTarget == saveSlot[currentSaveSlot].hubLevel)) {
            PORT_COPY(&ballStart, data, 12);
            if (buf[0] == 3 || (ballLeftBehind != -1 && ballLeftBehind != gameInfo.level)) {
                ballStatic = 2;
            } else {
                ballStatic = buf[0];
            }
            ball.pos = ballStart;
            ballWithHand = FALSE;
            ball.link = NULL;
        }
        if (gameInfo.level == WAYROOM && ballStatic == 0) {
            ballWithHand = TRUE;
        }
        return TRUE;
    }
    if (token == TOKEN_CAMERA_START) {
        PORT_COPY(&camera.pos, data, 12);
        PORT_COPY(&camera.rot, data, 8);
        cameraInfo.actor.pos = hand.pos;
        return TRUE;
    }
    if (token == TOKEN_FOG) {
        PORT_COPY(&fog.on, data, 1);
        PORT_COPY(&fog.r, data, 1);
        PORT_COPY(&fog.g, data, 1);
        PORT_COPY(&fog.b, data, 1);
        PORT_COPY(&fog.min, data, 2);
        PORT_COPY(&farPlaneDist, data, 2);
        /* g64coopdx: the game divides by the fog's far end less its near end when it draws. */
        if (fog.min == fog.max) {
            G64Unplayable("FOG");
        }
        AdjustColours(&fog.r, &fog.g, &fog.b);
        originalFog = fog;
        return TRUE;
    }
    if (token == TOKEN_CAMEO_CAM) {
        PORT_COPY(buf, data, 2);
        PORT_COPY(&crc2, data, 4);
        /* g64coopdx: the camera's part must be there, and the cameo holds 10 extra spheres. */
        if (!madeLandscape || lastLandscape == NULL || !G64_USABLE(lastLandscape->inst)) {
            G64Unplayable("CAMEO OBJECT");
            return TRUE;
        }
        tempObj = FindSubObjectFromObject(lastLandscape->inst->obj, crc2);
        /* g64coopdx: every type but 0 and 1 takes one of the 10 extra spheres, a type below 0 too. */
        if (tempObj == NULL
            || (buf[0] != 0 && buf[0] != 1 && (cameoExtraSphere == NULL || numCamExtraSpheres >= 10))) {
            G64Unplayable("CAMEO CAMERA");
            return TRUE;
        }
        if (buf[0] == 0) {
            cameoExtraSphere = (CollSphere *)JallocAlloc(sizeof(CollSphere) * 10, 1, "CamColSph");
            numCamExtraSpheres = 0;
            tempObj->sphere = &cameoCameraSphere;
            ZERO_VECTOR(&cameoCameraSphere.pos);
        } else if (buf[0] == 1) {
            tempObj->sphere = &cameoCameraTargetSphere;
            tempObj->sphere->pos.x = 0.0f;
            tempObj->sphere->pos.y = 0.0f;
            tempObj->sphere->pos.z = 100.0f;
        } else {
            tempObj->sphere = &cameoExtraSphere[numCamExtraSpheres++];
            tempObj->sphere->pos.x = 0.0f;
            tempObj->sphere->pos.y = 0.0f;
            tempObj->sphere->pos.z = 0.0f;
        }
        tempObj->sphere->flags = 0x10;
        tempObj->sphere->radius = 0.0f;
    }
    if (token == TOKEN_BACKGROUND || token == TOKEN_LANDSCAPE || token == TOKEN_CAMEO_OBJ) {
        if (token == TOKEN_BACKGROUND || token == TOKEN_CAMEO_OBJ) {
            tempActor = (Actor *)JallocAlloc(sizeof(Actor), 1, "Bkg_Actor");
            tempActor->flags = 0x10004;
            spikeOrPlatformOrVent = token;
            lastLandscape = tempActor;
        } else if (token == TOKEN_LANDSCAPE) {
            tempActor = (Actor *)JallocAlloc(sizeof(Actor), 1, "Land_Actor");
            tempActor->flags = 0x10000;
            spikeOrPlatformOrVent = 0x92;
            lastLandscape = tempActor;
        }
        PORT_COPY(&crc, data, 4);
        PORT_COPY(tempName, data, 8);
        PORT_COPY(&x, data, 4);
        PORT_COPY(&y, data, 4);
        PORT_COPY(&z, data, 4);
        if (token == TOKEN_CAMEO_OBJ) {
            tempActor->type = CAMEO_ACTOR;
            InitActor2(tempActor, crc, x, y, z, 4);
            if (gameInfo.level < INTRO && gameInfo.level != CARNIVALBOSS) {
                AnimateActor(tempActor, 0, 1, 0, 1.0f);
            } else {
                AnimateActor(tempActor, 0, 0, 0, 1.0f);
            }
        } else {
            tempActor->type = LANDSCAPE_ACTOR;
            InitActor2(tempActor, crc, x, y, z, 0);
        }
        AddActor(tempActor);
        return TRUE;
    }
    if (token == TOKEN_LANDROT) {
        PORT_COPY(&vec, data, 12);
        GetQuaternionFromXYZRot(&lastLandscape->rotQuat, &vec);
        return TRUE;
    }
    if (token == TOKEN_LANDSCALE) {
        PORT_COPY(&lastLandscape->scale, data, 12);
        return TRUE;
    }
    if (token == TOKEN_WIND) {
        wind = (Wind *)JallocAlloc(sizeof(Wind), 1, "Wind");
        PORT_COPY(wind->pos, data, 12);
        PORT_COPY(wind->size, data, 12);
        PORT_COPY(wind->dir, data, 12);
        PORT_COPY(&wind->strength, data, 4);
        PORT_COPY(&wind->radius, data, 4);
        PORT_COPY(&wind->type, data, 4);
        PORT_COPY(&wind->tag, data, 4);
        AddWind(wind);
        return TRUE;
    }
    if (token == TOKEN_WATER) {
        water = (Water *)JallocAlloc(sizeof(Water), 1, "Water");
        PORT_COPY(&water->box.pos, data, 12);
        PORT_COPY(&water->box.size, data, 12);
        PORT_COPY(&water->height, data, 4);
        PORT_COPY(&water->currentX, data, 4);
        PORT_COPY(&water->currentZ, data, 4);
        PORT_COPY(&water->tag, data, 2);
        AddWater(water);
        water->targetHeight = water->height;
        if (water->height - 25.0f < water->box.pos.y) {
            water->box.pos.y = water->height - 25.0f;
        }
        if (water->box.size.y < water->height + 25.0f - water->box.pos.y) {
            water->box.size.y = water->height + 25.0f - water->box.pos.y;
        }
        tempActor = (Actor *)JallocAlloc(sizeof(Actor), 1, "Wtr_Actor");
        tempActor->type = WATER_ACTOR;
        tempActor->flags |= 0x10004;
        PORT_COPY(&crc, data, 4);
        PORT_COPY(tempName, data, 8);
        PORT_COPY(&x, data, 4);
        PORT_COPY(&y, data, 4);
        PORT_COPY(&z, data, 4);
        InitActor2(tempActor, crc, x, y, z, 0);
        AddActor(tempActor);
        water->actor = tempActor;
        if (tempActor->inst == NULL) {
            /* g64coopdx: InitActor2 has marked the level as one that can't be played. */
            return TRUE;
        }
        tempActor->inst->obj->flags |= 0x20;
        return TRUE;
    }
    if (token == TOKEN_BACKDROP) {
        backdrop = (Backdrop *)JallocAlloc(sizeof(Backdrop), 1, "Backdrop");
        AddBackdrop(backdrop);
        PORT_COPY(&crc2, data, 4);
        FindTexture(&backdrop->tex, crc2, 1);
        if (backdrop->tex == NULL) {
            /* g64coopdx */
            G64Unplayable("BACKDROP TEXTURE");
            return TRUE;
        }
        backdrop->tex->height--;
        PORT_COPY(buf, data, 6);
        backdrop->offsetX = buf[0];
        backdrop->offsetY = buf[1];
        backdrop->depth = buf[2];
        PORT_COPY(&backdrop->yBias, data, 2);
        PORT_COPY(&backdrop->scaleX, data, 2);
        PORT_COPY(&backdrop->scaleY, data, 2);
        PORT_COPY(&backdrop->flipX, data, 2);
        PORT_COPY(&backdrop->flipY, data, 2);
        PORT_COPY(&backdrop->wrap, data, 2);
        PORT_COPY(&backdrop->unk64, data, 2);
        PORT_COPY(buf, data, 2);
        if (gameInfo.level >= 0 && gameInfo.level < 8) {
            backdrop->r = hubBackdropColour[gameInfo.level][0];
            backdrop->g = hubBackdropColour[gameInfo.level][1];
            backdrop->b = hubBackdropColour[gameInfo.level][2];
            backdrop->alpha = 255;
        } else {
            backdrop->r = 255;
            backdrop->g = 255;
            backdrop->b = 255;
            backdrop->alpha = 255;
        }
        if (buf[0] != 0) {
            backdrop->parent = &backdropList.head;
            for (crc = 0; crc < buf[0]; crc++) {
                backdrop->parent = backdrop->parent->next;
            }
            /* g64coopdx: a number that names no backdrop left the parent at the list's own head, which has no
               texture. The game drew with it. */
            if (backdrop->parent == &backdropList.head) {
                backdrop->parent = NULL;
                G64Unplayable("BACKDROP PARENT");
            }
        }
        /* g64coopdx: the game divides by both scales when it draws, and a scale below 0 with the wrap set made its
           drawing loop run without end. */
        if (backdrop->scaleX <= 0 || backdrop->scaleY <= 0) {
            G64Unplayable("BACKDROP SCALE");
        }
        return TRUE;
    }
    return FALSE;
}

s32 ParseTokenPuzzle(s16 token, u8 **data) {
    s16 sval[12]; // larger than needed to match the original stack frame
    s32 type;
    s32 id;

    if (token == TOKEN_PUZZLE) {
        parsePuzzle = NewPuzzle();
        return TRUE;
    }
    if (token == TOKEN_PUZZLE_AND) {
        if (parsePuzzle != NULL) {
            parsePuzzle->conds.requiredCount = 0;
        } else {
            PRINTF("WARNING!! Cannot have an AND without a PUZZLE\n");
        }
        return TRUE;
    }
    if (token == TOKEN_PUZZLE_OR) {
        if (parsePuzzle != NULL) {
            parsePuzzle->conds.requiredCount = 1;
        } else {
            PRINTF("WARNING!! Cannot have an OR without a PUZZLE\n");
        }
        return TRUE;
    }
    if (token == TOKEN_PUZZLE_NUMTIMES) {
        if (parsePuzzle != NULL) {
            PORT_COPY(&parsePuzzle->conds.timesLeft, data, 2);
        } else {
            PRINTF("WARNING!! Cannot have a NUMTIMES without a PUZZLE\n");
        }
        return TRUE;
    }
    if (token == TOKEN_PUZZLE_ANY) {
        if (parsePuzzle != NULL) {
            PORT_COPY(&parsePuzzle->conds.requiredCount, data, 2);
        } else {
            PRINTF("WARNING!! Cannot have an ANY without a PUZZLE\n");
        }
        return TRUE;
    }
    if (token == TOKEN_CONDITION) {
        if (parsePuzzle != NULL) {
            PORT_COPY(sval, data, 2);
            id = sval[0];
            parseCondition = (PuzzleCond *)JallocAlloc(sizeof(PuzzleCond), 1, "Condition");
            type = id - 9;
            AddConditionToList(parseCondition, &parsePuzzle->conds);
            parseCondition->type = type;
            if (IsCameraCondition(type)) {
                parseCondition->cam = (PuzzleCamCond *)JallocAlloc(sizeof(PuzzleCamCond), 1, "CamCond");
                switch (id) {
                    case 34:
                        PORT_COPY(&parseCondition->cam->pos, data, 12);
                        PORT_COPY(&parseCondition->cam->size, data, 12);
                        PORT_COPY(&parseCondition->cam->radius, data, 4);
                        break;
                    case 35:
                    case 37:
                    case 39:
                        PORT_COPY(&parseCondition->cam->pos, data, 12);
                        PORT_COPY(&parseCondition->cam->size, data, 12);
                        break;
                    case 36:
                    case 38:
                    case 40:
                        PORT_COPY(&parseCondition->cam->pos, data, 12);
                        PORT_COPY(&parseCondition->cam->radius, data, 4);
                        break;
                    case 41:
                        PORT_COPY(&parseCondition->cam->pos, data, 12);
                        PORT_COPY(&parseCondition->cam->size, data, 8);
                        break;
                }
            } else {
                PORT_COPY(sval, data, 2);
                parseCondition->tag = sval[0];
                PORT_COPY(&parseCondition->value, data, 2);
            }
            /* g64coopdx: the game has conditions 9 to 44. Another number, cut to a byte, became a camera's condition
               without a camera's box. A condition on a puzzle variable names one or two of the level's 100. */
            if (id < 9 || id > 44) {
                G64Unplayable("PUZZLE CONDITION");
            } else if (type >= CONDITION_VAR_EQUAL && type <= CONDITION_VAR_LESS_THAN) {
                if (parseCondition->tag >= 100 ? (parseCondition->tag > 199 || parseCondition->value < 0 || parseCondition->value > 99)
                                               : parseCondition->tag < 0) {
                    G64Unplayable("PUZZLE VARIABLE");
                }
            }
        } else {
            PRINTF("WARNING!! Cannot have a CONDITION without a PUZZLE\n");
        }
        return TRUE;
    }
    if (token == TOKEN_ACTION) {
        if (parsePuzzle != NULL) {
            parseAction = (PuzzleAction *)JallocAlloc(sizeof(PuzzleAction), 1, "Action");
            PORT_COPY(sval, data, 2);
            id = sval[0];
            type = id - 45;
            parseAction->type = type;
            parseAction->timer = -1;
            AddActionToList(parseAction, &parsePuzzle->actions);
            if (IsCameraAction(type)) {
                parseAction->cam = (PuzzleCamAction *)JallocAlloc(sizeof(PuzzleCamAction), 1, "CamAction");
                switch (id) {
                    case 0x56:
                        PORT_COPY(parseAction->data, data, 10);
                        break;
                    case 0x55:
                        PORT_COPY(&parseAction->cam->pos, data, 4);
                        break;
                    case 0x54:
                        PORT_COPY(sval, data, 16);
                        PORT_COPY(&parseAction->cam->pos, data, 12);
                        parseAction->data[0] = sval[0];
                        parseAction->data[1] = sval[1];
                        parseAction->data[2] = sval[2];
                        parseAction->data[3] = sval[3];
                        parseAction->data[4] = sval[4];
                        parseAction->data[5] = sval[5];
                        parseAction->value = sval[6];
                        parseAction->tag = sval[7];
                        break;
                    case 0x46:
                    case 0x47:
                    case 0x48:
                        PORT_COPY(&parseAction->cam->pos, data, 4);
                        break;
                    case 0x4A:
                        PORT_COPY(&parseAction->cam->pos, data, 4);
                        PORT_COPY(&parseAction->cam->speed, data, 4);
                        break;
                    case 0x49:
                    case 0x4D:
                        PORT_COPY(&parseAction->cam->pos, data, 12);
                        break;
                }
                PORT_COPY(&parseAction->delay, data, 2);
            } else {
                if (type == 17 || type == 18 || type == 19 || type == 14 || type == 15 || type == 16 || type == 8) {
                    /* These actions hold a Vec3 of floats in their s16 data: convert it as 32-bit words. */
                    port_copy_from_data(parseAction->data, data, 12, 4);
                } else if (type == 34) {
                    PORT_COPY(parseAction->data, data, 8);
                }
                PORT_COPY(&parseAction->value, data, 4);
                PORT_COPY(&parseAction->tag, data, 2);
                PORT_COPY(&parseAction->delay, data, 2);
                PORT_COPY(&parseAction->flags, data, 4);
            }
            /* g64coopdx: the game has actions 45 to 87. An action on a puzzle variable names one of the level's 100,
               and a second one when its flag 0x80 is set. */
            if (id < 45 || id > 87) {
                G64Unplayable("PUZZLE ACTION");
            } else if (type >= ACTION_SET_VAR && type <= ACTION_SUBFROM_VAR) {
                if (parseAction->tag < 0 || parseAction->tag > 99
                    || ((parseAction->flags & 0x80) && !(parseAction->value >= 0.0f && parseAction->value < 100.0f))) {
                    G64Unplayable("PUZZLE VARIABLE");
                }
            }
        } else {
            PRINTF("WARNING!! Cannot have an ACTION without a PUZZLE\n");
        }
        return TRUE;
    }
    return FALSE;
}

s32 ParseTokenCollectable(s16 token, u8 **data) {
    u16 shortval[2];
    Vec3 tempVect;
    char mess[16];
    s16 sval;
    s16 sval2;
    s16 sval3;
    Garib *garib;

    if (token == TOKEN_GARIBGROUP) {
        sprintf(mess, "GaribGp%d", garibGroupList.count);
        parseGaribGroup = (GaribGroup *)JallocAlloc(sizeof(GaribGroup), 1, mess);
        AddGaribGroup(parseGaribGroup);
        InitGaribList(&parseGaribGroup->garibs);
        parseGaribGroup->suspended = 1;
        PORT_COPY(&parseGaribGroup->tag, data, 2);
        PORT_COPY(&sval, data, 2);
        parseGaribGroup->startActive = sval;
        return TRUE;
    }
    if (token == TOKEN_GARIB) {
        PORT_COPY(&tempVect, data, 12);
        PORT_COPY(shortval, data, 4);
        garib = (Garib *)JallocAlloc(sizeof(Garib), 1, "Garib");
        AddGarib(parseGaribGroup, garib);
        garib->sprite.pos = tempVect;
        garib->type = shortval[0];
        garib->mode = shortval[1];
        garib->altitude = -1.0f;
        garib->active = parseGaribGroup->startActive;
        garib->scale = 1.0f;
        garib->scaleTarget = 1.0f;
        if (garib->type == NORMAL_GARIB) {
            if (cheatActivated & 0x2000) {
                InitSpriteAnimation(&garib->sprite, &garibAnimation[3], 0);
            } else {
                InitSpriteAnimation(&garib->sprite, &garibAnimation[0], 0);
            }
        } else {
            InitSpriteAnimation(&garib->sprite, &garibAnimation[garib->type], 0);
        }
        garib->sprite.r = 255;
        garib->sprite.g = 255;
        garib->sprite.b = 255;
        garib->sprite.offsetX = -garib->sprite.tex->width / 2;
        garib->sprite.offsetY = -garib->sprite.tex->height / 2;
        if (garib->active) {
            AddSprite(&garib->sprite, NULL);
        }
        if (garib->type != EXTRA_LIFE) {
            numGaribs++;
        }
        return TRUE;
    }
    if (token == TOKEN_PICKUP) {
        PORT_COPY(&sval, data, 2);
        PORT_COPY(&sval2, data, 2);
        PORT_COPY(&sval3, data, 2);
        PORT_COPY(&tempVect, data, 12);
        if (sval != 7 && sval != 9) {
            CreateNewPickup(sval, &tempVect, sval2, sval3);
        }
        return TRUE;
    }
    return FALSE;
}

s32 ParseTokenPlatformInteraction(s16 token, u8 **data, Platform *platform) {
    f32 d[2];
    s16 buf[8]; // larger than needed to match the original stack frame
    Platform *plat;
    s32 axis;
    s32 k;
    s32 n;
    f32 dist;
    f32 ang;

    if (token == TOKEN_SPINTOMOVE) {
        if (platform->link == NULL) {
            platform->link = (PlatformLink *)JallocAlloc(sizeof(PlatformLink), 1, "Plat_MvSpn");
        }
        PORT_COPY(&platform->link->spinToMoveTag, data, 2);
        PORT_COPY(&platform->link->spinToMoveScale, data, 4);
        return TRUE;
    }
    if (token == TOKEN_MOVETOSPIN) {
        if (platform->link == NULL) {
            platform->link = (PlatformLink *)JallocAlloc(sizeof(PlatformLink), 1, "Plat_MvSpn");
        }
        PORT_COPY(&platform->link->moveToSpinTag, data, 2);
        PORT_COPY(&platform->link->moveToSpinScale, data, 4);
        PORT_COPY(&platform->link->moveToSpinDir, data, 12);
        return TRUE;
    }
    if (token == TOKEN_SPINTOSPIN) {
        if (platform->link == NULL) {
            platform->link = (PlatformLink *)JallocAlloc(sizeof(PlatformLink), 1, "Plat_MvSpn");
        }
        PORT_COPY(&platform->link->spinToSpinTag, data, 2);
        PORT_COPY(&platform->link->spinToSpinScale, data, 4);
        return TRUE;
    }
    if (token == TOKEN_PARENTTAG) {
        PORT_COPY(buf, data, 2);
        if (buf[0]) {
            if (platform->path == NULL || platform->path->numPoints == 0) {
                platform->parent = TagToFirstPlatform(buf[0]);
                if (platform->parent == platform) {
                    /* g64coopdx: a platform that is its own parent. The game walks from a platform up its parents
                       until there's none. */
                    platform->parent = NULL;
                    G64Unplayable("PARENT TAG");
                }
                if (platform->parent == NULL) {
                    PRINTF("WARNING!! No such parent tag %d for platform %d\n", buf[0], platformList.count);
                }
            } else {
                PRINTF("WARNING!! Platform %d has parenttag after first point\n", platformList.count);
            }
        }
        return TRUE;
    }
    if (token == TOKEN_MOVETARGET) {
        if (platform->link == NULL) {
            platform->link = (PlatformLink *)JallocAlloc(sizeof(PlatformLink), 1, "Plat_MvSpn");
        }
        PORT_COPY(&platform->link->tag, data, 2);
        PORT_COPY(&platform->link->vel, data, 12);
        return TRUE;
    }
    if (token == TOKEN_MOVEBYSPEED) {
        if (platform->link == NULL) {
            platform->link = (PlatformLink *)JallocAlloc(sizeof(PlatformLink), 1, "Plat_MvSpn");
        }
        PORT_COPY(&platform->link->velOffset, data, 12);
        return TRUE;
    }
    if (token == TOKEN_TAKESPIN) {
        platform->flags |= 0x40;
        if (platform->motion == NULL) {
            platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
        }
        plat = platform->parent;
        /* g64coopdx: the code below puts the two numbers off the parent's spin axis into a list of two. A parent
           whose spin has no axis gave it three. */
        if (plat != NULL && plat->motion != NULL && !plat->motion->active[0] && !plat->motion->active[1]
            && !plat->motion->active[2]) {
            G64Unplayable("TAKESPIN");
            return TRUE;
        }
        if (plat != NULL) {
            axis = 10;
            if (plat->motion != NULL) {
                *(s32 *)platform->motion->active = *(s32 *)plat->motion->active;
                for (k = 0, n = 0; k < 3; k++) {
                    (&platform->motion->rot.x)[k] += (&plat->motion->rot.x)[k];
                    platform->motion->targetRot[k] += (&plat->motion->rot.x)[k];
                    if (!plat->motion->active[k]) {
                        d[n++] = (&platform->actor.pos.x)[k] - (&plat->actor.pos.x)[k];
                    } else {
                        axis = k;
                    }
                }
                if (axis != 10) {
                    dist = sqrtf(d[0] * d[0] + d[1] * d[1]);
                    ang = atan2(d[1], d[0]);
                    if (axis == 1) {
                        ang -= plat->motion->rot.y;
                    } else {
                        ang += (&plat->motion->rot.x)[axis];
                    }
                    ang = Aabs(ang);
                    d[0] = dist * __cosf(ang);
                    d[1] = dist * __sinf(ang);
                    for (k = 0, n = 0; k < 3; k++) {
                        if (!plat->motion->active[k]) {
                            (&platform->actor.pos.x)[k] = d[n++] + (&plat->actor.pos.x)[k];
                        }
                    }
                }
            }
        }
        return TRUE;
    }
    return FALSE;
}

s32 ParseTokenBridge(s16 token, u8 **data) {
    f32 inFloat[10];
    s16 sval[8];
    s16 inChar;
    u32 ival;
    f32 x, y, z;
    f32 x2, y2, z2;
    f32 x3, y3, z3;
    Platform *platform;
    DeltaSaved saved;
    s32 k;
    s32 j;

    if (token == TOKEN_ROPEBRIDGE) {
        PORT_COPY(sval, data, 4);
        PORT_COPY(&inChar, data, 2);
        PORT_COPY(&ival, data, 4);
        PORT_COPY(tempName, data, 8);
        PORT_COPY(inFloat, data, 28);
        PORT_COPY(&x, data, 4);
        PORT_COPY(&y, data, 4);
        PORT_COPY(&z, data, 4);
        PORT_COPY(&x2, data, 4);
        PORT_COPY(&y2, data, 4);
        PORT_COPY(&z2, data, 4);
        ropeBridge[numRopeBridges].first = ropeTag;
        ropeBridge[numRopeBridges].stiffness = inFloat[0];
        ropeBridge[numRopeBridges].last = ropeTag + sval[0] - 1;
        for (k = 0; k < sval[0]; k++) {
            platform = (Platform *)JallocAlloc(sizeof(Platform), 1, "Rope_Plat");
            AddPlatform(platform);
            platform->actor.type = PLAT_ACTOR;
            InitActorStructures(&platform->actor, 0);
            FindObject(&platform->actor.inst, ival, tempName, 1);
            if (!G64_USABLE(platform->actor.inst)) {
                /* g64coopdx */
                G64Unplayable("BRIDGE OBJECT");
                return TRUE;
            }
            platform->actor.faces = (CollFace *)JallocAlloc(platform->actor.inst->obj->mesh->numFaces * sizeof(CollFace), 1, "Plat_Plane");
            platform->actor.flags = 4;
            AddActor(&platform->actor);
            platform->actor.rotQuat = zeroQuat;
            platform->actor.friction = 1.0f;
            PlatformAddPoint(platform, x + k * x2, y + k * y2, z + k * z2, 0);
            if (platform->motion == NULL) {
                platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
            } else {
                PRINTF("Plat already has spin\n");
                memclear(platform->motion, 0x98);
            }
            platform->motion->limitFlags |= 3;
            platform->motion->active[inChar] = 1;
            (&platform->motion->rot.x)[inChar] = platform->motion->baseRot = platform->motion->targetRot[inChar] = inFloat[4];
            if (inFloat[2] > 0.0f && (k == 0 || k == sval[0] - 1)) {
                platform->motion->seekTarget[inChar] = 1;
            }
            platform->flags |= 0x10;
            platform->tag = ropeTag++;
            platform->motion->damping = inFloat[1];
            platform->motion->accel = inFloat[2];
            // the conditional is written this way. GCC distributes the multiply into both arms, as in the original
            platform->motion->rotLimit = inFloat[3] + ((ropeBridge[numRopeBridges].last - k - ropeBridge[numRopeBridges].first) >= k ? (f32)k : (f32)(ropeBridge[numRopeBridges].last - k - ropeBridge[numRopeBridges].first)) * inFloat[6];
            platform->motion->maxRotVel = inFloat[5];
            platform->motion->inertia = sval[1];
            InitPlatformInfo(platform, 0.0f);
        }
        if (inFloat[6] == 0.0f) {
            ropeBridge[numRopeBridges].dampEnds = 1;
        }
        numRopeBridges++;
        return TRUE;
    }
    if (token == TOKEN_SINEBRIDGE) {
        PORT_COPY(sval, data, 4);
        PORT_COPY(&ival, data, 4);
        PORT_COPY(tempName, data, 8);
        PORT_COPY(&x, data, 4);
        PORT_COPY(&y, data, 4);
        PORT_COPY(&z, data, 4);
        PORT_COPY(&x2, data, 4);
        PORT_COPY(&y2, data, 4);
        PORT_COPY(&z2, data, 4);
        PORT_COPY(&x3, data, 4);
        PORT_COPY(&y3, data, 4);
        PORT_COPY(&z3, data, 4);
        PORT_COPY(&inFloat[0], data, 4);
        PORT_COPY(&inFloat[1], data, 4);
        for (k = 0; k < sval[0]; k++) {
            platform = (Platform *)JallocAlloc(sizeof(Platform), 1, "Sine_Plat");
            AddPlatform(platform);
            platform->actor.type = PLAT_ACTOR;
            InitActorStructures(&platform->actor, 0);
            FindObject(&platform->actor.inst, ival, tempName, 1);
            if (!G64_USABLE(platform->actor.inst)) {
                /* g64coopdx */
                G64Unplayable("BRIDGE OBJECT");
                return TRUE;
            }
            platform->actor.faces = (CollFace *)JallocAlloc(platform->actor.inst->obj->mesh->numFaces * sizeof(CollFace), 1, "Plat_Plane");
            platform->actor.flags = 4;
            AddActor(&platform->actor);
            platform->actor.rotQuat = zeroQuat;
            platform->actor.friction = 1.0f;
            PlatformAddPoint(platform, x + k * x2, y + k * y2, z + k * z2, 0);
            PlatformAddPoint(platform, x + k * x2 + x3, y + k * y2 + y3,
                             z + k * z2 + z3, 0);
            platform->maxSpeed = inFloat[0];
            platform->path->accel = inFloat[1];
            /* Each pass is one original frame of the platform's motion. */
            for (j = 0; j < k * sval[1]; j++) {
                DeltaEnterFixed(&saved);
                UpdatePlatform(platform);
                DeltaLeaveFixed(&saved);
            }
        }
        return TRUE;
    }
    if (token == TOKEN_ORBITBRIDGE) {
        PORT_COPY(&inChar, data, 2);
        PORT_COPY(sval, data, 6);
        PORT_COPY(&ival, data, 4);
        PORT_COPY(tempName, data, 8);
        PORT_COPY(&x, data, 4);
        PORT_COPY(&y, data, 4);
        PORT_COPY(&z, data, 4);
        PORT_COPY(&x2, data, 4);
        PORT_COPY(&y2, data, 4);
        PORT_COPY(&z2, data, 4);
        PORT_COPY(&x3, data, 4);
        PORT_COPY(&y3, data, 4);
        PORT_COPY(&z3, data, 4);
        PORT_COPY(&inFloat[0], data, 4);
        for (k = 0; k < sval[0]; k++) {
            platform = (Platform *)JallocAlloc(sizeof(Platform), 1, "Orbit_Plat");
            AddPlatform(platform);
            platform->actor.type = PLAT_ACTOR;
            InitActorStructures(&platform->actor, 0);
            FindObject(&platform->actor.inst, ival, tempName, 1);
            if (!G64_USABLE(platform->actor.inst)) {
                /* g64coopdx */
                G64Unplayable("BRIDGE OBJECT");
                return TRUE;
            }
            platform->actor.faces = (CollFace *)JallocAlloc(platform->actor.inst->obj->mesh->numFaces * sizeof(CollFace), 1, "Plat_Plane");
            platform->actor.flags = 4;
            AddActor(&platform->actor);
            platform->actor.rotQuat = zeroQuat;
            platform->actor.friction = 1.0f;
            platform->orbit = (PlatformOrbit *)JallocAlloc(sizeof(PlatformOrbit), 1, "Plat_Orbit");
            platform->orbit->speed = inFloat[0];
            platform->orbit->center.x = x + k * x2;
            platform->orbit->center.y = y + k * x2;
            platform->orbit->center.z = z + k * x2;
            if (sval[2] == -1) {
                platform->actor.pos.x = x + k * x2 + x3;
                platform->actor.pos.y = y + k * y2 + y3;
                platform->actor.pos.z = z + k * z2 + z3;
            } else {
                // a conditional plus buf[2] gives the original (buf[0] - i) + (buf[2] - 1) form
                j = (sval[0] - k - 1 >= k ? k : sval[0] - k - 1) + sval[2];
                platform->actor.pos.x = x + k * x2 + j * x3;
                platform->actor.pos.y = y + k * y2 + j * y3;
                platform->actor.pos.z = z + k * z2 + j * z3;
            }
            switch (inChar) {
                case 0x58:
                    platform->orbit->axis[0] = 1;
                    break;
                case 0x59:
                    platform->orbit->axis[1] = 1;
                    break;
                case 0x5A:
                    platform->orbit->axis[2] = 1;
                    break;
            }
            /* Each pass is one original frame of the platform's motion. */
            for (j = 0; j < k * sval[1]; j++) {
                DeltaEnterFixed(&saved);
                UpdatePlatform(platform);
                DeltaLeaveFixed(&saved);
            }
        }
        return TRUE;
    }
    return FALSE;
}

s32 ParseTokenPlatformFeatures(s16 token, u8 **data, Platform *platform) {
    s16 sval[8];
    PlatformTeleport *teleport;
    Platform *plat;

    if (token == TOKEN_RECALC) {
        platform->flags |= 0x20000;
        return TRUE;
    }
    if (token == TOKEN_MODGE) {
        if (spikeOrPlatformOrVent == 0x62) {
            platform->actor.inst->obj->flags |= 0x20;
        } else {
            lastLandscape->inst->obj->flags |= 0x20;
        }
        return TRUE;
    }
    if (token == TOKEN_COLL_OFFSET) {
        PORT_COPY(&offsetY, data, 4);
        return TRUE;
    }
    if (token == TOKEN_BUZZER) {
        buzzer = (Buzzer *)JallocAlloc(sizeof(Buzzer), 1, "Buzzer");
        PORT_COPY(&buzzer->tag, data, 2);
        PORT_COPY(sval, data, 4);
        if (sval[0]) {
            buzzer->plat1 = TagToFirstPlatform(sval[0]);
        }
        if (sval[1]) {
            buzzer->plat2 = TagToFirstPlatform(sval[1]);
        }
        PORT_COPY(&buzzer->flags, data, 2);
        PORT_COPY(sval, data, 8);
        buzzer->r = sval[0];
        buzzer->g = sval[1];
        buzzer->b = sval[2];
        buzzer->a = sval[3];
        PORT_COPY(&buzzer->p1, data, 12);
        PORT_COPY(&buzzer->p2, data, 12);
        PORT_COPY(&buzzer->jitter, data, 4);
        PORT_COPY(&buzzer->width, data, 4);
        if (!(buzzer->flags & 0x20)) {
            if (buzzer->plat1 != NULL) {
                ADD_VECTORS(&buzzer->mid, &buzzer->p1, &buzzer->plat1->actor.pos);
            } else {
                buzzer->mid = buzzer->p1;
            }
            if (buzzer->plat2 != NULL) {
                ADD_TO_VECTOR(&buzzer->mid, &buzzer->plat2->actor.pos);
            }
            ADD_TO_VECTOR(&buzzer->mid, &buzzer->p2);
            SCALE_VECTOR(&buzzer->mid, 0.5);
            PlayContinuousSample(&buzzer->sample, 60, 100, &buzzer->mid, 128);
            buzzer->active = 1;
        }
        buzzer->buzzing = 1;
        AddBuzzer(buzzer);
        return TRUE;
    }
    if (token == TOKEN_BUZZER_PATTERN) {
        PORT_COPY(&buzzer->onTime[buzzer->numTimes], data, 2);
        PORT_COPY(&buzzer->offTime[buzzer->numTimes], data, 2);
        if (buzzer->numTimes == 0) {
            if (buzzer->offTime[0] == -1) {
                buzzer->buzzing = 1;
            } else {
                buzzer->buzzing = 0;
                StopContinuousSample(&buzzer->sample);
            }
            buzzer->timer = buzzer->onTime[0];
        }
        buzzer->numTimes++;
        return TRUE;
    }
    if (token == TOKEN_SPARKLY) {
        PORT_COPY(sval, data, 2);
        if (spikeOrPlatformOrVent == 0x92) {
            lastLandscape->sparkleRate = sval[0];
        } else if (spikeOrPlatformOrVent == 0x62) {
            platform->actor.sparkleRate = sval[0];
        }
        return TRUE;
    }
    if (token == TOKEN_NOCAMCOLLIDE) {
        if (spikeOrPlatformOrVent == 0x92) {
            lastLandscape->flags |= 0x20000000;
        } else if (spikeOrPlatformOrVent == 0x62) {
            platform->actor.flags |= 0x20000000;
        }
        return TRUE;
    }
    if (token == TOKEN_EXITDOOR) {
        PORT_COPY(&sval[0], data, 2);
        PORT_COPY(&sval[1], data, 2);
        platform->exitType = sval[0];
        if (sval[1] == 0) {
            platform->actor.alpha = 0;
            platform->flags |= 4;
            JallocFree(&platform->actor.faces);
        }
        return TRUE;
    }
    if (token == TOKEN_CATAPULT) {
        platform->catapult = (PlatformCatapult *)JallocAlloc(sizeof(PlatformCatapult), 1, "Plat_Cat");
        if (platform->motion == NULL) {
            platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
            platform->motion->active[0] = 1;
        } else {
            PRINTF("Plat already has spin\n");
            memclear(platform->motion, 0x98);
        }
        platform->motion->damping = 1.0f;
        PORT_COPY(&platform->catapult->launchDelay, data, 2);
        PORT_COPY(&platform->catapult->holdPos, data, 12);
        PORT_COPY(&platform->catapult->launchSpeed, data, 4);
        PORT_COPY(&platform->catapult->launchVelY, data, 4);
        PORT_COPY(&platform->catapult->armRotVel, data, 4);
        platform->catapult->active = 1;
        return TRUE;
    }
    if (token == TOKEN_CONVEYOR) {
        platform->flags |= 0x200;
        PORT_COPY(&platform->conveyorVel, data, 12);
        return TRUE;
    }
    if (token == TOKEN_CURRENT) {
        platform->flags |= 0x200;
        PORT_COPY(&platform->conveyorVel, data, 12);
        PORT_COPY(&platform->pullSpeed, data, 4);
        return TRUE;
    }
    if (token == TOKEN_TELEPORT) {
        PORT_COPY(sval, data, 4);
        plat = TagToFirstPlatform(sval[1]);
        if (plat != NULL || sval[1] == 0) {
            teleport = (PlatformTeleport *)JallocAlloc(sizeof(PlatformTeleport), 1, "Plat_Tele");
            if (sval[1]) {
                teleport->target = plat;
            }
            PORT_COPY(&teleport->shrinkTime, data, 2);
            PORT_COPY(&teleport->growTime, data, 2);
            PORT_COPY(&teleport->pos, data, 12);
            teleport->active = 1;
            teleport->flags = sval[0];
            platform->teleport = teleport;
        } else {
            PRINTF("WARNING!! Platform %d cannot TELEPORT - no such target tag %d\n", platformList.count, sval[1]);
        }
        return TRUE;
    }
    if (token == TOKEN_FAN) {
        platform->fan = (Fan *)JallocAlloc(sizeof(Fan), 1, "Plat_Fan");
        PORT_COPY(&platform->fan->on, data, 2);
        PORT_COPY(&platform->fan->dir, data, 12);
        PORT_COPY(&platform->fan->strength, data, 4);
        PORT_COPY(&platform->fan->spread, data, 4);
        PORT_COPY(&platform->fan->blend, data, 4);
        PORT_COPY(&platform->fan->length, data, 4);
        return TRUE;
    }
    if (token == TOKEN_MAGNET) {
        platform->fan = (Fan *)JallocAlloc(sizeof(Fan), 1, "Plat_Magnet");
        PORT_COPY(&platform->fan->on, data, 2);
        PORT_COPY(&platform->fan->dir, data, 12);
        PORT_COPY(&platform->fan->strength, data, 4);
        PORT_COPY(&platform->fan->spread, data, 4);
        PORT_COPY(&platform->fan->blend, data, 4);
        PORT_COPY(&platform->fan->length, data, 4);
        if (platform->fan->on) {
            platform->actor.flags |= 0x400;
        }
        return TRUE;
    }
    if (token == TOKEN_RESTART) {
        platform->restartGate = (PlatformRestartGate *)JallocAlloc(sizeof(PlatformRestartGate), 1, "Plat_Rest");
        PORT_COPY(sval, data, 2);
        platform->restartGate->groundShadow = sval[0];
        PORT_COPY(&platform->restartGate->yaw, data, 4);
        if (numRestartGates == 0 || saveSlot[currentSaveSlot].difficultyLevel != DIFFICULTY_HARD) {
            platform->restartGate->untouched = 1;
            platform->restartGate->targetScale = 1.0f;
        }
        if (++numRestartGates == 1) {
            if (gameInfo.level >= 0 && gameInfo.level < 8) {
                switch ((s8)(gameInfo.prevWorld - 1)) {
                    case 0:
                        platform->actor.pos.x = 0.0f;
                        platform->actor.pos.y = 0.0f;
                        platform->actor.pos.z = 1253.0f;
                        platform->restartGate->yaw = Aabs(PI);
                        break;
                    case 1:
                        platform->actor.pos.x = -1086.0f;
                        platform->actor.pos.y = 0.0f;
                        platform->actor.pos.z = 630.0f;
                        platform->restartGate->yaw = Aabs(8.341593f);
                        break;
                    case 2:
                        platform->actor.pos.x = 1117.0f;
                        platform->actor.pos.y = 0.0f;
                        platform->actor.pos.z = 636.0f;
                        platform->restartGate->yaw = Aabs(4.2715926f);
                        break;
                    case 3:
                        platform->actor.pos.x = -1092.0f;
                        platform->actor.pos.y = 0.0f;
                        platform->actor.pos.z = -623.0f;
                        platform->restartGate->yaw = Aabs(7.341593f);
                        break;
                    case 4:
                        platform->actor.pos.x = 1110.0f;
                        platform->actor.pos.y = 0.0f;
                        platform->actor.pos.z = -631.0f;
                        platform->restartGate->yaw = Aabs(5.2315927f);
                        break;
                    case 5:
                        platform->actor.pos.x = -10.0f;
                        platform->actor.pos.y = 0.0f;
                        platform->actor.pos.z = -1250.0f;
                        platform->restartGate->yaw = Aabs(6.301593f);
                        break;
                }
            }
            handControl.checkpoint = platform;
            platform->restartGate->cameraPos.x = 0.0f;
            if (gameInfo.level == SPACEBONUS) {
                platform->restartGate->cameraPos.y = 0.0f;
            } else {
                platform->restartGate->cameraPos.y = 195.0f;
            }
            platform->restartGate->cameraPos.z = 169.0f;
            RotateVector2D(&platform->restartGate->cameraPos, &platform->restartGate->cameraPos, platform->restartGate->yaw);
            ADD_TO_VECTOR(&platform->restartGate->cameraPos, &platform->actor.pos);
            platform->restartGate->restartTimer = 65;
            camera.pos = platform->restartGate->cameraPos;
            platform->restartGate->untouched = 0;
        }
        return TRUE;
    }
    if (token == TOKEN_CRUMBLE) {
        platform->crumble = (PlatformCrumble *)JallocAlloc(sizeof(PlatformCrumble), 1, "Plat_Crumb");
        PORT_COPY(&platform->crumble->shakeTime, data, 2);
        PORT_COPY(&platform->crumble->fallTime, data, 2);
        PORT_COPY(&platform->crumble->gravity, data, 4);
        platform->crumble->origPos = platform->actor.pos;
        return TRUE;
    }
    if (token == TOKEN_CRUMBLE_SOUND) {
        PORT_COPY(sval, data, 6);
        platform->crumble->sample.id = sval[0];
        platform->crumble->sample.volume = sval[1];
        platform->crumble->sample.baseVolume = sval[1];
        platform->crumble->sample.pitch = sval[2];
        return TRUE;
    }
    if (token == TOKEN_BOUNCE) {
        PORT_COPY(sval, data, 2);
        if (sval[0] & 1) {
            platform->bounceAxis[0] = 1;
        }
        if (sval[0] & 2) {
            platform->bounceAxis[1] = 1;
        }
        if (sval[0] & 4) {
            platform->bounceAxis[2] = 1;
        }
        PORT_COPY(&platform->bounce, data, 4);
        return TRUE;
    }
    if (token == TOKEN_ELECTRIC) {
        PORT_COPY(sval, data, 2);
        if (sval[0]) {
            platform->flags |= 0x4000;
        }
        platform->flags |= 8;
        return TRUE;
    }
    if (token == TOKEN_PUSH) {
        platform->push = (PlatformPush *)JallocAlloc(sizeof(PlatformPush), 1, "Plat_Push");
        PORT_COPY(sval, data, 2);
        if (sval[0] & 1) {
            platform->push->axis[0] = 1;
        }
        if (sval[0] & 2) {
            platform->push->axis[1] = 1;
        }
        if (sval[0] & 4) {
            platform->push->axis[2] = 1;
        }
        PORT_COPY(&platform->push->mass, data, 4);
        PORT_COPY(&platform->actor.friction, data, 4);
        PORT_COPY(&platform->maxSpeed, data, 4);
        return TRUE;
    }
    if (token == TOKEN_CONFINE) {
        platform->confine = (PlatformConfine *)JallocAlloc(sizeof(PlatformConfine), 1, "Plat_Conf");
        PORT_COPY(platform->confine->min, data, 12);
        PORT_COPY(platform->confine->size, data, 12);
        return TRUE;
    }
    return FALSE;
}

s32 ParseTokenPlatformOrbit(s16 token, u8 **data, Platform *platform) {
    s16 sval[8];
    f32 d[2];
    s32 i;
    s32 n;

    if (token == TOKEN_ORBIT_SOUND) {
        PORT_COPY(sval, data, 6);
        platform->orbit->sample.id = sval[0];
        platform->orbit->sample.volume = sval[1];
        platform->orbit->sample.baseVolume = sval[1];
        platform->orbit->sample.pitch = sval[2];
        return TRUE;
    }
    if (token == TOKEN_ORBIT_STOP_SOUND) {
        PORT_COPY(sval, data, 6);
        platform->orbit->stopSampleId = sval[0];
        platform->orbit->stopSampleVolume = sval[1];
        platform->orbit->stopSamplePitch = sval[2];
        return TRUE;
    }
    if (token == TOKEN_ORBIT) {
        platform->orbit = (PlatformOrbit *)JallocAlloc(sizeof(PlatformOrbit), 1, "Plat_Orbit");
        PORT_COPY(sval, data, 2);
        platform->orbit->axis[sval[0]] = 1;
        if (platform->path == NULL || platform->path->numPoints < 2) {
            PORT_COPY(&platform->orbit->center, data, 12);
            PORT_COPY(&platform->orbit->speed, data, 4);
        } else {
            PRINTF("WARNING!! Platform %d cannot orbit - more than one point specified\n", platformList.count);
        }
        for (i = 0, n = 0; i < 3; i++) {
            if (!platform->orbit->axis[i]) {
                d[n++] = (&platform->actor.pos.x)[i] - (&platform->orbit->center.x)[i];
            }
        }
        sqrtf(d[0] * d[0] + d[1] * d[1]); // result unused; the original still makes the call
        platform->orbit->angle = platform->orbit->startAngle = atan2(d[1], d[0]);
        return TRUE;
    }
    if (token == TOKEN_ORBITPAUSE) {
        if (platform->orbit->flip == 0.0f) {
            PORT_COPY(&platform->orbit->pause, data, 2);
            PORT_COPY(sval, data, 2);
            platform->orbit->pauseType = sval[0];
            platform->orbit->pauseIndex = (platform->orbit->pauseType - 1 >= 2) ? 1 : platform->orbit->pauseType - 1;
        } else {
            PRINTF("WARNING!! Platform %d cannot ORBITPAUSE - ORBITFLIP already specified\n", platformList.count);
        }
        return TRUE;
    }
    if (token == TOKEN_ORBITFLIP) {
        if (platform->orbit->pauseType == 0) {
            PORT_COPY(&platform->orbit->pause, data, 2);
            PORT_COPY(&platform->orbit->flip, data, 4);
        } else {
            PRINTF("WARNING!! Platform %d cannot ORBITFLIP - ORBITPAUSE already specified\n", platformList.count);
        }
        return TRUE;
    }
    return FALSE;
}

s32 ParseTokenPlatformSpin(s16 token, u8 **data, Platform *platform) {
    f32 inFloat[10];
    s16 sval[8];
    Vec3 tempVect;
    Vec3 tempVect2;
    f32 x;
    f32 y;
    f32 z;
    f32 x2;
    s32 i;
    s32 j;

    if (token == TOKEN_SPIN_SOUND) {
        PORT_COPY(sval, data, 6);
        platform->motion->sample.id = sval[0];
        platform->motion->sample.volume = sval[1];
        platform->motion->sample.baseVolume = sval[1];
        platform->motion->sample.pitch = sval[2];
        return TRUE;
    }
    if (token == TOKEN_SPIN_STOP_SOUND) {
        PORT_COPY(sval, data, 6);
        platform->motion->stopSampleId = sval[0];
        platform->motion->stopSampleVolume = sval[1];
        platform->motion->stopSamplePitch = sval[2];
        return TRUE;
    }
    if (token == TOKEN_TILTY) {
        if (platform->motion == NULL) {
            platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
        } else {
            PRINTF("Plat already has spin\n");
            memclear(platform->motion, 0x98);
        }
        PORT_COPY(&platform->motion->damping, data, 4);
        PORT_COPY(&platform->motion->inertia, data, 4);
        PORT_COPY(&platform->motion->accel, data, 4);
        PORT_COPY(&platform->motion->rotLimit, data, 4);
        platform->actor.flags |= 0x4000;
        platform->flags |= 0x10000;
        return TRUE;
    }
    if (token == TOKEN_SPINPAUSE) {
        PORT_COPY(sval, data, 4);
        if (platform->motion->flip == 0.0f) {
            platform->motion->pauseType = sval[0];
            platform->motion->pause = sval[1];
            platform->motion->pauseIndex = (platform->motion->pauseType - 1 >= 2) ? 1 : platform->motion->pauseType - 1;
        } else {
            PRINTF("WARNING!! Platform %d cannot SPINPAUSE - SPINFLIP already specified\n", platformList.count);
        }
        return TRUE;
    }
    if (token == TOKEN_SPINFLIP) {
        if (platform->motion->pauseType == 0) {
            PORT_COPY(&platform->motion->pause, data, 2);
            PORT_COPY(&platform->motion->flip, data, 4);
        } else {
            PRINTF("WARNING!! Platform %d cannot SPINFLIP - SPINPAUSE already specified\n", platformList.count);
        }
        return TRUE;
    }
    if (token == TOKEN_MAXROT) {
        PORT_COPY(&platform->motion->rotLimit, data, 4);
        return TRUE;
    }
    if (token == TOKEN_SPIN) {
        if (platform->motion == NULL) {
            platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
        } else {
            PRINTF("Plat already has spin\n");
            memclear(platform->motion, 0x98);
        }
        PORT_COPY(sval, data, 2);
        platform->motion->active[sval[0]] = 1;
        PORT_COPY(&(&platform->motion->rot.x)[sval[0]], data, 4);
        platform->motion->baseRot = (&platform->motion->rot.x)[sval[0]];
        PORT_COPY(&platform->motion->speed, data, 4);
        platform->motion->damping = 1.0f;
        return TRUE;
    }
    if (token == TOKEN_SEESAW) {
        if (platform->motion == NULL) {
            platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
        } else {
            PRINTF("Plat already has spin\n");
            memclear(platform->motion, 0x98);
        }
        PORT_COPY(sval, data, 2);
        PORT_COPY(&x, data, 4);
        PORT_COPY(&y, data, 4);
        PORT_COPY(&z, data, 4);
        PORT_COPY(&x2, data, 4);
        PORT_COPY(inFloat, data, 4);
        PORT_COPY(&sval[1], data, 2);
        platform->motion->active[sval[0]] = 1;
        (&platform->motion->rot.x)[sval[0]] = platform->motion->baseRot = platform->motion->targetRot[sval[0]] = z;
        if (x > 0.0f) {
            platform->motion->seekTarget[sval[0]] = 1;
        }
        platform->flags |= 0x10;
        platform->motion->damping = inFloat[0];
        platform->motion->accel = x;
        platform->motion->rotLimit = y;
        platform->motion->maxRotVel = x2;
        platform->motion->inertia = sval[1];
        platform->motion->limitFlags |= 3;
        return TRUE;
    }
    if (token == TOKEN_TOPPLE) {
        if (platform->motion == NULL) {
            platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
        } else {
            PRINTF("Plat already has spin\n");
            memclear(platform->motion, 0x98);
        }
        PORT_COPY(sval, data, 2);
        PORT_COPY(&x, data, 4);
        PORT_COPY(&platform->motion->rotLimit, data, 4);
        PORT_COPY(&platform->motion->tipAngle, data, 4);
        PORT_COPY(&platform->motion->maxRotVel, data, 4);
        PORT_COPY(&platform->motion->damping, data, 4);
        PORT_COPY(&platform->motion->inertia, data, 4);
        PORT_COPY(&platform->motion->limitFlags, data, 2);
        platform->motion->active[sval[0]] = 1;
        if (x > 0.0f) {
            platform->motion->seekTarget[sval[0]] = 1;
        }
        platform->flags |= 0x10;
        platform->motion->accel = x;
        return TRUE;
    }
    if (token == TOKEN_LOOKATHAND) {
        if (platform != NULL) {
            if (platform->motion == NULL) {
                platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
            } else {
                PRINTF("Plat already has spin\n");
                memclear(platform->motion, 0x98);
            }
            platform->motion->active[1] = 1;
            PORT_COPY(&platform->motion->damping, data, 4);
            platform->flags |= 0x400;
            PORT_COPY(&platform->motion->accel, data, 4);
            platform->motion->seekTarget[1] = 1;
        } else {
            PRINTF("WARNING!! Cannot have LOOKATHAND without PLATFORM\n");
        }
        return TRUE;
    }
    if (token == TOKEN_LOOKATBALL) {
        if (platform != NULL) {
            if (platform->motion == NULL) {
                platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
            } else {
                PRINTF("Plat already has spin\n");
                memclear(platform->motion, 0x98);
            }
            platform->motion->active[1] = 1;
            PORT_COPY(&platform->motion->damping, data, 4);
            platform->flags |= 0x800;
            PORT_COPY(&platform->motion->accel, data, 4);
            platform->motion->seekTarget[1] = 1;
        } else {
            PRINTF("WARNING!! Cannot have LOOKATBALL without PLATFORM\n");
        }
        return TRUE;
    }
    if (token == TOKEN_PENDULUM) {
        if (platform->motion == NULL) {
            platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
        } else {
            PRINTF("Plat already has spin\n");
            memclear(platform->motion, 0x98);
        }
        PORT_COPY(sval, data, 2);
        platform->motion->active[sval[0]] = 1;
        PORT_COPY(&(&platform->motion->rot.x)[sval[0]], data, 4);
        platform->motion->baseRot = (&platform->motion->rot.x)[sval[0]];
        PORT_COPY(&platform->motion->pendulumLength, data, 4);
        platform->motion->damping = 1.0f;
        PORT_COPY(inFloat, data, 4);
        PORT_COPY(&sval[1], data, 2);
        for (i = 0; i < sval[1]; i++) {
            for (j = 0; j < 3; j++) {
                platform->motion->rotVel[j] -= FindShortestAngleSigned((&platform->motion->rot.x)[j], 0.0f) / platform->motion->pendulumLength;
                (&platform->motion->rot.x)[j] += platform->motion->rotVel[j];
                (&platform->motion->rot.x)[j] = Aabs((&platform->motion->rot.x)[j]);
                if (ABS(platform->motion->rotVel[j]) <= 0.0005) {
                    platform->motion->rotVel[j] = 0.0f;
                }
            }
        }
        tempVect.x = 0.0f;
        tempVect.y = -platform->extent.y;
        tempVect.z = 0.0f;
        RotateVector2DXYZ(&tempVect, &tempVect, platform->motion->baseRot, sval[0]);
        tempVect2 = tempVect;
        SCALE_VECTOR(&tempVect2, 0.82);
        ADD_TO_VECTOR(&tempVect, &platform->actor.pos);
        ADD_TO_VECTOR(&tempVect2, &platform->actor.pos);
        if (inFloat[0] != 0.0f) {
            platform->blur = (PlatformBlur *)JallocAlloc(sizeof(PlatformBlur), 1, "Blur");
            platform->blur->innerScale = inFloat[0];
            AddBlur(&platform->blur->blur);
            StartBlurFX(&platform->blur->blur, &tempVect, &tempVect2, 255, 0, 20, 20);
            platform->blur->blur.idleCount = 255;
        }
        return TRUE;
    }
    if (token == TOKEN_SYMMETRY) {
        PORT_COPY(&platform->motion->snapCount, data, 2);
        return TRUE;
    }
    return FALSE;
}

s32 ParseTokenPlatformPath(s16 token, u8 **data, Platform *platform) {
    s16 sval[8];
    f32 inFloat[5];

    if (token == TOKEN_MOVE_SOUND) {
        PORT_COPY(sval, data, 6);
        platform->sample.id = sval[0];
        platform->sample.volume = sval[1];
        platform->sample.baseVolume = sval[1];
        platform->sample.pitch = sval[2];
        return TRUE;
    }
    if (token == TOKEN_STOP_SOUND) {
        PORT_COPY(sval, data, 6);
        platform->path->points[platform->path->numPoints - 1]->sampleId = sval[0];
        platform->path->points[platform->path->numPoints - 1]->sampleVolume = sval[1];
        platform->path->points[platform->path->numPoints - 1]->samplePitch = sval[2];
        return TRUE;
    }
    if (token == TOKEN_LOOKATPOINT) {
        if (platform != NULL) {
            if (platform->motion == NULL) {
                platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
            } else {
                PRINTF("Plat already has spin\n");
                memclear(platform->motion, 0x98);
            }
            PORT_COPY(&platform->motion->damping, data, 4);
            PORT_COPY(&platform->motion->accel, data, 4);
            platform->flags |= 0x1000;
            platform->motion->seekTarget[1] = 1;
            platform->motion->active[1] = 1;
            platform->motion->targetRot[1] = platform->motion->rot.y = Aabs(atan2(
                platform->path->points[0]->pos.x - platform->path->points[1]->pos.x,
                platform->path->points[0]->pos.z - platform->path->points[1]->pos.z));
        } else {
            PRINTF("WARNING!! Cannot have LOOKATPOINT without PLATFORM\n");
        }
        return TRUE;
    }
    if (token == TOKEN_GOFORWARDS) {
        if (platform != NULL) {
            if (platform->motion == NULL) {
                platform->motion = (PlatformMotion *)JallocAlloc(0x98, 1, "Plat_Spin");
            } else {
                PRINTF("Plat already has spin\n");
                memclear(platform->motion, 0x98);
            }
            PORT_COPY(&platform->motion->damping, data, 4);
            PORT_COPY(&platform->motion->accel, data, 4);
            PORT_COPY(&platform->actor.friction, data, 4);
            PORT_COPY(&platform->motion->bankScale, data, 4);
            if (platform->motion->bankScale != 0.0f) {
                platform->motion->seekTarget[2] = 1;
            }
            platform->flags |= 0x3000;
            platform->motion->seekTarget[1] = 1;
            platform->motion->seekTarget[0] = 1;
            platform->motion->active[1] = 1;
            platform->motion->targetRot[1] = platform->motion->rot.y = Aabs(atan2(
                platform->path->points[0]->pos.x - platform->path->points[1]->pos.x,
                platform->path->points[0]->pos.z - platform->path->points[1]->pos.z));
        } else {
            PRINTF("WARNING!! Cannot have GOFORWARDS without PLATFORM\n");
        }
        return TRUE;
    }
    if (token == TOKEN_POS) {
        PORT_COPY(&platform->actor.pos, data, 12);
        SetPlatformPos(platform, &platform->actor.pos, offsetY);
        return TRUE;
    }
    if (token == TOKEN_POINT) {
        PORT_COPY(sval, data, 2);
        PORT_COPY(inFloat, data, 12);
        PlatformAddPoint(platform, inFloat[0], inFloat[1], inFloat[2], sval[0]);
        return TRUE;
    }
    if (token == TOKEN_STARTPOINT) {
        PORT_COPY(sval, data, 2);
        platform->path->current = sval[0];
        platform->path->target = sval[0];
        platform->actor.pos = platform->path->points[sval[0]]->pos;
        platform->actor.prevPos = platform->actor.pos;
        platform->path->moving = platform->path->points[sval[0]]->time;
        return TRUE;
    }
    if (token == TOKEN_SPEED) {
        PORT_COPY(&platform->maxSpeed, data, 4);
        return TRUE;
    }
    if (token == TOKEN_ACCEL) {
        if (platform->path == NULL) {
            platform->path = (PlatformPath *)JallocAlloc(sizeof(PlatformPath), 1, "Plat_Path");
        }
        PORT_COPY(&platform->path->accel, data, 4);
        return TRUE;
    }
    return FALSE;
}

s32 ParseTokenPlatformGeneric(s16 token, u8 **data, Platform *platform) {
    s16 sval[8];
    Spike *spike;
    DeltaSaved saved;
    s32 i;

    if (token == TOKEN_ANIMATE_PLATFORM) {
        if (platform->actor.inst != NULL && platform->actor.inst->anim != NULL) {
            platform->actor.anim = (AnimState *)JallocAlloc(0x50, 1, "PlatAnim");
            InitActorAnim(&platform->actor);
        }
        AnimateActor(&platform->actor, 0, 1, 0, 0.0f);
    }
    if (token == TOKEN_FLOATS) {
        platform->actor.flags |= 0x200000;
        return TRUE;
    }
    if (token == TOKEN_HEADSTART) {
        PORT_COPY(sval, data, 2);
        /* Each pass is one original frame of the platform's or the vent's motion. */
        if (spikeOrPlatformOrVent == 0x62) {
            for (i = 0; i < sval[0]; i++) {
                DeltaEnterFixed(&saved);
                UpdatePlatform(platform);
                DeltaLeaveFixed(&saved);
            }
        } else if (spikeOrPlatformOrVent == 0xA2) {
            for (i = 0; i < sval[0]; i++) {
                DeltaEnterFixed(&saved);
                UpdateVent(lastVent);
                DeltaLeaveFixed(&saved);
            }
        }
        return TRUE;
    }
    if (token == TOKEN_NOCOLLISION) {
        platform->flags |= 4;
        JallocFree(&platform->actor.faces);
        return TRUE;
    }
    if (token == TOKEN_DESTRUCTIBLE) {
        platform->destruct = (PlatformDestruct *)JallocAlloc(sizeof(PlatformDestruct), 1, "Plat_Dest");
        PORT_COPY(sval, data, 2);
        if (sval[0] & 1) {
            platform->flags |= 0x100;
        }
        if (sval[0] & 2) {
            platform->flags |= 0x40000;
        }
        if (sval[0] & 4) {
            platform->flags |= 0x80000;
        }
        PORT_COPY(&platform->destruct->numDebris, data, 4);
        PORT_COPY(&platform->destruct->inst, data, 4);
        PORT_COPY(tempName, data, 8);
        {
            /* g64coopdx: the pieces a broken platform leaves are drawn with this object, and the game made as many
               as the file said. An object the level's banks don't hold, or more pieces than G64_DEBRIS_MAX, mark
               the level as one that can't be played. An id of 0 means no object, as in the game's own levels. */
            u32 debrisId;

            memcpy(&debrisId, &platform->destruct->inst, 4);
            FindObject(&platform->destruct->inst, debrisId, tempName, 1);
            if ((debrisId != 0 && !G64_USABLE(platform->destruct->inst)) || platform->destruct->numDebris < 0
                || platform->destruct->numDebris > G64_DEBRIS_MAX) {
                G64Unplayable("DEBRIS");
                platform->destruct->inst = 0;
                platform->destruct->numDebris = 0;
            }
        }
        return TRUE;
    }
    if (token == TOKEN_DESTROY_SOUND) {
        PORT_COPY(sval, data, 6);
        platform->destruct->sampleId = sval[0];
        platform->destruct->sampleVolume = sval[1];
        platform->destruct->samplePitch = sval[2];
        return TRUE;
    }
    if (token == TOKEN_GRAVITY) {
        platform->actor.flags |= 1;
        return TRUE;
    }
    if (token == TOKEN_REVERSING) {
        platform->flags |= 0x20;
        return TRUE;
    }
    if (token == TOKEN_TERRAIN) {
        PORT_COPY(sval, data, 2);
        if (spikeOrPlatformOrVent == 0x62) {
            SetPlatformTerrain(platform, sval[0]);
        } else {
            lastLandscape->lifeTimer = sval[0];
        }
        return TRUE;
    }
    if (token == TOKEN_TAG) {
        PORT_COPY(&platform->tag, data, 2);
        return TRUE;
    }
    if (token == TOKEN_SPIKE) {
        spike = (Spike *)JallocAlloc(sizeof(Spike), 1, "spike");
        spike->platform = platform;
        platform->flags |= 4;
        spike->next = NULL;
        JallocFree(&platform->actor.faces);
        AddSpike(spike);
    }
    if (token == TOKEN_SCALE) {
        if (platform->path == NULL || platform->path->numPoints == 0) {
            PORT_COPY(&platform->actor.scale, data, 12);
        } else {
            PRINTF("WARNING!! Platform %d has scale after first point\n", platformList.count);
        }
        return TRUE;
    }
    if (token == TOKEN_STRETCH) {
        platform->scale = (PlatformScale *)JallocAlloc(0x28, 1, "Plat_Str");
        PORT_COPY(platform->scale->max, data, 12);
        PORT_COPY(&platform->scale->time, data, 2);
        PORT_COPY(&platform->scale->repeat, data, 2);
        platform->scale->count = 1;
        return TRUE;
    }
    return FALSE;
}

INCLUDE_ASM("asm/nonmatchings/parse", pad_80188F88);

INCLUDE_RODATA("asm/nonmatchings/parse", pad_801094E8);

PORT_C_END
