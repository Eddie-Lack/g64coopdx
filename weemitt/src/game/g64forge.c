/* g64coopdx: the Forge's objects (g64forge.h): the list of what an edit may change, and the moves and turns. The
   parking of a player who edits is in g64players.c, with the players' slots. */
PORT_C_BEGIN
#include "common.h"
#include "actor.h"
#include "banks.h"
#include "collect.h"
#include "collision.h"
#include "enums.h"
#include "game.h"
#include "jalloc.h"
#include "maths.h"
#include "overlay.h"
#include "sound.h"
#include "platform.h"
#include "g64players.h"
#include "g64forge.h"

void GetQuaternionFromXYZRot(Quat *quat, Vec3 *rot);

void QuaternionToMatrix(Quat *squat, Matrix *dmatrix);
void AddActor(Actor *actor);
void SubActor(Actor *actor);
void AddSprite(GameSprite *sprite, GameSprite *after);
void SubSprite(GameSprite *sprite);
u32 UpdateCRC(char *ptr);
void RestartEnemy(Enemy *enemy, f32 xpos, f32 ypos, f32 zpos, s32 tag, f32 initYRot, s32 enemyType);
void InitActorStructures(Actor *tempActor, s32 initFlags);
extern PTR32(char) nmeObjectName[];
extern PTR32(char) collectableFileName[];
extern SpriteAnim garibAnimation[];
extern s32 numGaribs;
/* g64coopdx's own (g64packbanks.c, g64players.c, platform.c, parse.c). */
ObjectInstance *G64PackObject(u32 id);
s32 G64SpriteTextureMissing(Object *obj);
s32 G64AnyPlayerHolds(Actor *a);
void G64PlatformDetach(Platform *platform);
s32 G64ParseObject(u8 *data, Platform **made);

/* ---- Refs. A platform, a garib and a pick-up get theirs when the game puts them in its list (AddPlatform, AddGarib,
   AddCollectable): the count of those made before them in this level. The game's lists change while a level runs:
   a taken pick-up is freed, a broken platform is taken out, a new pick-up goes to the list's head. A ref stays with
   its object. An enemy's ref is its place in the game's table, which never changes.

   These tables lie outside the game's memory, with the game's other variables in a savestate. They hold no place
   in the program: a pointer here is an offset in the game's memory. */
static PTR32(Platform) platformOf[G64_FORGE_SLOTS];
static PTR32(Garib) garibOf[G64_FORGE_SLOTS];
static PTR32(Collectable) pickupOf[G64_FORGE_SLOTS];
static s32 made[G64_FORGE_KINDS];
/* The offset of the level file's token that made each object, plus 1, or 0 for one made while the level runs. */
static u32 fileAt[G64_FORGE_KINDS][G64_FORGE_SLOTS];
static u8 state[G64_FORGE_KINDS][G64_FORGE_SLOTS];
static s32 parseAt;
/* The edits carried out in this level. While it is 0, the Forge has changed nothing. */
static u32 edits;
/* The level's last static block when its file was read, and the blocks that the adds have taken since. A saved
   level makes every added object again while its file is read, and the parser stops a file at a set number of
   blocks (parse.c, G64_PARSE_BLOCKS). */
static s32 parsedBlocks, addedBlocks;
/* The calls of JallocAlloc (jalloc.c). An add reads how many it made. */
extern s32 g64JallocCalls;

void G64ForgeLevelStart(void) {
    s32 k, i;
    for (k = 0; k < G64_FORGE_KINDS; k++)
        for (i = 0; i < G64_FORGE_SLOTS; i++)
            state[k][i] = 0;
    for (i = 0; i < G64_FORGE_SLOTS; i++)
        fileAt[G64_FORGE_ENEMY][i] = 0;
    parseAt = 0;
    edits = 0;
    parsedBlocks = addedBlocks = 0;
}

void G64ForgeParsed(void) {
    parsedBlocks = jallocControl.lastStatic;
}

void G64ForgeParseAt(s32 at) {
    parseAt = at;
}

void G64ForgePlatformsReset(void) {
    made[G64_FORGE_PLATFORM] = 0;
}

void G64ForgeGaribsReset(void) {
    made[G64_FORGE_GARIB] = 0;
}

void G64ForgePickupsReset(void) {
    made[G64_FORGE_PICKUP] = 0;
}

/* The next ref of a kind, or -1 when the kind's refs are used up: the object then has none. */
static s32 next_ref(s32 kind) {
    s32 n = made[kind];
    if (n >= G64_FORGE_SLOTS)
        return -1;
    made[kind] = n + 1;
    fileAt[kind][n] = (u32)parseAt;
    state[kind][n] = 0;
    return n;
}

void G64ForgePlatformMade(Platform *platform) {
    s32 n = next_ref(G64_FORGE_PLATFORM);
    if (n >= 0)
        platformOf[n] = platform;
}

void G64ForgeGaribMade(Garib *garib) {
    s32 n = next_ref(G64_FORGE_GARIB);
    if (n >= 0)
        garibOf[n] = garib;
}

void G64ForgePickupMade(Collectable *pickup) {
    s32 n = next_ref(G64_FORGE_PICKUP);
    if (n >= 0)
        pickupOf[n] = pickup;
}

void G64ForgeEnemyMade(s32 index) {
    if (index >= 0 && index < G64_FORGE_SLOTS) {
        fileAt[G64_FORGE_ENEMY][index] = (u32)parseAt;
        state[G64_FORGE_ENEMY][index] = 0;
    }
}

void G64ForgePlatformGone(Platform *platform) {
    s32 i;
    for (i = 0; i < made[G64_FORGE_PLATFORM]; i++)
        if ((Platform *)platformOf[i] == platform)
            platformOf[i] = NULL;
}

void G64ForgePickupGone(Collectable *pickup) {
    s32 i;
    for (i = 0; i < made[G64_FORGE_PICKUP]; i++)
        if ((Collectable *)pickupOf[i] == pickup)
            pickupOf[i] = NULL;
}

static Platform *platform_at(s32 index) {
    return index >= 0 && index < made[G64_FORGE_PLATFORM] ? (Platform *)platformOf[index] : NULL;
}

static Collectable *pickup_at(s32 index) {
    return index >= 0 && index < made[G64_FORGE_PICKUP] ? (Collectable *)pickupOf[index] : NULL;
}

/* A garib and the group that holds it. */
static Garib *garib_at(s32 index, GaribGroup **group) {
    Garib *garib = index >= 0 && index < made[G64_FORGE_GARIB] ? (Garib *)garibOf[index] : NULL;
    GaribGroup *g;
    Garib *b;
    if (!garib)
        return NULL;
    for (g = garibGroupList.head.next; g != &garibGroupList.head && g != NULL; g = g->next)
        for (b = g->garibs.head.next; b != &g->garibs.head && b != NULL; b = b->next)
            if (b == garib) {
                *group = g;
                return garib;
            }
    return NULL;
}

