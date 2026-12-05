PORT_C_BEGIN
#include "common.h"
#include "ident.h"
#include "puzzle.h"
#include "maths.h"
#include "macros.h"
#include "actor.h"
#include "platform.h"
#include "collect.h"
#include "hand.h"
#include "camera.h"
#include "vent.h"
#include "buzzer.h"
#include "wind.h"
#include "water.h"
#include "ambient.h"
#include "overlay.h"
#include "game.h"
#include "cameo.h"
#include "sound.h"
#include "texture.h"
#include "debris.h"
#include "jalloc.h"
#include "quake.h"
#include "enemy.h"
#include "delta.h"
#include "porthooks.h"
#include "g64players.h"

extern s8 disableZoom;

// PuzzleEvaluateCondition's case 22 and ReachedConfineLimit (case 23) index the vectors as arrays: the ROM's
// addresses are an ARRAY_REF's (base + idx * 4)
typedef struct {
    f32 v[3];
} Vec3Arr;

extern Vec3 puzzleCamVect;
extern s32 puzzleFrameNum;
extern s32 levelCamDistance;
extern s32 levelCamHeight;
extern s32 frameCount;
extern f32 gravity;
extern s32 controlMethod;
extern s32 ballStatic;
extern Fog originalFog;
extern s16 farPlaneDist;
extern Vec3 zero;
s32 G64ForgeEnemyDeleted(s32 index);
Platform *TagToFirstPlatform(s32 tag);
void AddAmbientSfxAtPoint(s32 num, s32 volume, Vec3 *pos, s16 radius, u16 freq, s16 randFreq, u16 onTime, s16 platTag,
                          u16 tag, f32 range);
void DropGaribs(s32 groupTag, f32 Yval);
void FlashScreen(u8 r, u8 g, u8 b, s16 fadeVal, s16 fadeStep);
void NMEGetNewInstruction(Enemy *enemy, s32 instructionNum, s32 overrideConditions);
Collectable *CreateNewPickup(s32 type, Vec3 *pos, s16 time, s16 duration);

/* The JUST_ conditions find an edge: a change from one original frame to the next. The game finds it by comparing
   an actor's platform fields with its prev fields (prevPlatform, prevContactPlatform), and a confined platform's
   position with its prevPos or platPrevPos. The prev fields hold the previous update, which is one frame ago only in
   a whole frame. In every update, CheckPuzzles first records the edges that the game's fields show: the platforms
   that the glove, the ball and each enemy came onto, left, began to touch or stopped touching, and the confine
   limits that each confined platform reached. In a tick that is not a whole frame, the conditions test these
   records. They cover every update since the previous tick. An edge that is gone again by the tick still counts,
   as it would on the N64. The tick then clears the records. */

/* The game has room for 30 enemies. */
#define NUM_EDGE_ENEMIES 30
/* The platforms that one actor came onto, or left, in one frame window: one or two in practice. */
#define NUM_EDGE_PLATFORMS 4
/* The confined platforms that reached a limit in one frame window. No level has more than 3 confined platforms. */
#define NUM_EDGE_CONFINED 16

typedef struct PlatformEdges {
    PTR32(Platform) entered[NUM_EDGE_PLATFORMS];
    PTR32(Platform) left[NUM_EDGE_PLATFORMS];
} PlatformEdges;

typedef struct ActorEdges {
    PlatformEdges on;      /* obj->platform: the platform the actor stands on */
    PlatformEdges touched; /* obj->contactPlatform: the platform the actor touches */
} ActorEdges;

typedef struct ConfinedEdges {
    PTR32(Platform) platform;
    s32 limits; /* bit n: the platform reached confine limit n, the value of a JUST_CONFINED condition */
} ConfinedEdges;

static ActorEdges handEdges;
static ActorEdges ballEdges;
static ActorEdges enemyEdges[NUM_EDGE_ENEMIES];
static ConfinedEdges confinedEdges[NUM_EDGE_CONFINED];
static s32 numConfinedEdges;

static void ClearPuzzleEdges(void) {
    static const ActorEdges noEdges = {};
    s32 j;

    handEdges = ballEdges = noEdges;
    for (j = 0; j < NUM_EDGE_ENEMIES; j++) {
        enemyEdges[j] = noEdges;
    }
    numConfinedEdges = 0;
}

static void AddEdgePlatform(PTR32(Platform) *list, Platform *platform) {
    s32 j;

    if (platform == NULL) {
        return;
    }
    for (j = 0; j < NUM_EDGE_PLATFORMS; j++) {
        if (list[j] == platform) {
            return;
        }
        if (list[j] == NULL) {
            list[j] = platform;
            return;
        }
    }
}

static s32 HasEdgePlatform(PTR32(Platform) *list, Platform *platform) {
    s32 j;

    for (j = 0; j < NUM_EDGE_PLATFORMS; j++) {
        if (list[j] == platform) {
            return TRUE;
        }
    }
    return FALSE;
}

static void RecordPlatformEdge(PlatformEdges *edges, Platform *prev, Platform *cur) {
    if (prev != cur) {
        AddEdgePlatform(edges->entered, cur);
        AddEdgePlatform(edges->left, prev);
    }
}

static void RecordActorEdges(ActorEdges *edges, ActorObject *obj) {
    if (obj != NULL) {
        RecordPlatformEdge(&edges->on, obj->prevPlatform, obj->platform);
        RecordPlatformEdge(&edges->touched, obj->prevContactPlatform, obj->contactPlatform);
    }
}

/* The records of enemy j, or NULL past the end of the table. */
static PlatformEdges *EnemyEdges(s32 j, s32 touched) {
    if (j >= NUM_EDGE_ENEMIES) {
        return NULL;
    }
    return touched ? &enemyEdges[j].touched : &enemyEdges[j].on;
}

/* In a whole frame the previous update was the previous tick: the game's prev fields are one frame old. */
static s32 PuzzleWholeFrame(void) {
    return deltaNewFrame && deltaTick;
}

/* TRUE when the actor came onto, or began to touch, platform in this original frame. prev and cur are the game's
   fields; edges holds the records. */
static s32 JustArrived(PlatformEdges *edges, Platform *prev, Platform *cur, Platform *platform) {
    /* g64coopdx: the records are the first player's; another player swapped in uses the fields. */
    if (PuzzleWholeFrame() || edges == NULL || G64PuzzleInSlot()) {
        return cur == platform && prev != platform;
    }
    return HasEdgePlatform(edges->entered, platform);
}

/* TRUE when the actor left, or stopped touching, platform in this original frame. */
static s32 JustLeft(PlatformEdges *edges, Platform *prev, Platform *cur, Platform *platform) {
    if (PuzzleWholeFrame() || edges == NULL || G64PuzzleInSlot()) {
        return prev == platform && cur != platform;
    }
    return HasEdgePlatform(edges->left, platform);
}

/* The game's JUST_CONFINED test on the latest update: TRUE when the platform is at confine limit idx and was not
   at it in the previous update. Limits 0 to 2 are the minimum on x, y and z, and 3 to 5 the maximum. */