/* An object's state, or NULL for a ref that can name none. */
static u8 *state_of(u16 ref) {
    s32 kind = ref >> 12, index = ref & 0xFFF;
    return kind < G64_FORGE_KINDS && index < G64_FORGE_SLOTS ? &state[kind][index] : NULL;
}

s32 G64ForgeGaribDeleted(Garib *garib) {
    s32 i;
    if (!edits)
        return 0;
    for (i = 0; i < made[G64_FORGE_GARIB]; i++)
        if ((Garib *)garibOf[i] == garib)
            return (state[G64_FORGE_GARIB][i] & G64_FORGE_DELETED) != 0;
    return 0;
}

s32 G64ForgeEnemyDeleted(s32 index) {
    return edits && index >= 0 && index < G64_FORGE_SLOTS && (state[G64_FORGE_ENEMY][index] & G64_FORGE_DELETED);
}

/* ---- Which objects an edit may change */

static s32 has_child(const Platform *platform) {
    Platform *p;
    for (p = platformList.head.next; p != &platformList.head && p != NULL; p = p->next)
        if (p->parent == platform)
            return 1;
    return 0;
}

/* A platform's turn is about the vertical axis alone. */
static s32 upright(const Platform *p) {
    return p->actor.rotQuat.x == 0.0f && p->actor.rotQuat.z == 0.0f;
}

/* G64_FORGE_MOVABLE and G64_FORGE_TURNABLE for a platform. Platforms with parts that hold places in the world, or
   that follow another platform, stay as they are. */
static s32 platform_flags(const Platform *p) {
    s32 flags;
    if ((p->flags & 0x84) || p->actor.inst == NULL || p->actor.faces == NULL || p->actor.inst->obj == NULL
        || p->actor.inst->obj->mesh == NULL)
        return 0;
    if (p->parent || p->orbit || p->push || p->scale || p->link || p->crumble || p->confine || p->fan || p->teleport
        || p->catapult || p->restartGate || has_child(p))
        return 0;
    if (p->path && p->path->numPoints < 1)
        return 0;
    flags = G64_FORGE_MOVABLE;
    if (!p->motion && upright(p))
        flags |= G64_FORGE_TURNABLE;
    if (p->path)
        flags |= G64_FORGE_PATH;
    if (p->flags & 0x20000)
        flags |= G64_FORGE_STATIC;
    /* A puzzle may name a platform with a tag. A level without it could read a platform that isn't there. An exit
       stays too: the game's exits keep taking players out when they are not drawn, and some stand at one place
       with a second exit that no edit can change. */
    if (!p->tag && !p->exitType)
        flags |= G64_FORGE_DELETABLE;
    return flags;
}

static s32 platform_static(const Platform *p) {
    return (p->flags & 0x20000) != 0;
}

/* A path platform's anchor is its first path point; every other platform's is its own place. */
static Vec3 *platform_anchor(Platform *p) {
    if (p->path && p->path->numPoints >= 1 && p->path->points[0])
        return &p->path->points[0]->pos;
    return &p->actor.pos;
}

/* The enemies' names (the list of weemitt's developer view, devview.c). */
static const struct {
    s16 type;
    const char *name;
} enemyNames[] = {
    {SNEEZY, "Sneezy"}, {BOVVA, "Bovva"}, {CANNONBALL, "Cannonball"}, {SAMTEX, "Samtex"}, {MALLET, "Mallet"},
    {GENERALWU, "General Wu"}, {LIONFISH, "Lionfish"}, {CHESTER, "Chester"}, {KEG, "Keg"}, {REGGIE, "Reggie"},
    {SWISH, "Swish"}, {KNIGHT, "Knight"}, {ROBES, "Robes"}, {FUMBLE, "Fumble"}, {MIKE, "Mike"}, {RAPTOR, "Raptor"},
    {CRUMPET, "Crumpet"}, {TRACEY, "Tracey"}, {YOOFOW, "Yoofow"}, {OPEC, "Opec"}, {CYMON, "Cymon"},
    {SUCKER, "Sucker"}, {BUGLE, "Bugle"}, {DENIS, "Denis"}, {CHUCK, "Chuck"}, {HUBCHICKEN, "Hub chicken"},
    {FRANKIE, "Frankie"}, {KLOSET, "Kloset"}, {FLANNEL, "Flannel"}, {SELWYN_WHALE, "Selwyn whale"},
    {SELWYN_CRAB, "Selwyn crab"}, {SELWYN_FISH, "Selwyn fish"}, {ROBOT, "Robot"}, {EVIL_ROBOT, "Evil robot"},
    {SPANK, "Spank"}, {BABY_SPANK, "Baby Spank"}, {EVIL_GLOVE, "Evil glove"}, {DIBBER, "Dibber"}, {FLY, "Fly"},
    {SNAIL, "Snail"}, {BIGFISH, "Big fish"}, {LITTLEFISH, "Little fish"}, {LADYBIRD, "Ladybird"},
    {WEEVIL, "Weevil"}, {CATERPILLAR, "Caterpillar"}, {BUTTERFLY, "Butterfly"}, {SPIDER, "Spider"}, {BAT, "Bat"},
    {FROG, "Frog"}, {DRAGFLY, "Dragonfly"}, {NME_FROG, "Frog"},
};

/* The enemy types an edit may add or delete: those that the game's ordinary levels place.
   Each runs on its own. The others belong to one level: a boss and its parts, the hub's chicken, the evil glove.
   Their code reads that level's own objects (nmeprocess2.c), and the level ends when they are gone. */
static s32 enemy_plain(s32 type) {
    switch (type) {
        case BOVVA: case CANNONBALL: case SAMTEX: case MALLET: case GENERALWU: case LIONFISH: case CHESTER:
        case REGGIE: case SWISH: case KNIGHT: case ROBES: case FUMBLE: case MIKE: case RAPTOR: case CRUMPET:
        case TRACEY: case YOOFOW: case OPEC: case CYMON: case SUCKER: case BUGLE: case DENIS: case CHUCK:
        case DIBBER: case FLY: case SNAIL: case LITTLEFISH: case LADYBIRD: case WEEVIL: case CATERPILLAR:
        case BUTTERFLY: case SPIDER: case BAT: case FROG: case DRAGFLY:
            return 1;
        default:
            return 0;
    }
}

static void set_name(G64ForgeObject *o, const char *name, s32 max) {
    s32 i;
    for (i = 0; i < max && i < (s32)sizeof(o->name) - 1 && name[i] >= 0x20 && name[i] < 0x7F; i++)
        o->name[i] = name[i];
    o->name[i] = 0;
}

static void set_vec(f32 out[3], const Vec3 *v) {
    out[0] = v->x;
    out[1] = v->y;
    out[2] = v->z;
}

static void clear_object(G64ForgeObject *o, s32 kind, s32 index) {
    s32 i;
    for (i = 0; i < (s32)sizeof(*o); i++)
        ((u8 *)o)[i] = 0;
    o->ref = G64_FORGE_REF(kind, index);
    o->kind = (u8)kind;
    o->qw = 1.0f;
    o->fileAt = fileAt[kind][index];
    o->state = state[kind][index];
    o->what = G64_FORGE_WHAT(kind, G64_FORGE_NO_WHAT);
}

/* ---- The level's object banks, as one list: what a platform can be made of. */

static ObjectBankEntry *bank_entry(s32 index) {
    s32 x, n = 0;
    if (index < 0)
        return NULL;
    for (x = 0; x < 5; x++) {
        if (!objectBanks[x].data || objectBanks[x].count <= 0)
            continue;
        if (index < n + objectBanks[x].count)
            return &objectBanks[x].entries[index - n];
        n += objectBanks[x].count;
    }
    return NULL;
}

static s32 bank_index(ObjectInstance *inst) {
    s32 x, y, n = 0;
    for (x = 0; x < 5; x++) {
        if (!objectBanks[x].data || objectBanks[x].count <= 0)
            continue;
        for (y = 0; y < objectBanks[x].count; y++)
            if ((ObjectInstance *)objectBanks[x].entries[y].inst == inst)
                return n + y < G64_FORGE_NO_WHAT ? n + y : G64_FORGE_NO_WHAT;
        n += objectBanks[x].count;
    }
    return G64_FORGE_NO_WHAT;
}

/* An object by its id, as FindObject finds it, without FindObject's end of the level for one that is missing. */
static ObjectInstance *find_object(u32 id) {
    s32 x, y;
    for (x = 0; x < 5; x++)
        if (objectBanks[x].data)
            for (y = 0; y < objectBanks[x].count; y++)
                if (objectBanks[x].entries[y].crc == id)
                    return (ObjectInstance *)objectBanks[x].entries[y].inst;
    return G64PackObject(id);
}

static s32 usable(ObjectInstance *inst) {
    return inst != NULL && inst->obj != NULL && inst->obj->mesh != NULL && !G64SpriteTextureMissing(inst->obj);
}

static void describe_platform(Platform *p, s32 index, G64ForgeObject *o) {
    clear_object(o, G64_FORGE_PLATFORM, index);
    o->flags = (u8)platform_flags(p);
    if (p->exitType)
        o->flags |= G64_FORGE_EXIT;
    o->type = p->actor.type;
    set_vec(o->anchor, platform_anchor(p));
    set_vec(o->draw, &p->actor.pos);
    o->radius = p->actor.radius;
    o->qy = p->actor.rotQuat.y;
    o->qw = p->actor.rotQuat.w;
    o->tagged = p->tag != 0;
    if (p->actor.inst && p->actor.inst->obj) {
        set_name(o, p->actor.inst->obj->name, 8);
        o->what = G64_FORGE_WHAT(G64_FORGE_PLATFORM, bank_index((ObjectInstance *)p->actor.inst));
    }
}

static s32 enemy_live(const Enemy *e) {
    return e->actor.inst != NULL && e->actor.active;
}

static void describe_enemy(Enemy *e, s32 index, G64ForgeObject *o) {
    u32 i;
    clear_object(o, G64_FORGE_ENEMY, index);
    o->flags = enemy_live(e) ? G64_FORGE_MOVABLE | G64_FORGE_TURNABLE : 0;
    if (enemy_live(e) && e->actor.active == 1 && enemy_plain(e->actor.type))
        o->flags |= G64_FORGE_DELETABLE;
    o->type = e->actor.type;
    o->tagged = e->brain.tag != 0;
    o->startYaw = e->brain.startRot;
    if (enemy_plain(e->actor.type))
        o->what = G64_FORGE_WHAT(G64_FORGE_ENEMY, e->actor.type);
    set_vec(o->anchor, &e->brain.startPos);
    set_vec(o->draw, &e->actor.pos);
    o->radius = e->actor.radius;
    o->yaw = e->actor.rot.y;
    for (i = 0; i < sizeof(enemyNames) / sizeof(enemyNames[0]); i++)
        if (enemyNames[i].type == e->actor.type)
            set_name(o, enemyNames[i].name, 19);
}

/* A garib that is there to take: it falls (1) or rests (-1). */
static s32 garib_live(const Garib *g) {
    return g->active == 1 || g->active == -1;
}

static void describe_garib(Garib *g, s32 index, G64ForgeObject *o) {
    clear_object(o, G64_FORGE_GARIB, index);
    o->flags = garib_live(g) ? G64_FORGE_MOVABLE | G64_FORGE_DELETABLE : 0;
    o->type = g->type;
    o->what = G64_FORGE_WHAT(G64_FORGE_GARIB, g->type & 3);
    set_vec(o->anchor, &g->sprite.pos);
    set_vec(o->draw, &g->sprite.pos);
    o->radius = 10.0f;
}

static void describe_pickup(Collectable *c, s32 index, G64ForgeObject *o) {
    clear_object(o, G64_FORGE_PICKUP, index);
    o->flags = c->active && c->actor.shadow ? G64_FORGE_MOVABLE : 0;
    if (o->flags && c->timer == 0)
        o->flags |= G64_FORGE_DELETABLE;
    o->type = c->type;
    if (c->type < NUMPICKUPS)
        o->what = G64_FORGE_WHAT(G64_FORGE_PICKUP, c->type);
    set_vec(o->anchor, &c->actor.pos);
    set_vec(o->draw, &c->actor.pos);
    o->radius = 10.0f;
}

/* The objects, in the order of their refs. all: the deleted ones too, and those that aren't there to pick. */
static s32 list_objects(G64ForgeObject *out, s32 max, s32 all) {
    GaribGroup *group;
    s32 n = 0, i;
    for (i = 0; i < made[G64_FORGE_PLATFORM]; i++) {
        Platform *p = platform_at(i);
        s32 deleted = state[G64_FORGE_PLATFORM][i] & G64_FORGE_DELETED;
        if (n < max && p && p->actor.inst != NULL && (all || (!deleted && !(p->flags & 0x84))))
            describe_platform(p, i, &out[n++]);
    }
    for (i = 0; i < numberOfEnemies && i < G64_FORGE_SLOTS; i++)
        if (n < max && (all || (enemy_live(&enemies[i]) && !(state[G64_FORGE_ENEMY][i] & G64_FORGE_DELETED))))
            describe_enemy(&enemies[i], i, &out[n++]);
    for (i = 0; i < made[G64_FORGE_GARIB]; i++) {
        Garib *g = garib_at(i, &group);
        if (n < max && g && (all || garib_live(g)))
            describe_garib(g, i, &out[n++]);
    }
    for (i = 0; i < made[G64_FORGE_PICKUP]; i++) {
        Collectable *c = pickup_at(i);
        if (n < max && c && (all || c->active))
            describe_pickup(c, i, &out[n++]);
    }
    return n;
}

s32 G64ForgeObjects(G64ForgeObject *out, s32 max) {
    return list_objects(out, max, 0);
}

s32 G64ForgeAll(G64ForgeObject *out, s32 max) {
    return list_objects(out, max, 1);
}