static s32 ReachedConfineLimit(Platform *platPtr, s32 idx) {
    if (idx < 3) {
        if (platPtr->parent != NULL) {
            if (ABS(((Vec3Arr *)&platPtr->actor.pos)->v[idx] - ((Vec3Arr *)&platPtr->parent->actor.pos)->v[idx] - platPtr->confine->min[idx]) > 0.0001
                || ABS(((Vec3Arr *)&platPtr->actor.platPrevPos)->v[idx] - ((Vec3Arr *)&platPtr->parent->actor.platPrevPos)->v[idx] - platPtr->confine->min[idx]) <= 0.0001) {
                return FALSE;
            }
        } else {
            if (ABS(((Vec3Arr *)&platPtr->actor.pos)->v[idx] - platPtr->confine->min[idx]) > 0.0001
                || ABS(((Vec3Arr *)&platPtr->actor.prevPos)->v[idx] - platPtr->confine->min[idx]) <= 0.0001) {
                return FALSE;
            }
        }
    } else if (platPtr->parent != NULL) {
        if (ABS(((Vec3Arr *)&platPtr->actor.pos)->v[idx - 3] - ((Vec3Arr *)&platPtr->parent->actor.pos)->v[idx - 3] - platPtr->confine->min[idx - 3] - platPtr->confine->size[idx - 3]) > 0.0001
            || ABS(((Vec3Arr *)&platPtr->actor.platPrevPos)->v[idx - 3] - ((Vec3Arr *)&platPtr->parent->actor.platPrevPos)->v[idx - 3] - platPtr->confine->min[idx - 3] - platPtr->confine->size[idx - 3]) <= 0.0001) {
            return FALSE;
        }
    } else {
        if (ABS(((Vec3Arr *)&platPtr->actor.pos)->v[idx - 3] - platPtr->confine->min[idx - 3] - platPtr->confine->size[idx - 3]) > 0.0001
            || ABS(((Vec3Arr *)&platPtr->actor.prevPos)->v[idx - 3] - platPtr->confine->min[idx - 3] - platPtr->confine->size[idx - 3]) <= 0.0001) {
            return FALSE;
        }
    }
    return TRUE;
}

/* TRUE when the platform reached confine limit idx in this original frame. */
static s32 JustConfined(Platform *platPtr, s32 idx) {
    s32 j;

    if (PuzzleWholeFrame() || idx < 0 || idx >= 6) {
        return ReachedConfineLimit(platPtr, idx);
    }
    for (j = 0; j < numConfinedEdges; j++) {
        if (confinedEdges[j].platform == platPtr) {
            return (confinedEdges[j].limits >> idx) & 1;
        }
    }
    return FALSE;
}

static void RecordPuzzleEdges(void) {
    Platform *platform;
    s32 limits;
    s32 idx;
    s32 j;

    RecordActorEdges(&handEdges, hand.obj);
    RecordActorEdges(&ballEdges, ball.obj);
    for (j = 0; j < numberOfEnemies && j < NUM_EDGE_ENEMIES; j++) {
        RecordActorEdges(&enemyEdges[j], enemies[j].actor.obj);
    }
    for (platform = platformList.head.next; platform != &platformList.head; platform = platform->next) {
        if (platform->confine == NULL) {
            continue;
        }
        limits = 0;
        for (idx = 0; idx < 6; idx++) {
            if (ReachedConfineLimit(platform, idx)) {
                limits |= 1 << idx;
            }
        }
        if (limits == 0) {
            continue;
        }
        for (j = 0; j < numConfinedEdges; j++) {
            if (confinedEdges[j].platform == platform) {
                break;
            }
        }
        if (j == numConfinedEdges) {
            if (numConfinedEdges == NUM_EDGE_CONFINED) {
                continue;
            }
            confinedEdges[numConfinedEdges].platform = platform;
            confinedEdges[numConfinedEdges].limits = 0;
            numConfinedEdges++;
        }
        confinedEdges[j].limits |= limits;
    }
}

void AddConditionToList(PuzzleCond *condition, PuzzleCondList *conditionList) {
    if (condition->prev == NULL) {
        conditionList->count++;
        condition->next = &conditionList->head;
        condition->prev = conditionList->head.prev;
        conditionList->head.prev->next = condition;
        conditionList->head.prev = condition;
    }
}

void AddActionToList(PuzzleAction *action, PuzzleActionList *actionList) {
    if (action->prev == NULL) {
        actionList->count++;
        action->prev = &actionList->head;
        action->next = actionList->head.next;
        actionList->head.next->prev = action;
        actionList->head.next = action;
    }
}

void InitConditionList(PuzzleCondList *conditionList) {
    conditionList->count = 0;
    conditionList->head.next = &conditionList->head;
    conditionList->head.prev = &conditionList->head;
    conditionList->timesLeft = -1;
}

void InitActionList(PuzzleActionList *actionList) {
    actionList->count = 0;
    actionList->head.next = &actionList->head;
    actionList->head.prev = &actionList->head;
}

void InitPuzzleList(void) {
    s32 i;

    for (i = 0; i < 100; i++) {
        puzzleVal[i] = 0;
    }
    puzzleList.count = 0;
    puzzleList.head.prev = puzzleList.head.next = &puzzleList.head;
    ClearPuzzleEdges();
}

Puzzle *NewPuzzle(void) {
    Puzzle *puzzle = (Puzzle *)JallocAlloc(sizeof(Puzzle), 1, "Puzzle");

    AddPuzzle(puzzle);
    puzzle->conds.head.prev = puzzle->conds.head.next = &puzzle->conds.head;
    puzzle->conds.timesLeft = -1;
    puzzle->conds.count = 0;
    puzzle->actions.count = 0;
    puzzle->actions.head.prev = puzzle->actions.head.next = &puzzle->actions.head;
    return puzzle;
}

void AddPuzzle(Puzzle *puzzle) {
    if (puzzle->prev == NULL) {
        puzzleList.count++;
        puzzle->next = &puzzleList.head;
        puzzle->prev = puzzleList.head.prev;
        puzzleList.head.prev->next = puzzle;
        puzzleList.head.prev = puzzle;
    }
}

/* g64coopdx: 1 while a camera zone is tested for the player in the globals alone (PuzzleEvaluateCondition). */
static s32 conditionsHereOnly;

/* 1 for an action that only sets the player's camera (ACTION_CAM_HEIGHT to ACTION_CAM_CIRCLE). IsCameraAction also
   counts the sound, backdrop and fog actions, which change the world. */
s32 IsCameraZoneAction(s16 type) {
    return type >= ACTION_CAM_HEIGHT && type <= ACTION_CAM_CIRCLE;
}

/* 1 for a camera zone: a puzzle whose every action only sets the camera. Each player has their own (CheckPuzzles). */
static s32 IsCameraPuzzle(Puzzle *puzzle) {
    PuzzleAction *action;

    if (puzzle->actions.count == 0) {
        return FALSE;
    }
    for (action = puzzle->actions.head.next; action != &puzzle->actions.head; action = action->next) {
        if (!IsCameraZoneAction(action->type)) {
            return FALSE;
        }
    }
    return TRUE;
}

/* g64coopdx: TRUE for a puzzle that starts a cameo. */
static s32 StartsCameo(Puzzle *puzzle) {
    PuzzleAction *action;

    for (action = puzzle->actions.head.next; action != &puzzle->actions.head; action = action->next) {
        if (action->type == ACTION_START_CAMEO) {
            return TRUE;
        }
    }
    return FALSE;
}