s32 G64ForgeFind(u16 ref, G64ForgeObject *out) {
    s32 kind = ref >> 12, index = ref & 0xFFF;
    GaribGroup *group;
    if (index >= G64_FORGE_SLOTS)
        return 0;
    switch (kind) {
        case G64_FORGE_PLATFORM: {
            Platform *p = platform_at(index);
            if (!p)
                return 0;
            describe_platform(p, index, out);
            return 1;
        }
        case G64_FORGE_ENEMY:
            if (index >= numberOfEnemies)
                return 0;
            describe_enemy(&enemies[index], index, out);
            return 1;
        case G64_FORGE_GARIB: {
            Garib *g = garib_at(index, &group);
            if (!g)
                return 0;
            describe_garib(g, index, out);
            return 1;
        }
        case G64_FORGE_PICKUP: {
            Collectable *c = pickup_at(index);
            if (!c)
                return 0;
            describe_pickup(c, index, out);
            return 1;
        }
        default:
            return 0;
    }
}

/* ---- Moves */

/* 1 for a number an edit may use as a coordinate. NaN fails both tests. */
static s32 coord_ok(f32 v) {
    return v >= -G64_FORGE_MAX_COORD && v <= G64_FORGE_MAX_COORD;
}

/* A static platform's faces are places in the world that the game never builds again: they move with it. Only the
   plane's distance changes with a shift. */
static void shift_faces(Platform *p, const Vec3 *d) {
    s32 i, j, n = p->actor.inst->obj->mesh->numFaces;
    for (i = 0; i < n; i++) {
        CollFace *f = &p->actor.faces[i];
        for (j = 0; j < 3; j++) {
            f->edgeStart[j].x += d->x;
            f->edgeStart[j].y += d->y;
            f->edgeStart[j].z += d->z;
        }
        f->plane.d = -(f->edgeStart[0].x * f->plane.x + f->edgeStart[0].y * f->plane.y
                       + f->edgeStart[0].z * f->plane.z);
    }
}

static void move_platform(Platform *p, const Vec3 *to) {
    Vec3 *anchor = platform_anchor(p);
    Vec3 d;
    s32 i;
    d.x = to->x - anchor->x;
    d.y = to->y - anchor->y;
    d.z = to->z - anchor->z;
    if (p->path) {
        /* Each platform owns its path points (parse.c, PlatformAddPoint). */
        for (i = 0; i < p->path->numPoints && i < 20; i++)
            if (p->path->points[i]) {
                p->path->points[i]->pos.x += d.x;
                p->path->points[i]->pos.y += d.y;
                p->path->points[i]->pos.z += d.z;
            }
    }
    p->actor.pos.x += d.x, p->actor.pos.y += d.y, p->actor.pos.z += d.z;
    p->actor.prevPos.x += d.x, p->actor.prevPos.y += d.y, p->actor.prevPos.z += d.z;
    p->actor.platPrevPos.x += d.x, p->actor.platPrevPos.y += d.y, p->actor.platPrevPos.z += d.z;
    if (!p->path) {
        /* Without a path the anchor is the place itself: it takes the exact value, with no rounding from the sum. */
        p->actor.pos = *to;
    } else if (p->path->points[0]) {
        p->path->points[0]->pos = *to;
    }
    if (platform_static(p))
        shift_faces(p, &d);
    else
        RecalculatePlatformInfo(p);
}

static void move_enemy(Enemy *e, const Vec3 *to) {
    Vec3 d;
    d.x = to->x - e->brain.startPos.x;
    d.y = to->y - e->brain.startPos.y;
    d.z = to->z - e->brain.startPos.z;
    e->actor.pos.x += d.x, e->actor.pos.y += d.y, e->actor.pos.z += d.z;
    e->actor.prevPos.x += d.x, e->actor.prevPos.y += d.y, e->actor.prevPos.z += d.z;
    e->brain.target.x += d.x, e->brain.target.y += d.y, e->brain.target.z += d.z;
    /* The box an enemy keeps to, when it has one. */
    if (e->brain.area.size.x > 0.0f) {
        e->brain.area.pos.x += d.x, e->brain.area.pos.y += d.y, e->brain.area.pos.z += d.z;
    }
    e->brain.startPos = *to;
}

/* A garib's height over the ground and its group's middle and reach, as the level's parser sets them (parse.c). */
static void move_garib(Garib *garib, GaribGroup *group, const Vec3 *to) {
    Platform *platform;
    Garib *g;
    f32 radius = 1.0f, dist;
    garib->sprite.pos = *to;
    garib->velY = 0.0f;
    garib->altitude = Altitude(&garib->sprite.pos, PORT_OUT(Vec3, &garib->normal), &platform, 0);
    if (group->garibs.count < 1)
        return;
    ZERO_VECTOR(&group->pos);
    for (g = group->garibs.head.prev; g != &group->garibs.head && g != NULL; g = g->prev) {
        ADD_TO_VECTOR(&group->pos, &g->sprite.pos);
    }
    SCALE_VECTOR(&group->pos, 1.0f / group->garibs.count);
    for (g = group->garibs.head.prev; g != &group->garibs.head && g != NULL; g = g->prev) {
        dist = DistanceBetweenPoints(&group->pos, &g->sprite.pos);
        if (radius < dist)
            radius = dist;
    }
    group->radius = radius + 30.0f;
}

static void move_pickup(Collectable *c, const Vec3 *to) {
    Platform *platform;
    c->actor.pos = *to;
    c->actor.prevPos = *to;
    c->actor.shadow->altitude = Altitude(&c->actor.pos, PORT_OUT(Vec3, &c->actor.shadow->floor), &platform, 0);
}

s32 G64ForgeMove(s32 player, u16 ref, f32 x, f32 y, f32 z) {
    s32 kind = ref >> 12, index = ref & 0xFFF;
    Vec3 to;
    u8 *st = state_of(ref);
    if (!G64ForgeParked(player) || !coord_ok(x) || !coord_ok(y) || !coord_ok(z) || !st
        || (*st & (G64_FORGE_LOCKED | G64_FORGE_DELETED)))
        return 0;
    to.x = x;
    to.y = y;
    to.z = z;
    switch (kind) {
        case G64_FORGE_PLATFORM: {
            Platform *p = platform_at(index);
            if (!p || !(platform_flags(p) & G64_FORGE_MOVABLE))
                return 0;
            move_platform(p, &to);
            break;
        }
        case G64_FORGE_ENEMY:
            if (index >= numberOfEnemies || !enemy_live(&enemies[index]))
                return 0;
            move_enemy(&enemies[index], &to);
            break;
        case G64_FORGE_GARIB: {
            GaribGroup *group;
            Garib *g = garib_at(index, &group);
            if (!g || !garib_live(g))
                return 0;
            /* A garib at rest falls again from its new place, when its group lets it. */
            g->active = 1;
            move_garib(g, group, &to);
            break;
        }
        case G64_FORGE_PICKUP: {
            Collectable *c = pickup_at(index);
            if (!c || !c->active || !c->actor.shadow)
                return 0;
            move_pickup(c, &to);
            break;
        }
        default:
            return 0;
    }
    *st |= G64_FORGE_EDITED;
    edits++;
    return 1;
}

/* ---- Turns */

/* v turned from the old turn to the new one: back through the old matrix (its transpose), then through the new, in
   the order CalculatePlatformInfo uses the matrix (platform.c). */
static void turn_vec(Vec3 *v, const Matrix *from, const Matrix *to) {
    f32 x = from->m[0][0] * v->x + from->m[0][1] * v->y + from->m[0][2] * v->z;
    f32 y = from->m[1][0] * v->x + from->m[1][1] * v->y + from->m[1][2] * v->z;
    f32 z = from->m[2][0] * v->x + from->m[2][1] * v->y + from->m[2][2] * v->z;
    v->x = to->m[0][0] * x + to->m[1][0] * y + to->m[2][0] * z;
    v->y = to->m[0][1] * x + to->m[1][1] * y + to->m[2][1] * z;
    v->z = to->m[0][2] * x + to->m[1][2] * y + to->m[2][2] * z;
}

/* A static platform's faces turn with it, about its place. The edges' lengths stay, and with them the marks that
   CheckForInnerEdges left there. The plane's own numbers follow CalculatePlaneInfoWithEdgeLens (collision.c). */
static void turn_faces(Platform *p, const Matrix *from, const Matrix *to) {
    s32 i, j, n = p->actor.inst->obj->mesh->numFaces;
    for (i = 0; i < n; i++) {
        CollFace *f = &p->actor.faces[i];
        Vec3 normal;
        f32 m;
        for (j = 0; j < 3; j++) {
            SUB_FROM_VECTOR(&f->edgeStart[j], &p->actor.pos);
            turn_vec(&f->edgeStart[j], from, to);
            ADD_TO_VECTOR(&f->edgeStart[j], &p->actor.pos);
            turn_vec(&f->edgeDir[j], from, to);
        }
        normal.x = f->plane.x, normal.y = f->plane.y, normal.z = f->plane.z;
        turn_vec(&normal, from, to);
        f->plane.x = normal.x, f->plane.y = normal.y, f->plane.z = normal.z;
        f->plane.d = -(f->edgeStart[0].x * f->plane.x + f->edgeStart[0].y * f->plane.y
                       + f->edgeStart[0].z * f->plane.z);
        m = MAX(ABS(f->plane.x), MAX(ABS(f->plane.y), ABS(f->plane.z)));
        if (m == ABS(f->plane.x)) {
            f->axis[0] = 1;
            f->axis[1] = 2;
        } else if (m == ABS(f->plane.y)) {
            f->axis[0] = 2;
            f->axis[1] = 0;
        } else {
            f->axis[0] = 0;
            f->axis[1] = 1;
        }
        f->proj[0] = (&f->edgeStart[1].x)[f->axis[0]] - (&f->edgeStart[0].x)[f->axis[0]];
        f->proj[1] = (&f->edgeStart[2].x)[f->axis[0]] - (&f->edgeStart[0].x)[f->axis[0]];
        f->proj[2] = (&f->edgeStart[1].x)[f->axis[1]] - (&f->edgeStart[0].x)[f->axis[1]];
        f->proj[3] = (&f->edgeStart[2].x)[f->axis[1]] - (&f->edgeStart[0].x)[f->axis[1]];
    }
}

s32 G64ForgeTurn(s32 player, u16 ref, f32 qy, f32 qw, f32 yaw) {
    s32 kind = ref >> 12, index = ref & 0xFFF;
    f32 len;
    u8 *st = state_of(ref);
    if (!G64ForgeParked(player) || !st || (*st & (G64_FORGE_LOCKED | G64_FORGE_DELETED)))
        return 0;
    if (kind == G64_FORGE_PLATFORM) {
        Platform *p = platform_at(index);
        Matrix from, to;
        Quat q;
        /* The quaternion must be a turn: of length 1, near enough. NaN fails. */
        len = qy * qy + qw * qw;
        if (!(len > 0.998f && len < 1.002f))
            return 0;
        if (!p || !(platform_flags(p) & G64_FORGE_TURNABLE))
            return 0;
        q.x = 0.0f;
        q.y = qy;
        q.z = 0.0f;
        q.w = qw;
        if (platform_static(p)) {
            QuaternionToMatrix(&p->actor.rotQuat, &from);
            QuaternionToMatrix(&q, &to);
            turn_faces(p, &from, &to);
            p->actor.rotQuat = q;
        } else {
            p->actor.rotQuat = q;
            RecalculatePlatformInfo(p);
        }
        *st |= G64_FORGE_EDITED;
        edits++;
        return 1;
    }
    if (kind == G64_FORGE_ENEMY) {
        Enemy *e;
        if (index >= numberOfEnemies || !enemy_live(&enemies[index]) || !(yaw >= -7.0f && yaw <= 7.0f))
            return 0;
        e = &enemies[index];
        e->actor.rot.y = yaw;
        e->actor.rotAim.y = yaw;
        /* -1 means the enemy has no starting turn (enemy.c). */
        if (e->brain.startRot != -1.0f)
            e->brain.startRot = yaw;
        /* The draw uses the quaternion. An enemy that isn't updated (far from every glove) would keep the old one;
           MoveActor sets it the same way. */
        if (!(e->actor.flags & 0x4000))
            GetQuaternionFromXYZRot(&e->actor.rotQuat, &e->actor.rot);
        *st |= G64_FORGE_EDITED;
        edits++;
        return 1;
    }
    return 0;
}

/* ---- Locks */

s32 G64ForgeLock(s32 player, u16 ref, s32 on) {
    G64ForgeObject o;
    u8 *st = state_of(ref);
    if (!G64ForgeParked(player) || !st || (*st & G64_FORGE_DELETED) || !G64ForgeFind(ref, &o))
        return 0;
    if (((*st & G64_FORGE_LOCKED) != 0) == (on != 0))
        return 0;
    *st = on ? *st | G64_FORGE_LOCKED : *st & ~G64_FORGE_LOCKED;
    edits++;
    return 1;
}

/* ---- Deleting. A deleted object stays in the game's lists and in memory, with its ref. The game no longer draws
   it, collides with it, runs it or counts it. An undo brings back the same object. */