static void RunPuzzle(Puzzle *puzzle) {
    G64PuzzleMetReset();
    if (puzzle->conds.timesLeft && PuzzleEvaluateConditionList(&puzzle->conds)) {
        puzzle->conds.timesLeft--;
        /* g64coopdx: a cameo plays for the player who met the puzzle's condition (g64players.c, "Cameos"). */
        if (StartsCameo(puzzle)) {
            G64CameoStarter();
        }
        PuzzleStartActionList(&puzzle->actions);
    }
    if (puzzle->actions.active) {
        PuzzleCheckActionList(&puzzle->actions);
    }
}

s32 PuzzleCameraStateSize(void) {
    Puzzle *puzzle;
    s32 size = 0;

    for (puzzle = puzzleList.head.prev; puzzle != &puzzleList.head; puzzle = puzzle->prev) {
        if (IsCameraPuzzle(puzzle)) {
            size += sizeof(s16) + sizeof(s32) + puzzle->actions.count * sizeof(s16);
        }
    }
    return size;
}

/* Exchanges the camera zones' state (the count, whether the actions run, each action's timer) with buf. copy: only
   copy it into buf. */
static void ExchangeBytes(u8 *a, u8 *b, s32 n, s32 copy) {
    s32 i;

    for (i = 0; i < n; i++) {
        u8 t = a[i];
        if (!copy) {
            a[i] = b[i];
        }
        b[i] = t;
    }
}

void PuzzleSwapCameraState(u8 *buf, s32 copy) {
    Puzzle *puzzle;
    PuzzleAction *action;

    for (puzzle = puzzleList.head.prev; puzzle != &puzzleList.head; puzzle = puzzle->prev) {
        if (!IsCameraPuzzle(puzzle)) {
            continue;
        }
        ExchangeBytes((u8 *)&puzzle->conds.timesLeft, buf, sizeof(s16), copy);
        buf += sizeof(s16);
        ExchangeBytes((u8 *)&puzzle->actions.active, buf, sizeof(s32), copy);
        buf += sizeof(s32);
        for (action = puzzle->actions.head.next; action != &puzzle->actions.head; action = action->next) {
            ExchangeBytes((u8 *)&action->timer, buf, sizeof(s16), copy);
            buf += sizeof(s16);
        }
    }
}

void CheckPuzzles(void) {
    Puzzle *puzzle;
    s32 i;
    s32 n;

    RecordPuzzleEdges();
    /* The puzzles run once per original frame, in ticks: the conditions, the action timers and the actions.
       disableZoom holds from one tick to the next. Between ticks the camera follows the requests of the latest tick
       (MainGameLoop). */
    if (!deltaTick) {
        return;
    }
    disableZoom = FALSE;
    n = G64PuzzleSlots();
    for (puzzle = puzzleList.head.prev; puzzle != &puzzleList.head; puzzle = puzzle->prev) {
        /* g64coopdx: a camera zone moves the camera in the globals, so it looks at that player alone. */
        conditionsHereOnly = n > 1 && IsCameraPuzzle(puzzle);
        RunPuzzle(puzzle);
        conditionsHereOnly = FALSE;
    }
    /* g64coopdx: each other player's camera zones, with that player and their zones' state swapped in. */
    for (i = 1; i < n; i++) {
        if (!G64PuzzleSlotBegin(i)) {
            continue;
        }
        G64PuzzleCameraState(i);
        disableZoom = FALSE;
        cameraInfo.unk1A0 = 1;
        for (puzzle = puzzleList.head.prev; puzzle != &puzzleList.head; puzzle = puzzle->prev) {
            if (IsCameraPuzzle(puzzle)) {
                RunPuzzle(puzzle);
            }
        }
        G64PuzzleCameraState(i);
        G64PuzzleSlotEnd(i);
    }
    ClearPuzzleEdges();
}

void PuzzleCheckActionList(PuzzleActionList *actionList) {
    PuzzleAction *action;
    s32 num = 0;

    for (action = actionList->head.prev; action != &actionList->head; action = action->prev) {
        switch (action->timer) {
            case -1:
                num++;
                break;
            case 0:
                PuzzleExecuteAction(action);
            default:
                action->timer--;
                break;
        }
    }
    if (num == actionList->count) {
        actionList->active = FALSE;
    }
}

void PuzzleStartActionList(PuzzleActionList *actionList) {
    PuzzleAction *action;

    actionList->active = TRUE;
    for (action = actionList->head.prev; action != &actionList->head; action = action->prev) {
        if (action->timer == -1) {
            if (action->flags & 0x200) {
                action->timer = action->delay + Random(6) * 5;
            } else {
                action->timer = action->delay;
            }
        }
    }
}

static s32 ActionPartThere(PuzzleAction *action, Platform *platform);

void PuzzleExecuteAction(PuzzleAction *action) {
    Vec3 tempVect;
    Vec3 tempVect2;
    AmbientSound *sound;
    AmbientSound *tmp;
    s32 done;
    Vent *vent;
    Buzzer *buzzer;
    Wind *wind;
    Platform *platPtr;
    Collectable *collectable;
    Platform *platform;
    Water *water;
    f32 f;
    s32 j;

    if (IsCameraAction(action->type)) {
        if (cameraInfo.turnTimer) {
            return;
        }
        cameraInfo.unk1A0 = 0;
    }
    if (action->type == ACTION_START_MOVE && action->tag < 0) {
        platform = TagToFirstPlatform(-action->tag);
        if (platform == NULL) {
            /* g64coopdx: no platform has the tag. */
            return;
        }
        platform->actor.vel.y = action->value;
        platform->actor.pos.y += platform->actor.vel.y;
        return;
    }
    if (action->type == ACTION_SET_STATE) {
        if (action->flags & 0x100) {
            vent = &ventList.head;
            do {
                vent = FindTaggedVent(vent, action->tag);
                if (vent == NULL) {
                    break;
                }
                vent->active = action->value;
                if (!vent->active && vent->sound.handle) {
                    StopContinuousSample(&vent->sound);
                }
            } while (vent != NULL);
        }
        if (action->flags & 0x400) {
            buzzer = &buzzerList.head;
            do {
                buzzer = FindTaggedBuzzer(buzzer, action->tag);
                if (buzzer == NULL) {
                    break;
                }
                buzzer->active = action->value;
                if (!buzzer->active) {
                    if (buzzer->sample.handle) {
                        StopContinuousSample(&buzzer->sample);
                    }
                } else if (buzzer->buzzing) {
                    PlayContinuousSample(&buzzer->sample, 60, 100, &buzzer->mid, 128);
                }
            } while (buzzer != NULL);
        }
    }
    switch (action->type) {
        case ACTION_ADD_TO_SCORE:
            AddToScore(action->value);
            return;
        case ACTION_SET_FOG:
            fog.r = action->data[0];
            fog.g = action->data[1];
            fog.b = action->data[2];
            /* g64coopdx: the game divides by the fog's far end less its near end when it draws. */
            fog.min = action->data[3] == fog.max ? fog.max - 1 : action->data[3];
            farPlaneDist = action->data[4];
            originalFog = fog;
            return;
        case ACTION_SET_BACKDROP:
            FindTexture(&backdropList.head.next->tex, *(u32 *)action->cam, 1);
            if (backdropList.head.next->tex == NULL) {
                /* g64coopdx: the level's banks don't hold the texture. FindTexture has stopped the level. */
                return;
            }
            backdropList.head.next->tex->height--;
            return;
        case ACTION_START_SOUND:
            if (action->data[1] > 0) {
                AddAmbientSfxAtPoint(action->data[0], action->data[1], (Vec3 *)action->cam, action->data[2], action->data[3],
                                     action->data[4], action->data[5], (s16)action->value, action->tag, 0);
                return;
            }
            if (action->data[1] < 0) {
                if (port_point_sound_off_hook != NULL && port_point_sound_off_hook()) {
                    return;
                }
                if (action->value != 0.0f) {
                    platform = TagToFirstPlatform(action->value);
                    if (platform == NULL) {
                        /* g64coopdx: no platform has the tag. */
                        return;
                    }
                    RotateVectorByQuaternion(&tempVect, (Vec3 *)action->cam, &platform->actor.rotQuat);
                    ADD_TO_VECTOR(&tempVect, &platform->actor.pos);
                    PlaySample(action->data[0], &tempVect, -action->data[1], action->data[2]);
                } else {
                    PlaySample(action->data[0], (Vec3 *)action->cam, -action->data[1], action->data[2]);
                }
                return;
            }
            sound = &ambientSoundList.head;
            do {
                sound = FindTaggedAmbientSound(sound, action->tag);
                tmp = sound;
                // the test goes through a flag. CSE keeps the loop's own end test
                done = sound == NULL;
                if (done) {
                    break;
                }
                if (sound->sample.handle) {
                    StopContinuousSample(&sound->sample);
                }
                SubAmbientSound(tmp);
                JallocFree(&tmp);
            } while (sound != NULL);
            return;
        case ACTION_UNFREEZE_BALL:
            ballStatic = 0;
            ball.flags |= 0x19;
            return;
        case ACTION_SET_CAM_DIST:
            levelCamDistance = action->value;
            if (cameoList.count && cameoList.head.next->active) {
                cameraInfo.distance = action->value;
            }
            return;
        case ACTION_SET_CAM_HEIGHT:
            /* g64coopdx: the height is each player's own, and this action is for the level (g64players.c). */
            G64SetLevelCamHeight(action->value);
            return;
        case ACTION_DROP_PICKUP:
            collectable = CreateNewPickup(action->tag, (Vec3 *)action->data, 0, action->flags);
            if (collectable == NULL) {
                /* g64coopdx: the game doesn't have this pick-up in this level. */
                return;
            }
            collectable->tag = action->value;
            ZERO_VECTOR(&collectable->actor.scale);
            CreateStarCircle(&collectable->actor.pos, 6, 19);
            FlashScreen(0, 0, 255, 245, -30);
            return;
        case ACTION_START_CAMEO: {
            /* g64coopdx: the cameo starts with its player in the globals. */
            s32 slot = G64CameoStartBegin();
            StartCameo(action->tag);
            G64CameoSwapOut(slot);
            return;
        }
        case ACTION_SET_LEVEL_GRAVITY:
            gravity = action->value;
            return;
        case ACTION_EARTHQUAKE:
            StartEarthquake(action->data[0], action->data[1], action->data[2], action->data[3], 3);
            return;
        case ACTION_SET_WATERLEVEL:
            water = FindTaggedWater(action->tag);
            /* g64coopdx: a tag that no water has. */
            if (water != NULL) {
                water->targetHeight = action->value;
            }
            return;
        case ACTION_SET_VAR:
            if (action->flags & 0x80) {
                puzzleVal[action->tag] = puzzleVal[(s32)action->value];
            } else {
                puzzleVal[action->tag] = action->value;
            }
            return;
        case ACTION_ADDTO_VAR:
            if (action->flags & 0x80) {
                puzzleVal[action->tag] += puzzleVal[(s32)action->value];
            } else {
                puzzleVal[action->tag] += action->value;
            }
            return;
        case ACTION_SUBFROM_VAR:
            if (action->flags & 0x80) {
                puzzleVal[action->tag] -= puzzleVal[(s32)action->value];
            } else {
                puzzleVal[action->tag] -= action->value;
            }
            return;
        case ACTION_SET_CAMERA_POS:
            if (hand.state->teleport == NULL && controlMethod && !*G64RestartTimer(handControl.checkpoint)) {
                puzzleCamVect = *(Vec3 *)action->data;
                disableZoom = 1;
                puzzleFrameNum = frameCount;
            }
            return;
        case ACTION_LOOK_AT_POINT:
            if (!cameraInfo.overrideTimer && hand.state->teleport == NULL && controlMethod
                && !*G64RestartTimer(handControl.checkpoint)) {
                if (frameCount == puzzleFrameNum) {
                    SetCameraOverride(puzzleCamVect.x, puzzleCamVect.y, puzzleCamVect.z, (Vec3 *)action->data, &zero,
                                      action->value, action->flags);
                } else {
                    SetCameraOverride(camera.pos.x, camera.pos.y, camera.pos.z, (Vec3 *)action->data, &zero,
                                      action->value, action->flags);
                }
                disableZoom = 1;
            }
            return;
        case ACTION_NME_GOTO_ACTION:
            for (j = 0; j < numberOfEnemies; j++) {
                if (enemies[j].brain.tag == action->tag) {
                    NMEGetNewInstruction(&enemies[j], (s16)action->value, 1);
                }
            }
            return;
        case ACTION_ADD_NME:
            for (j = 0; j < numberOfEnemies; j++) {
                /* g64coopdx: an enemy that the Forge deleted stays out. */
                if (enemies[j].brain.tag == action->tag && !enemies[j].actor.active && !G64ForgeEnemyDeleted(j)) {
                    enemies[j].actor.active = 1;
                    InitEnemy(&enemies[j], enemies[j].actor.type);
                    enemies[j].actor.pos = *(Vec3 *)action->data;
                    enemies[j].actor.scale.x = enemies[j].actor.scale.y = enemies[j].actor.scale.z =
                        enemyStats[enemies[j].actor.type].scale;
                    AddActor(&enemies[j].actor);
                    CreateStarCircle(&enemies[j].actor.pos, 6, 19);
                    if (gameInfo.level == CARNIVAL1) {
                        FlashScreen(255, 0, 0, 245, -30);
                    }
                }
            }
            return;
        case ACTION_SET_WIND:
            wind = &windList.head;
            while ((wind = FindTaggedWind(wind, action->tag)) != NULL) {
                wind->type = action->value;
            }
            return;
        case ACTION_DROP_GARIBS:
            if (action->flags >= 0) {
                DropGaribs(action->tag, action->value);
                action->flags--;
            }
            return;
        case ACTION_CAM_HEIGHT:
            cameraInfo.targetHeight = action->cam->pos.x;
            return;
        case ACTION_CAM_DISTANCE:
            disableZoom = 1;
            cameraInfo.targetDistance = action->cam->pos.x;
            return;
        case ACTION_CAM_CIRCLE:
            cameraInfo.destActive = 1;
            disableZoom = 1;
            if (action->cam->pos.z != 0.0f) {
                tempVect.x = action->cam->pos.x;
                tempVect.z = action->cam->pos.y;
                tempVect.y = hand.pos.y;
                tempVect2.x = hand.pos.x - tempVect.x;
                tempVect2.y = hand.pos.y - tempVect.y;
                tempVect2.z = hand.pos.z - tempVect.z;
                MakeUnit(&tempVect2);
                SCALE_VECTOR_2D(&tempVect2, action->cam->pos.z);
                SubVector2D(&tempVect, &tempVect, &tempVect2);
            } else {
                tempVect.x = action->cam->pos.x;
                tempVect.z = action->cam->pos.y;
                tempVect.y = hand.pos.y;
                tempVect2.x = hand.pos.x - tempVect.x;
                tempVect2.y = hand.pos.y - tempVect.y;
                tempVect2.z = hand.pos.z - tempVect.z;
                MakeUnit(&tempVect2);
                SCALE_VECTOR_2D(&tempVect2, cameraInfo.targetDistance);
                AddVector2D(&tempVect, &hand.pos, &tempVect2);
            }
            tempVect.y += cameraInfo.targetHeight;
            cameraInfo.destPos = tempVect;
            return;
        case ACTION_CAM_PARALLEL:
            if (cameraInfo.prevAngleLock != 1) {
                SUB_VECTORS(&tempVect, cameraInfo.focus, &camera.pos);
                cameraInfo.focusAngle = Aabs(atan2(tempVect.x, tempVect.z));
                cameraInfo.orbiting = 0;
            }
            cameraInfo.angleLock = 1;
            return;
        case ACTION_CAM_FIXEDROT:
            f = action->cam->speed;
            if (f < 0.0f) {
                cameraInfo.sideOffsetEnabled = 0;
                cameraInfo.orbitSpeed = -f;
            } else {
                cameraInfo.orbitSpeed = f;
            }
            cameraInfo.orbiting = 1;
            cameraInfo.orbitAngle = action->cam->pos.x;
            return;
        case ACTION_CAM_FIXEDPOS:
            cameraInfo.destActive = 1;
            cameraInfo.destPos = action->cam->pos;
            disableZoom = 1;
            return;
        case ACTION_CAM_IGNORE_SLOPES:
            cameraInfo.slopeAdjust = 0;
            cameraInfo.destPos = action->cam->pos;
            return;
    }
    platPtr = &platformList.head;
    do {
        platPtr = FindTaggedPlatform(platPtr, action->tag);
        if (platPtr == NULL) {
            break;
        }
        platform = platPtr;
        if (!ActionPartThere(action, platform)) {
            continue;
        }
        if (action->type == ACTION_START_MOVE || action->type == ACTION_SET_NEXT_POINT) {
            platform->pathStopFlags = 0;
            if (action->flags & 2) {
                platform->pathStopFlags = 2;
            } else if (action->flags & 1) {
                platform->pathStopFlags = 1;
            }
        } else if (action->type == ACTION_START_ORBIT) {
            platform->orbitStopFlags = 0;
            if (action->flags & 2) {
                platform->orbitStopFlags = 2;
            } else if (action->flags & 1) {
                platform->orbitStopFlags = 1;
            }
        } else if (action->type == ACTION_START_SPIN || action->type == ACTION_SET_NEXT_SPIN) {
            platform->spinStopFlags = 0;
            if (action->flags & 2) {
                platform->spinStopFlags = 2;
            } else if (action->flags & 1) {
                platform->spinStopFlags = 1;
            }
        }
        switch (action->type) {
            case ACTION_SET_CONVEYOR:
                platform->conveyorVel = *(Vec3 *)action->data;
                if (LENGTH(&platform->conveyorVel) != 0.0f) {
                    platform->flags |= 0x200;
                } else {
                    platform->flags &= ~0x200;
                }
                break;
            case ACTION_MOVE_PLAT:
                platform->actor.vel = *(Vec3 *)action->data;
                break;
            case ACTION_SET_PLAT_DIR:
                platform->path->dir = action->value;
                break;
            case ACTION_START_MOVE:
                if (action->value != 0.0f || (action->flags & 4)) {
                    if ((action->flags & 4) && action->value != 0.0f && platform->path->moving) {
                        platform->path->moving = 1;
                    }
                    if (action->value != -1.0f) {
                        platform->maxSpeed = action->value;
                    }
                    if ((action->flags & 4) && platform->actor.speed > platform->maxSpeed) {
                        SCALE_VECTOR(&platform->actor.vel, platform->maxSpeed / platform->actor.speed);
                        platform->actor.speed = platform->maxSpeed;
                    }
                }
                break;
            case ACTION_START_SPIN:
                if (action->value != 0.0f || (action->flags & 4)) {
                    platform->motion->speed = action->value;
                    if (action->flags & 4) {
                        if (action->value != 0.0f && platform->motion->timer) {
                            platform->motion->timer = 1;
                        }
                        for (j = 0; j < 3; j++) {
                            if (platform->motion->active[j]) {
                                platform->motion->rotVel[j] = action->value;
                            }
                        }
                    }
                }
                break;
            case ACTION_SET_SPIN_WAIT:
                platform->motion->pause = action->value;
                if (action->value == 0.0f) {
                    platform->motion->timer = action->value;
                }
                break;
            case ACTION_START_ORBIT:
                if (action->value != 0.0f || (action->flags & 4)) {
                    platform->orbit->speed = action->value;
                    if (platform->orbit->speed == 0.0f) {
                        platform->actor.vel = zero;
                    }
                }
                break;
            case ACTION_SET_NEXT_POINT:
                platform->path->target = (platform->path->numPoints + (s32)action->value - 1) % platform->path->numPoints;
                platform->path->moving = 1;
                break;
            case ACTION_SET_SPIN_AXIS:
                platform->motion->active[0] = platform->motion->active[1] = platform->motion->active[2] = 0;
                platform->motion->active[(s32)action->value] = 1;
                break;
            case ACTION_SET_NEXT_SPIN:
                platform->motion->pauseIndex = action->value;
                break;
            case ACTION_SET_STATE:
                if (action->flags & 8) {
                    if (action->value == 2.0f) {
                        platform->fan->on = 1 - platform->fan->on;
                    } else {
                        platform->fan->on = action->value;
                    }
                    if (platform->fan->on && platform->fan->strength < 0.0f) {
                        platform->actor.flags |= 0x400;
                    }
                }
                if (action->flags & 0x10) {
                    platform->teleport->active = action->value;
                }
                if (action->flags & 0x20) {
                    platform->catapult->active = action->value;
                }
                if (action->flags & 0x40) {
                    if (action->value != 0.0f) {
                        platform->flags |= 0x4000;
                    } else {
                        platform->flags &= ~0x4000;
                    }
                }
                break;
            case ACTION_SET_EXISTANCE:
                if (action->value != 0.0f) {
                    platform->actor.alpha = 100;
                    platform->flags &= ~4;
                } else {
                    if (platform->sample.handle) {
                        StopContinuousSample(&platform->sample);
                    }
                    if (platform->destruct) {
                        platform->flags |= 2;
                    } else {
                        platform->actor.alpha = 0;
                        platform->flags |= 4;
                    }
                }
                break;
            case ACTION_SET_GRAVITY:
                if (action->value != 0.0f) {
                    platform->actor.flags |= 1;
                } else {
                    platform->actor.flags &= ~1;
                }
                break;
            case ACTION_LOOK_AT_PLAT:
                if (!cameraInfo.overrideTimer) {
                    if (((Vec3 *)action->data)->x == 0.0f && ((Vec3 *)action->data)->y == 0.0f
                        && ((Vec3 *)action->data)->z == 0.0f) {
                        SetCameraOverride(camera.pos.x, camera.pos.y, camera.pos.z, &platform->actor.pos, &platform->actor.vel,
                                          action->value, action->flags);
                    } else {
                        SetCameraOverride(((Vec3 *)action->data)->x, ((Vec3 *)action->data)->y,
                                          ((Vec3 *)action->data)->z, &platform->actor.pos, &platform->actor.vel, action->value,
                                          action->flags);
                    }
                }
                break;
        }
    } while (platPtr != NULL);
}