s32 G64ForgeDelete(s32 player, u16 ref) {
    s32 kind = ref >> 12, index = ref & 0xFFF;
    u8 *st = state_of(ref);
    if (!G64ForgeParked(player) || !st || (*st & (G64_FORGE_LOCKED | G64_FORGE_DELETED)))
        return 0;
    switch (kind) {
        case G64_FORGE_PLATFORM: {
            Platform *p = platform_at(index);
            s32 flags = p ? platform_flags(p) : 0;
            if (!(flags & G64_FORGE_MOVABLE) || !(flags & G64_FORGE_DELETABLE))
                return 0;
            G64PlatformDetach(p);
            SubActor(&p->actor);
            /* The game's collision leaves out a platform with this flag (collision.c). The faces stay. */
            p->flags |= 4;
            break;
        }
        case G64_FORGE_ENEMY: {
            Enemy *e;
            if (index >= numberOfEnemies)
                return 0;
            e = &enemies[index];
            if (!enemy_live(e) || e->actor.active != 1 || !enemy_plain(e->actor.type) || G64AnyPlayerHolds(&e->actor))
                return 0;
            if (e->samples[0].handle)
                StopContinuousSample(&e->samples[0]);
            if (e->samples[1].handle)
                StopContinuousSample(&e->samples[1]);
            SubActor(&e->actor);
            e->actor.active = 0;
            /* An enemy that leaves a garib counts as one of the level's garibs (parse.c). */
            if (e->actor.type >= 0 && e->actor.type < 59 && (enemyStats[e->actor.type].flags & 0x40))
                numGaribs--;
            break;
        }
        case G64_FORGE_GARIB: {
            GaribGroup *group;
            Garib *g = garib_at(index, &group);
            if (!g || !garib_live(g))
                return 0;
            SubSprite(&g->sprite);
            g->active = 0;
            if (g->type != EXTRA_LIFE)
                numGaribs--;
            break;
        }
        case G64_FORGE_PICKUP: {
            Collectable *c = pickup_at(index);
            if (!c || !c->active || !c->actor.shadow || c->timer != 0)
                return 0;
            SubActor(&c->actor);
            c->active = 0;
            break;
        }
        default:
            return 0;
    }
    *st |= G64_FORGE_DELETED;
    edits++;
    return 1;
}

s32 G64ForgeRestore(s32 player, u16 ref) {
    s32 kind = ref >> 12, index = ref & 0xFFF;
    u8 *st = state_of(ref);
    if (!G64ForgeParked(player) || !st || !(*st & G64_FORGE_DELETED))
        return 0;
    switch (kind) {
        case G64_FORGE_PLATFORM: {
            Platform *p = platform_at(index);
            if (!p)
                return 0;
            p->flags &= ~4;
            AddActor(&p->actor);
            if (!platform_static(p))
                RecalculatePlatformInfo(p);
            break;
        }
        case G64_FORGE_ENEMY: {
            Enemy *e;
            if (index >= numberOfEnemies)
                return 0;
            e = &enemies[index];
            /* The enemy starts again at its home, as after a restart (RestartPlayer). */
            e->actor.active = 1;
            RestartEnemy(e, e->brain.startPos.x, e->brain.startPos.y, e->brain.startPos.z, e->brain.tag,
                         e->brain.startRot, e->actor.type);
            AddActor(&e->actor);
            if (e->actor.type >= 0 && e->actor.type < 59 && (enemyStats[e->actor.type].flags & 0x40))
                numGaribs++;
            break;
        }
        case G64_FORGE_GARIB: {
            GaribGroup *group;
            Garib *g = garib_at(index, &group);
            Vec3 at;
            if (!g)
                return 0;
            g->active = 1;
            AddSprite(&g->sprite, NULL);
            if (g->type != EXTRA_LIFE)
                numGaribs++;
            at = g->sprite.pos;
            move_garib(g, group, &at);
            break;
        }
        case G64_FORGE_PICKUP: {
            Collectable *c = pickup_at(index);
            if (!c)
                return 0;
            AddActor(&c->actor);
            c->active = 1;
            break;
        }
        default:
            return 0;
    }
    *st &= ~G64_FORGE_DELETED;
    edits++;
    return 1;
}

/* ---- Adding. An added object is made from the level file's own tokens, through the parser's handlers, as a level
   file with those tokens would make it. Each machine reads the same tokens with the same heap, so each makes the
   same object. */

/* What the game's heap must keep free after an add, and the most faces of a platform's mesh. The parser asks the
   same of a level file (parse.c, G64_PARSE_FREE). */
#define FORGE_FREE (4 * 1024 * 1024)
#define FORGE_BLOCKS 64
#define FORGE_FACES 2000
#define FORGE_PICKUPS 128

static u8 *put16(u8 *d, s32 v) {
    d[0] = (u8)(v >> 8);
    d[1] = (u8)v;
    return d + 2;
}

static u8 *put32(u8 *d, u32 v) {
    d[0] = (u8)(v >> 24);
    d[1] = (u8)(v >> 16);
    d[2] = (u8)(v >> 8);
    d[3] = (u8)v;
    return d + 4;
}

static u8 *putf(u8 *d, f32 v) {
    union {
        f32 f;
        u32 u;
    } bits;
    bits.f = v;
    return put32(d, bits.u);
}

static u8 *put_place(u8 *d, const f32 pos[3]) {
    d = putf(d, pos[0]);
    d = putf(d, pos[1]);
    return putf(d, pos[2]);
}

s32 G64ForgeTokens(u16 what, const f32 pos[3], f32 yaw, u8 *out, s32 max) {
    s32 kind = what >> 12, index = what & 0xFFF, i;
    u8 *d = out;
    if (max < G64_FORGE_TOKENS_MAX)
        return 0;
    switch (kind) {
        case G64_FORGE_PLATFORM: {
            ObjectBankEntry *e = bank_entry(index);
            ObjectInstance *inst = e ? (ObjectInstance *)e->inst : NULL;
            if (!inst || !inst->obj)
                return 0;
            d = put16(d, TOKEN_PLATFORM);
            d = put32(d, e->crc);
            for (i = 0; i < 8; i++)
                *d++ = (u8)inst->obj->name[i];
            /* The turn comes before the place: the place's token builds the collision (parse.c). */
            if (yaw != 0.0f) {
                d = put16(d, TOKEN_LANDROT);
                d = putf(d, 0.0f);
                d = putf(d, yaw);
                d = putf(d, 0.0f);
            }
            d = put16(d, TOKEN_POS);
            d = put_place(d, pos);
            break;
        }
        case G64_FORGE_ENEMY:
            if (index > 58)
                return 0;
            d = put16(d, TOKEN_ENEMY);
            d = put16(d, index);
            d = put16(d, 0);
            d = put_place(d, pos);
            d = putf(d, yaw);
            /* One instruction: rest, with no end. An enemy needs one (nmeprocess.c). */
            d = put16(d, TOKEN_NORMAL_INSTRUCTION);
            d = put16(d, 4);
            d = put16(d, 0);
            d = put32(d, 0);
            d = put32(d, 1);
            d = putf(d, 0.0f);
            d = putf(d, 0.0f);
            d = put32(d, 0);
            d = put16(d, 20);
            d = put16(d, TOKEN_END_ENEMY);
            break;
        case G64_FORGE_GARIB:
            if (index > 3)
                return 0;
            /* A group of its own, with no tag, there from the start. */
            d = put16(d, TOKEN_GARIBGROUP);
            d = put16(d, 0);
            d = put16(d, 1);
            d = put16(d, TOKEN_GARIB);
            d = put_place(d, pos);
            d = put16(d, index);
            d = put16(d, 0);
            break;
        case G64_FORGE_PICKUP:
            if (index >= NUMPICKUPS)
                return 0;
            d = put16(d, TOKEN_PICKUP);
            d = put16(d, index);
            d = put16(d, 300);
            d = put16(d, 300);
            d = put_place(d, pos);
            break;
        default:
            return 0;
    }
    return (s32)(d - out);
}

/* The parser's limit of blocks (parse.c, G64_PARSE_BLOCKS), and the most blocks that one object's tokens take. */
#define FORGE_PARSE_BLOCKS 1100
#define FORGE_OBJECT_BLOCKS 24

/* 1 while the level's file with every add would still be read to its end. */
static s32 file_fits(s32 more) {
    return parsedBlocks + addedBlocks + more < FORGE_PARSE_BLOCKS;
}

s32 G64ForgeSaveFits(void) {
    return gameInfo.mode != 13 && file_fits(0);
}

static s32 heap_fits(s32 need) {
    s32 free = jallocControl.heapSize - jallocControl.staticUsed - jallocControl.dynamicUsed;
    return free - need >= FORGE_FREE && JallocFreeBlocks() >= FORGE_BLOCKS && file_fits(FORGE_OBJECT_BLOCKS);
}

s32 G64ForgeCanAdd(u16 what) {
    s32 kind = what >> 12, index = what & 0xFFF;
    if (gameInfo.mode == 13)
        return 0;
    switch (kind) {
        case G64_FORGE_PLATFORM: {
            ObjectBankEntry *e = bank_entry(index);
            ObjectInstance *inst = e ? (ObjectInstance *)e->inst : NULL;
            s32 faces;
            if (!usable(inst) || made[G64_FORGE_PLATFORM] >= G64_FORGE_SLOTS)
                return 0;
            /* FindObject must find this same object under its id: the first of two with one id wins. */
            if (find_object(e->crc) != inst)
                return 0;
            faces = inst->obj->mesh->numFaces;
            return faces >= 1 && faces <= FORGE_FACES && heap_fits(faces * (s32)sizeof(CollFace) + 0x10000);
        }
        case G64_FORGE_ENEMY:
            if (!enemy_plain(index) || numberOfEnemies >= 30 || nmeObjectName[index] == NULL)
                return 0;
            return usable(find_object(UpdateCRC((char *)nmeObjectName[index]))) && heap_fits(0x40000);
        case G64_FORGE_GARIB:
            if (index > 3 || made[G64_FORGE_GARIB] >= G64_FORGE_SLOTS)
                return 0;
            return garibAnimation[index].frames != NULL && garibAnimation[index].frames->textures[0] != NULL
                   && heap_fits(0x1000);
        case G64_FORGE_PICKUP:
            /* The parser makes nothing for types 7 and 9 (parse.c). */
            if (index >= NUMPICKUPS || index == 7 || index == 9 || made[G64_FORGE_PICKUP] >= G64_FORGE_SLOTS
                || collectableList.count >= FORGE_PICKUPS || collectableFileName[index] == NULL)
                return 0;
            return usable(find_object(UpdateCRC((char *)collectableFileName[index]))) && heap_fits(0x10000);
        default:
            return 0;
    }
}

/* ---- The palette's platforms. The level's object banks hold every model of the level: its platforms, and also
   its ground, its sky, its enemies, the gloves and the game's own helpers. */

s32 G64GameObjectIds(u32 *ids, s32 max);

/* 1 for a model that the game finds by a name of its own (an enemy, a pick-up, a bullet, the sheet that fades the
   picture), or that the level uses as ground, background, water or a cameo. None of them is a platform. */
static s32 helper_model(ObjectInstance *inst, u32 id, const u32 *own, s32 owns) {
    Actor *a;
    s32 i;
    for (i = 0; i < owns; i++)
        if (own[i] == id)
            return 1;
    for (a = actorList.head.next; a != &actorList.head && a != NULL; a = a->next)
        if ((ObjectInstance *)a->inst == inst && a->type != PLAT_ACTOR)
            return 1;
    return 0;
}

/* 1 for a model that one of the level file's platforms uses. */
static s32 level_platform_model(ObjectInstance *inst) {
    s32 i;
    for (i = 0; i < made[G64_FORGE_PLATFORM]; i++) {
        Platform *p = platform_at(i);
        if (p && (ObjectInstance *)p->actor.inst == inst && !(state[G64_FORGE_PLATFORM][i] & G64_FORGE_ADDED))
            return 1;
    }
    return 0;
}

/* A model's size class, 0 to 3, from the farthest corner of its mesh. */
static s32 model_size(const Object *obj) {
    const Mesh *mesh = obj->mesh;
    const Vec3 *v = mesh ? (const Vec3 *)mesh->verts : NULL;
    f32 far = 0.0f, d;
    s32 i;
    if (!v)
        return 0;
    for (i = 0; i < mesh->numVerts; i++) {
        d = v[i].x * v[i].x + v[i].y * v[i].y + v[i].z * v[i].z;
        if (d > far)
            far = d;
    }
    return far < 40.0f * 40.0f ? 0 : far < 120.0f * 120.0f ? 1 : far < 400.0f * 400.0f ? 2 : 3;
}

/* The platforms: first the models that the level's own platforms use, then the other models of the banks, the
   small ones before the large ones. */
static s32 palette_platforms(G64ForgeChoice *out, s32 max) {
    u32 own[192];
    s32 owns = G64GameObjectIds(own, 192), pass, i, n = 0;
    u32 k;
    if (owns > 192)
        owns = 192;
    for (pass = 0; pass < 5; pass++)
        for (i = 0; i < G64_FORGE_NO_WHAT && n < max; i++) {
            ObjectBankEntry *e = bank_entry(i);
            ObjectInstance *inst;
            G64ForgeChoice *c = &out[n];
            G64ForgeObject named;
            s32 level;
            if (!e)
                break;
            inst = (ObjectInstance *)e->inst;
            /* Only what could be a platform is offered: an object with a mesh of faces. */
            if (!usable(inst) || inst->obj->mesh->numFaces < 1 || find_object(e->crc) != inst)
                continue;
            level = level_platform_model(inst);
            if (level != (pass == 0) || (!level && model_size(inst->obj) != pass - 1)
                || (!level && helper_model(inst, e->crc, own, owns)))
                continue;
            set_name(&named, inst->obj->name, 8);
            c->what = G64_FORGE_WHAT(G64_FORGE_PLATFORM, i);
            c->fits = (u8)G64ForgeCanAdd(c->what);
            c->size = (u8)(model_size(inst->obj) | (level ? G64_FORGE_CHOICE_LEVEL : 0));
            for (k = 0; k < sizeof(c->name); k++)
                c->name[k] = named.name[k];
            n++;
        }
    return n;
}