s32 PuzzleEvaluateConditionList(PuzzleCondList *conditionList) {
    PuzzleCond *condition;
    s32 num;

    if (conditionList->requiredCount == 0) {
        for (condition = conditionList->head.prev; condition != &conditionList->head; condition = condition->prev) {
            if (!PuzzleEvaluateCondition(condition)) {
                return FALSE;
            }
        }
        return TRUE;
    }
    num = 0;
    for (condition = conditionList->head.prev; condition != &conditionList->head; condition = condition->prev) {
        if (PuzzleEvaluateCondition(condition) == TRUE) {
            num++;
            if (num == conditionList->requiredCount) {
                return TRUE;
            }
        }
    }
    return FALSE;
}

/* g64coopdx: a condition on the player (their glove, ball or power-ups), for the player in the globals. */
static s32 EvaluateConditionHere(PuzzleCond *condition);

/* 1 for a condition that tests the player in the globals; it then holds for every player in the game. */
static s32 IsPlayerCondition(s32 type) {
    switch (type) {
        case CONDITION_PICKUP_ON:
        case CONDITION_HAND_ON:
        case CONDITION_HAND_JUST_ON:
        case CONDITION_BALL_ON:
        case CONDITION_BALL_JUST_ON:
        case CONDITION_HAND_TOUCHING:
        case CONDITION_HAND_JUST_TOUCHED:
        case CONDITION_BALL_TOUCHING:
        case CONDITION_BALL_JUST_TOUCHED:
        case CONDITION_HAND_IN_BOX:
        case CONDITION_HAND_IN_RANGE:
        case CONDITION_HAND_IN_CYLINDER:
        case CONDITION_BALL_IN_BOX:
        case CONDITION_BALL_IN_RANGE:
            return TRUE;
    }
    return FALSE;
}