s32 G64ForgePalette(s32 kind, G64ForgeChoice *out, s32 max) {
    s32 n = 0, i, count = 0;
    u32 k;
    switch (kind) {
        case G64_FORGE_PLATFORM:
            return palette_platforms(out, max);
        case G64_FORGE_ENEMY:
            count = 59;
            break;
        case G64_FORGE_GARIB:
            count = 4;
            break;
        case G64_FORGE_PICKUP:
            count = NUMPICKUPS;
            break;
        default:
            return 0;
    }
    for (i = 0; i < count && n < max; i++) {
        G64ForgeChoice *c = &out[n];
        G64ForgeObject named;
        u16 what = G64_FORGE_WHAT(kind, i);
        named.name[0] = 0;
        if (kind == G64_FORGE_ENEMY) {
            if (!enemy_plain(i) || nmeObjectName[i] == NULL
                || !usable(find_object(UpdateCRC((char *)nmeObjectName[i]))))
                continue;
            for (k = 0; k < sizeof(enemyNames) / sizeof(enemyNames[0]); k++)
                if (enemyNames[k].type == i)
                    set_name(&named, enemyNames[k].name, 19);
        } else if (kind == G64_FORGE_PICKUP) {
            if (i == 7 || i == 9 || collectableFileName[i] == NULL
                || !usable(find_object(UpdateCRC((char *)collectableFileName[i]))))
                continue;
        }
        c->what = what;
        c->fits = (u8)G64ForgeCanAdd(what);
        c->size = 0;
        for (k = 0; k < sizeof(c->name); k++)
            c->name[k] = named.name[k];
        n++;
    }
    return n;
}

s32 G64ForgeAdd(s32 player, u16 what, f32 x, f32 y, f32 z) {
    u8 tokens[G64_FORGE_TOKENS_MAX + 2];
    s32 kind = what >> 12, n, index = -1;
    s32 before = kind == G64_FORGE_ENEMY ? numberOfEnemies : kind < G64_FORGE_KINDS ? made[kind] : 0;
    s32 calls = g64JallocCalls;
    Platform *platform = NULL, *under;
    f32 pos[3];
    if (!G64ForgeParked(player) || !coord_ok(x) || !coord_ok(y) || !coord_ok(z) || !G64ForgeCanAdd(what))
        return 0;
    pos[0] = x;
    pos[1] = y;
    pos[2] = z;
    n = G64ForgeTokens(what, pos, 0.0f, tokens, G64_FORGE_TOKENS_MAX);
    if (n <= 0)
        return 0;
    put16(tokens + n, 0x7D00);
    parseAt = 0;
    n = G64ParseObject(tokens, &platform);
    /* What the object took, also when the parser stopped halfway. */
    addedBlocks += g64JallocCalls - calls;
    if (!n)
        return 0;
    /* What the parser does once the whole file is read (ParseLandscapeFile), for this object alone. */
    switch (kind) {
        case G64_FORGE_PLATFORM:
            if (!platform || made[kind] != before + 1 || platform_at(before) != platform)
                return 0;
            /* It stands still: its collision faces are built once. */
            platform->flags |= 0x20000;
            /* This level gives each of its platforms a shadow in its first frame, and draws it in every frame
               after (DoPiratesBonus in boss.c, shadow.c). */
            if (gameInfo.level == PIRATESBONUS && platform->actor.shadow == NULL) {
                calls = g64JallocCalls;
                InitActorStructures(&platform->actor, 8);
                platform->actor.shadow->altitude =
                    Altitude(&platform->actor.pos, PORT_OUT(Vec3, &platform->actor.shadow->floor), &under, 0);
                addedBlocks += g64JallocCalls - calls;
            }
            index = before;
            break;
        case G64_FORGE_ENEMY:
            if (numberOfEnemies != before + 1)
                return 0;
            index = before;
            break;
        case G64_FORGE_GARIB: {
            GaribGroup *group;
            Garib *g;
            Vec3 at;
            if (made[kind] != before + 1 || (g = garib_at(before, &group)) == NULL)
                return 0;
            at = g->sprite.pos;
            move_garib(g, group, &at);
            index = before;
            break;
        }
        case G64_FORGE_PICKUP:
            /* CreateNewPickup has looked for the floor below it. */
            if (made[kind] != before + 1 || pickup_at(before) == NULL)
                return 0;
            index = before;
            break;
        default:
            return 0;
    }
    state[kind][index] = G64_FORGE_ADDED;
    edits++;
    return G64_FORGE_REF(kind, index) + 1;
}

/* ---- The hash */

u32 G64ForgeParkedBits(void);

u32 G64ForgeHash(void) {
    u32 h = 2166136261u, parked = G64ForgeParkedBits();
    s32 k, i, n;
    if (!edits && !parked)
        return 0;
    h = (h ^ parked) * 16777619u;
    for (k = 0; k < G64_FORGE_KINDS; k++) {
        n = k == G64_FORGE_ENEMY ? numberOfEnemies : made[k];
        if (n > G64_FORGE_SLOTS)
            n = G64_FORGE_SLOTS;
        h = (h ^ (u32)n) * 16777619u;
        for (i = 0; i < n; i++)
            h = (h ^ state[k][i]) * 16777619u;
    }
    /* 0 means that the Forge is unused. */
    return h ? h : 1;
}

/* ---- The level editor's canvas: Space boss 1's arena with another level's song. The setting is the session's, the
   same for every game built in it, as g64AnyBall is. */
static s32 canvasOn;
static u32 canvasSeed;

void G64SetCanvas(s32 on, u32 seed) {
    canvasOn = on != 0;
    canvasSeed = seed;
}

/* The songs of the game's ordinary levels: the hub, the cave, the training course and each world's three levels.
   Bosses and bonus levels are left out. Each song counts once, in the order of the levels. */
static s32 CanvasSongs(u8 *songs, s32 max) {
    static const u8 levels[] = {HUB1,          HUB2,          HUB3,          HUB4,          HUB5,
                                HUB6,          HUB7,          HUB8,          CAVE,          ACOURSE,
                                ATLANTIS1,     ATLANTIS2,     ATLANTIS3A,    CARNIVAL1,     CARNIVAL2A,
                                CARNIVAL3A,    PIRATES1,      PIRATES2A,     PIRATES3B,     PREHISTORIC1A,
                                PREHISTORIC2A, PREHISTORIC3B, FEAR1A,        FEAR2A,        FEAR3B,
                                SPACE2A,       SPACE2B,       SPACE3};
    s32 n = 0, i, j;
    for (i = 0; i < (s32)(sizeof levels / sizeof levels[0]); i++) {
        u8 song = levelInfo[levels[i]].song;
        for (j = 0; j < n && songs[j] != song; j++) {
        }
        if (j == n && n < max) {
            songs[n++] = song;
        }
    }
    return n;
}

/* For tests: the song that plays now (tests/rom/forge.c). */
s32 G64SongNow(void) {
    return audioCtrl.current;
}

s32 G64LevelSong(s32 num, s32 song) {
    u8 songs[64];
    s32 n;
    if (!canvasOn || num != SPACEBOSS1) {
        return song;
    }
    n = CanvasSongs(songs, 64);
    return n > 0 ? songs[canvasSeed % (u32)n] : song;
}

PORT_C_END