/* A condition for each player in the game (g64players.c), with that player in the globals: 1 when any of them gives
   1. */
static s32 AnyPlayer(PuzzleCond *condition) {
    s32 i;
    s32 n = G64PuzzleSlots();

    for (i = 0; i < n; i++) {
        if (G64PuzzleSlotBegin(i)) {
            s32 met = EvaluateConditionHere(condition);
            G64PuzzleSlotEnd(i);
            if (met) {
                G64PuzzleMet(i);
                return TRUE;
            }
        }
    }
    return FALSE;
}

/* The same, but 1 only when every player gives 1. */
static s32 EveryPlayer(PuzzleCond *condition) {
    s32 i;
    s32 n = G64PuzzleSlots();

    for (i = 0; i < n; i++) {
        if (G64PuzzleSlotBegin(i)) {
            s32 met = EvaluateConditionHere(condition);
            G64PuzzleSlotEnd(i);
            if (!met) {
                return FALSE;
            }
        }
    }
    return TRUE;
}

/* g64coopdx: with more than one player, a condition on the player combines every player's answer. "On", "touching",
   "in", "has" and "just arrived" hold when they hold for any player. "Not on", "not touching" and "has not" hold
   when they hold for every player. "Just left" holds when some player just left and no player is still on. A camera
   zone's conditions, and camera conditions, keep the player in the globals: their actions move that player's
   camera, and each player runs their own zones (CheckPuzzles). */
s32 PuzzleEvaluateCondition(PuzzleCond *condition) {
    PuzzleCond still;

    if (conditionsHereOnly || G64PuzzleSlots() < 2 || !IsPlayerCondition(condition->type)) {
        return EvaluateConditionHere(condition);
    }
    if (condition->value) {
        return AnyPlayer(condition);
    }
    switch (condition->type) {
        case CONDITION_HAND_JUST_ON:
        case CONDITION_BALL_JUST_ON:
        case CONDITION_HAND_JUST_TOUCHED:
        case CONDITION_BALL_JUST_TOUCHED:
            if (!AnyPlayer(condition)) {
                return FALSE;
            }
            still = *condition;
            still.type = condition->type == CONDITION_HAND_JUST_ON      ? CONDITION_HAND_ON
                         : condition->type == CONDITION_BALL_JUST_ON    ? CONDITION_BALL_ON
                         : condition->type == CONDITION_HAND_JUST_TOUCHED ? CONDITION_HAND_TOUCHING
                                                                          : CONDITION_BALL_TOUCHING;
            still.value = 0;
            return EveryPlayer(&still);
        case CONDITION_HAND_IN_BOX:
        case CONDITION_HAND_IN_RANGE:
        case CONDITION_HAND_IN_CYLINDER:
        case CONDITION_BALL_IN_BOX:
        case CONDITION_BALL_IN_RANGE:
            /* These ignore the value. */
            return AnyPlayer(condition);
    }
    return EveryPlayer(condition);
}

/* g64coopdx: 1 when a tagged platform has the part that a condition tests. The game tested a path, a spin, an
   orbit or a confine without asking whether the platform has one, and divided by a spin's or an orbit's count of
   pauses, which is 0 without a pause. A level file can give any tag to any condition. */
static s32 ConditionPartThere(PuzzleCond *condition, Platform *platPtr) {
    switch (condition->type) {
        case CONDITION_AT_POINT:
        case CONDITION_JUST_AT_POINT:
            return platPtr->path != NULL && platPtr->path->numPoints > 0;
        case CONDITION_AT_SPIN:
            return platPtr->motion != NULL && (condition->value == -1 || platPtr->motion->pauseType != 0);
        case CONDITION_JUST_AT_SPIN:
            return platPtr->motion != NULL && platPtr->motion->pauseType != 0;
        case CONDITION_AT_ORBIT:
        case CONDITION_JUST_AT_ORBIT:
            return platPtr->orbit != NULL && platPtr->orbit->pauseType != 0;
        case CONDITION_CONFINED:
        case CONDITION_JUST_CONFINED:
            return platPtr->confine != NULL && condition->value >= 0 && condition->value <= 5;
    }
    return TRUE;
}

/* g64coopdx: the same for an action. */
static s32 ActionPartThere(PuzzleAction *action, Platform *platform) {
    switch (action->type) {
        case ACTION_SET_PLAT_DIR:
        case ACTION_START_MOVE:
            return platform->path != NULL;
        case ACTION_SET_NEXT_POINT:
            return platform->path != NULL && platform->path->numPoints > 0;
        case ACTION_START_SPIN:
        case ACTION_SET_SPIN_WAIT:
        case ACTION_SET_NEXT_SPIN:
            return platform->motion != NULL;
        case ACTION_SET_SPIN_AXIS:
            return platform->motion != NULL && action->value >= 0.0f && action->value < 3.0f;
        case ACTION_START_ORBIT:
            return platform->orbit != NULL;
    }
    return TRUE;
}

static s32 EvaluateConditionHere(PuzzleCond *condition) {
    Collectable *collectable;
    GaribGroup *gGroup;
    Garib *garib;
    Platform *platPtr;
    Platform *next;
    Vec3 v;
    s32 j;
    s32 idx;

    switch (condition->type) {
        case CONDITION_PICKUP_ON:
            if (condition->value) {
                return player.powerups[condition->tag] > 0;
            }
            return player.powerups[condition->tag] == 0;
        case CONDITION_COLLECTED:
            switch (condition->value) {
                case 0:
                    for (collectable = collectableList.head.next; collectable != &collectableList.head; collectable = collectable->next) {
                        if (collectable->tag == condition->tag) {
                            return TRUE;
                        }
                    }
                    return FALSE;
                case 1:
                    for (collectable = collectableList.head.next; collectable != &collectableList.head; collectable = collectable->next) {
                        if (collectable->tag == condition->tag) {
                            return FALSE;
                        }
                    }
                    return TRUE;
                case 2:
                    for (gGroup = garibGroupList.head.prev; gGroup != &garibGroupList.head; gGroup = gGroup->prev) {
                        if (gGroup->tag == condition->tag) {
                            for (garib = gGroup->garibs.head.prev; garib != &gGroup->garibs.head; garib = garib->prev) {
                                if (garib->active) {
                                    return TRUE;
                                }
                            }
                        }
                    }
                    return FALSE;
                case 3:
                    for (gGroup = garibGroupList.head.prev; gGroup != &garibGroupList.head; gGroup = gGroup->prev) {
                        if (gGroup->tag == condition->tag) {
                            for (garib = gGroup->garibs.head.prev; garib != &gGroup->garibs.head; garib = garib->prev) {
                                if (garib->active) {
                                    return FALSE;
                                }
                            }
                        }
                    }
                    return TRUE;
            }
            // no break: any other unkA falls into case 18, as in the ROM
        case CONDITION_VAR_EQUAL:
            if (condition->tag >= 100) {
                return puzzleVal[condition->tag - 100] == puzzleVal[condition->value];
            }
            return puzzleVal[condition->tag] == condition->value;
        case CONDITION_VAR_NOT_EQUAL:
            if (condition->tag >= 100) {
                return puzzleVal[condition->tag - 100] != puzzleVal[condition->value];
            }
            return puzzleVal[condition->tag] != condition->value;
        case CONDITION_VAR_GREATER_THAN:
            if (condition->tag >= 100) {
                return puzzleVal[condition->tag - 100] > puzzleVal[condition->value];
            }
            return puzzleVal[condition->tag] > condition->value;
        case CONDITION_VAR_LESS_THAN:
            if (condition->tag >= 100) {
                return puzzleVal[condition->tag - 100] < puzzleVal[condition->value];
            }
            return puzzleVal[condition->tag] < condition->value;
        case CONDITION_NME_DEAD:
            if (condition->value) {
                for (j = 0; j < numberOfEnemies; j++) {
                    if (enemies[j].brain.tag == condition->tag && enemies[j].actor.active) {
                        return FALSE;
                    }
                }
                return TRUE;
            }
            for (j = 0; j < numberOfEnemies; j++) {
                if (enemies[j].brain.tag == condition->tag && enemies[j].actor.active) {
                    return TRUE;
                }
            }
            return FALSE;
        case CONDITION_HAND_IN_BOX:
            return IsPointWithinBox((Box *)condition->cam, &hand.pos);
        case CONDITION_HAND_IN_CYLINDER:
            v.x = condition->cam->pos.x;
            v.z = condition->cam->pos.y;
            if (DistanceBetweenPoints2D(&v, &hand.pos) < condition->cam->pos.z && hand.pos.y <= condition->cam->size.x
                && condition->cam->size.y <= hand.pos.y) {
                return TRUE;
            }
            return FALSE;
        case CONDITION_HAND_IN_RANGE:
            return DistanceBetweenPointsSquared(&hand.pos, &condition->cam->pos) < condition->cam->radius * condition->cam->radius;
        case CONDITION_BALL_IN_BOX:
            return IsPointWithinBox((Box *)condition->cam, &ball.pos);
        case CONDITION_BALL_IN_RANGE:
            return DistanceBetweenPointsSquared(&ball.pos, &condition->cam->pos) < condition->cam->radius * condition->cam->radius;
        case CONDITION_CAM_IN_BOX:
            return IsPointWithinBox((Box *)condition->cam, &camera.pos);
        case CONDITION_CAM_IN_RANGE:
            return DistanceBetweenPointsSquared(&camera.pos, &condition->cam->pos) < condition->cam->radius * condition->cam->radius;
        default:
            next = &platformList.head;
            do {
                next = FindTaggedPlatform(next, condition->tag);
                if (next == NULL) {
                    return TRUE;
                }
                platPtr = next;
                if (!ConditionPartThere(condition, platPtr)) {
                    return FALSE;
                }
                switch (condition->type) {
                    case CONDITION_AT_POINT:
                        if (platPtr->path->current != condition->value || platPtr->actor.speed != 0.0f) {
                            return FALSE;
                        }
                        break;
                    case CONDITION_JUST_AT_POINT:
                        if (condition->value == -1) {
                            if (platPtr->actor.speed == 0.0f) {
                                return FALSE;
                            }
                            SUB_VECTORS(&v, &platPtr->actor.pos, &platPtr->path->points[platPtr->path->current]->pos);
                            if (platPtr->actor.speed <= LENGTH(&v)) {
                                return TRUE;
                            }
                            return FALSE;
                        }
                        if (platPtr->path->current != condition->value
                            || platPtr->path->moving != platPtr->path->points[platPtr->path->current]->time) {
                            return FALSE;
                        }
                        break;
                    case CONDITION_AT_SPIN:
                        if (condition->value == -1) {
                            if (platPtr->motion->speed != 0.0f) {
                                return FALSE;
                            }
                            break;
                        }
                        if ((platPtr->motion->pauseIndex + platPtr->motion->pauseType - 1) % platPtr->motion->pauseType != condition->value
                            || platPtr->motion->speed != 0.0f) {
                            return FALSE;
                        }
                        break;
                    case CONDITION_JUST_AT_SPIN:
                        if ((platPtr->motion->pauseIndex + platPtr->motion->pauseType - 1) % platPtr->motion->pauseType != condition->value
                            || platPtr->motion->timer != platPtr->motion->pause) {
                            return FALSE;
                        }
                        break;
                    case CONDITION_AT_ORBIT:
                        if ((platPtr->orbit->pauseIndex + platPtr->orbit->pauseType - 1) % platPtr->orbit->pauseType != condition->value
                            || platPtr->orbit->timer == 0) {
                            return FALSE;
                        }
                        break;
                    case CONDITION_JUST_AT_ORBIT:
                        if ((platPtr->orbit->pauseIndex + platPtr->orbit->pauseType - 1) % platPtr->orbit->pauseType != condition->value
                            || platPtr->orbit->timer != platPtr->orbit->pause) {
                            return FALSE;
                        }
                        break;
                    case CONDITION_HAND_ON:
                        if ((hand.obj->platform == platPtr && condition->value) || (hand.obj->platform != platPtr && !condition->value)) {
                            return TRUE;
                        }
                        return FALSE;
                    case CONDITION_HAND_JUST_ON:
                        if ((condition->value == 0 && JustLeft(&handEdges.on, hand.obj->prevPlatform, hand.obj->platform, platPtr))
                            || (JustArrived(&handEdges.on, hand.obj->prevPlatform, hand.obj->platform, platPtr)
                                && (condition->value == 1 || (condition->value == 2 && handControl.actionTime < 3 && hand.state->mode == HAND_SLAM2ST)))) {
                            return TRUE;
                        }
                        return FALSE;
                    case CONDITION_BALL_ON:
                        if ((ball.obj->platform == platPtr && condition->value) || (ball.obj->platform != platPtr && !condition->value)) {
                            return TRUE;
                        }
                        return FALSE;
                    case CONDITION_BALL_JUST_ON:
                        if ((condition->value && JustArrived(&ballEdges.on, ball.obj->prevPlatform, ball.obj->platform, platPtr))
                            || (!condition->value && JustLeft(&ballEdges.on, ball.obj->prevPlatform, ball.obj->platform, platPtr))) {
                            return TRUE;
                        }
                        return FALSE;
                    case CONDITION_NME_ON:
                        if (condition->value) {
                            for (j = 0; j < numberOfEnemies; j++) {
                                if (enemies[j].actor.obj->platform == platPtr) {
                                    return TRUE;
                                }
                            }
                            return FALSE;
                        }
                        for (j = 0; j < numberOfEnemies; j++) {
                            if (enemies[j].actor.obj->platform == platPtr) {
                                break;
                            }
                        }
                        if (j != numberOfEnemies) {
                            return FALSE;
                        }
                        break;
                    case CONDITION_NME_JUST_ON:
                        if (condition->value) {
                            for (j = 0; j < numberOfEnemies; j++) {
                                if (JustArrived(EnemyEdges(j, FALSE), enemies[j].actor.obj->prevPlatform, enemies[j].actor.obj->platform, platPtr)) {
                                    return TRUE;
                                }
                            }
                            return FALSE;
                        }
                        for (j = 0; j < numberOfEnemies; j++) {
                            if (JustLeft(EnemyEdges(j, FALSE), enemies[j].actor.obj->prevPlatform, enemies[j].actor.obj->platform, platPtr)) {
                                return TRUE;
                            }
                        }
                        return FALSE;
                    case CONDITION_HAND_TOUCHING:
                        if ((hand.obj->contactPlatform == platPtr && condition->value) || (hand.obj->contactPlatform != platPtr && !condition->value)) {
                            return TRUE;
                        }
                        return FALSE;
                    case CONDITION_HAND_JUST_TOUCHED:
                        if ((condition->value && JustArrived(&handEdges.touched, hand.obj->prevContactPlatform, hand.obj->contactPlatform, platPtr))
                            || (!condition->value && JustLeft(&handEdges.touched, hand.obj->prevContactPlatform, hand.obj->contactPlatform, platPtr))) {
                            return TRUE;
                        }
                        return FALSE;
                    case CONDITION_BALL_TOUCHING:
                        if ((ball.obj->contactPlatform == platPtr && condition->value) || (ball.obj->contactPlatform != platPtr && !condition->value)) {
                            return TRUE;
                        }
                        return FALSE;
                    case CONDITION_BALL_JUST_TOUCHED:
                        if ((condition->value && JustArrived(&ballEdges.touched, ball.obj->prevContactPlatform, ball.obj->contactPlatform, platPtr))
                            || (!condition->value && JustLeft(&ballEdges.touched, ball.obj->prevContactPlatform, ball.obj->contactPlatform, platPtr))) {
                            return TRUE;
                        }
                        return FALSE;
                    case CONDITION_NME_TOUCHING:
                        if (condition->value) {
                            for (j = 0; j < numberOfEnemies; j++) {
                                if (enemies[j].actor.obj->contactPlatform == platPtr) {
                                    return TRUE;
                                }
                            }
                            return FALSE;
                        }
                        for (j = 0; j < numberOfEnemies; j++) {
                            if (enemies[j].actor.obj->contactPlatform == platPtr) {
                                break;
                            }
                        }
                        if (j != numberOfEnemies) {
                            return FALSE;
                        }
                        break;
                    case CONDITION_NME_JUST_TOUCHED:
                        if (condition->value) {
                            for (j = 0; j < numberOfEnemies; j++) {
                                if (JustArrived(EnemyEdges(j, TRUE), enemies[j].actor.obj->prevContactPlatform, enemies[j].actor.obj->contactPlatform, platPtr)) {
                                    return TRUE;
                                }
                            }
                            return FALSE;
                        }
                        for (j = 0; j < numberOfEnemies; j++) {
                            if (JustLeft(EnemyEdges(j, TRUE), enemies[j].actor.obj->prevContactPlatform, enemies[j].actor.obj->contactPlatform, platPtr)) {
                                return TRUE;
                            }
                        }
                        return FALSE;
                    case CONDITION_CONFINED:
                        idx = condition->value;
                        if (idx < 3) {
                            if (platPtr->parent != NULL) {
                                if (((Vec3Arr *)&platPtr->actor.pos)->v[idx] - ((Vec3Arr *)&platPtr->parent->actor.pos)->v[idx]
                                    != platPtr->confine->min[idx]) {
                                    return FALSE;
                                }
                            } else if (((Vec3Arr *)&platPtr->actor.pos)->v[idx] != platPtr->confine->min[idx]) {
                                return FALSE;
                            }
                        } else if (platPtr->parent != NULL) {
                            if (((Vec3Arr *)&platPtr->actor.pos)->v[idx - 3] - ((Vec3Arr *)&platPtr->parent->actor.pos)->v[idx - 3]
                                != platPtr->confine->min[idx - 3] + platPtr->confine->size[idx - 3]) {
                                return FALSE;
                            }
                        } else if (((Vec3Arr *)&platPtr->actor.pos)->v[idx - 3] != platPtr->confine->min[idx - 3] + platPtr->confine->size[idx - 3]) {
                            return FALSE;
                        }
                        break;
                    case CONDITION_JUST_CONFINED:
                        if (!JustConfined(platPtr, condition->value)) {
                            return FALSE;
                        }
                        break;
                    case CONDITION_DESTROYED:
                        return FALSE;
                }
            } while (next != NULL);
            return TRUE;
        case CONDITION_HAND_CROSSES_LINE:
            return TRUE;
    }
}

s32 IsCameraAction(s16 type) {
    return type == 25 || type == 26 || type == 27 || type == 28 || type == 29 || type == 30 ||
           type == 31 || type == 32 || type == 41 || type == 39 || type == 40;
}

s32 IsCameraCondition(s16 type) {
    return type == 25 || type == 26 || type == 27 || type == 28 || type == 29 || type == 30 || type == 31 ||
           type == 32;
}

INCLUDE_ASM("asm/nonmatchings/puzzle", pad_80191114);

// linker junk that follows the last jump table emitted by PuzzleEvaluateCondition
extern const u32 D_80109A48[] = { 0x00000000, 0x00000000 };

PORT_C_END
