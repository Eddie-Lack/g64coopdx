/* The game-mode packs Flood and Clones (packs/flood, packs/clones) with the real game, with the ROM.
 *
 * A host and two players run in one process over a simulated network that delays and loses messages, as in
 * cheats.c. Each pack is a script alone: it plays over the game's own levels. The test adds a few lines to the end of
 * the pack's script: they count what happened in global variables that the test reads, and move a glove where a rule
 * must act. Every machine runs the same lines.
 *   - Flood, Atlantis 1: the water rises after its wait; a glove put under it dies within a frame or two, which is
 *     no fall; the water then lies below that player's checkpoint; a level without a flood has no surface.
 *   - Clones, Atlantis 1, players who stand still, but whose gloves are moved away from where they came into play:
 *     clones show, a clone's touch kills, every death takes a life, and after the third the player starts the level
 *     again with three lives. The exit stays locked.
 *   - Clones, Atlantis 1: player 0's glove is put on every garib of the level in turn. Every purple garib is taken:
 *     the clones go and the exit opens.
 *   - No machine is told of a desync, and every hash check of the host matches.
 *
 * Usage: mods ROM. Without a ROM file it prints that it was skipped and exits with 0. make mods runs it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/client/instances.h"

int G64Level(void);
int G64PlayerDying(int p);
int G64RespawnPlace(int p, float *x, float *y, float *z);
int G64PlayerPosition(int p, float *x, float *y, float *z);
int G64TestSurface(float *y);
int G64ModsExitLocked(void);
int G64ClonePosition(int k, float *x, float *y, float *z);
int G64LuaActive(void);
double G64LuaGlobal(const char *name);
const char *G64LuaShown(int player);

enum { ATLANTIS1 = 10, ATLANTIS3 = 12 };

#define PLAYERS 2
#define LATENCY 2
#define LOSS 30 /* per 1000 messages */
#define MAX_PACKETS 8192
#define DEADLINE 4
#define WINDOW 32

typedef struct {
    uint32_t at;
    int to; /* a player, or -1 for the host */
    int from;
    size_t len;
    uint8_t data[1400];
} packet;

static packet packets[MAX_PACKETS];
static int count;
static uint32_t now, rng = 13579;
static g64_ihost *host;
static g64_iclient *player[PLAYERS];
static int ids[PLAYERS];
static int failed, still;

static uint32_t rnd(void) {
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

static void queue(int from, int to, const uint8_t *data, size_t len) {
    packet *p;
    if ((int)(rnd() % 1000) < LOSS || count >= MAX_PACKETS || len > sizeof p->data)
        return;
    p = &packets[count++];
    p->at = now + LATENCY;
    p->to = to;
    p->from = from;
    p->len = len;
    memcpy(p->data, data, len);
}

static void host_send(void *user, int to, const uint8_t *data, size_t len) {
    (void)user;
    queue(-1, to, data, len);
}

static void player_send(void *user, int to, const uint8_t *data, size_t len) {
    (void)to;
    queue(*(int *)user, -1, data, len);
}

static void deliver(void) {
    int i, kept = 0;
    for (i = 0; i < count; i++) {
        packet *p = &packets[i];
        if (p->at > now) {
            packets[kept++] = *p;
            continue;
        }
        if (p->to < 0)
            g64_ihost_receive(host, p->from, p->data, p->len);
        else if (player[p->to])
            g64_iclient_receive(player[p->to], p->data, p->len);
    }
    count = kept;
}

static void check(int ok, const char *what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    failed |= !ok;
}

/* Player 1 steps left and right, so the other machine's guesses about them are sometimes wrong and the games go
   back and run frames again. With still set, player 1's stick only moves a little inside the game's dead zone: the
   glove stays still, but the guesses are still wrong at times. */
static rb_input controller(int p, uint32_t f) {
    rb_input in;
    memset(&in, 0, sizeof in);
    in.present = 1;
    if (p == 1)
        in.x = (int8_t)((f / 13) % 2 ? (still ? 3 : 50) : (still ? -3 : -50));
    return in;
}

static void run(int frames) {
    int p;
    while (frames-- > 0) {
        deliver();
        g64_ihost_tick(host);
        for (p = 0; p < PLAYERS; p++)
            if (player[p])
                g64_iclient_step(player[p], controller(p, g64_iclient_frame(player[p])));
        now++;
    }
}

/* The pack's script with the test's lines after it, as the game reads a pack's script: after the ROM's bytes. */
static uint8_t *withScript;

static int start(Engine *e, const void *boot, int level, const char *file, const char *extra) {
    uint32_t none[16][2];
    unsigned long romSize = 0;
    const uint8_t *rom = engine_rom(e, &romSize);
    FILE *f = fopen(file, "rb");
    long n;
    size_t extraSize = strlen(extra);
    int p;
    if (!f) {
        check(0, file);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    withScript = malloc(romSize + (size_t)n + extraSize);
    if (!withScript || fread(withScript + romSize, 1, (size_t)n, f) != (size_t)n) {
        fclose(f);
        check(0, "the pack's script is read");
        return 0;
    }
    fclose(f);
    memcpy(withScript, rom, romSize);
    memcpy(withScript + romSize + n, extra, extraSize);
    engine_set_rom(e, withScript, romSize + (size_t)n + extraSize);
    g64_instances_pack_script((unsigned)romSize, (unsigned)((size_t)n + extraSize));
    memset(none, 0, sizeof none);
    count = 0;
    now = 0;
    host = g64_ihost_new_with(e, boot, PLAYERS, 3u, none, level, DEADLINE, host_send, NULL);
    for (p = 0; p < PLAYERS; p++) {
        ids[p] = p;
        player[p] = g64_iclient_new_with(e, boot, PLAYERS, 3u, none, p, level, WINDOW, DEADLINE, player_send, &ids[p]);
    }
    return host && player[0] && player[1];
}

static void stop(Engine *e, const uint8_t *rom, unsigned long romSize) {
    int p;
    for (p = 0; p < PLAYERS; p++) {
        g64_iclient_free(player[p]);
        player[p] = NULL;
    }
    g64_ihost_free(host);
    g64_instances_pack_script(0, 0);
    engine_set_rom(e, rom, romSize);
    free(withScript);
    withScript = NULL;
}

/* Puts machine p's game in the engine. 0 when it has none. */
static int in_game(int p) {
    rb_engine_game *g = player[p] ? g64_iclient_game(player[p]) : NULL;
    if (!g)
        return 0;
    rb_engine_game_enter(g);
    return 1;
}

static void clean(const char *what) {
    char text[200];
    unsigned desyncs = g64_iclient_desyncs(player[0]) + g64_iclient_desyncs(player[1]);
    unsigned long long again = g64_iclient_rollback_frames(player[0]) + g64_iclient_rollback_frames(player[1]);
    snprintf(text, sizeof text, "%s: %u desyncs, %u hash checks, %u mismatches, %llu frames run again", what, desyncs,
             g64_ihost_hash_matches(host), g64_ihost_hash_mismatches(host), again);
    check(desyncs == 0 && g64_ihost_hash_matches(host) > 20 && g64_ihost_hash_mismatches(host) == 0, text);
}

/* The test's lines for Flood: deaths are counted, and at frame 320 player 1's glove goes 400 below where it is. */
static const char floodExtra[] =
    "\ntestDeaths0, testDeaths1, testKill1, testPlaced = 0, 0, -1, -1\n"
    "local testDeath = on_death\n"
    "function on_death(p)\n"
    "  if p == 0 then testDeaths0 = testDeaths0 + 1 else testDeaths1 = testDeaths1 + 1 end\n"
    "  if p == 1 and testKill1 < 0 then testKill1 = game.frame() end\n"
    "  testDeath(p)\n"
    "end\n"
    "local testFrame = on_frame\n"
    "function on_frame()\n"
    "  testFrame()\n"
    "  if game.frame() == 320 and game.has_player(1) then\n"
    "    local x, y, z = game.pos(1)\n"
    "    game.place(1, x, y - 400, z)\n"
    "    testPlaced = game.frame()\n"
    "  end\n"
    "end\n";

static void flood(Engine *e, const void *boot) {
    unsigned long romSize = 0;
    const uint8_t *rom = engine_rom(e, &romSize);
    float y0 = 0, y1 = 0, sy = 0, x, y, z;
    int kind = 0, p, ok = 1;
    char text[240];
    still = 0;
    if (!start(e, boot, ATLANTIS1, "packs/flood/script.lua", floodExtra))
        return;
    run(150);
    for (p = 0; p < PLAYERS; p++)
        ok &= in_game(p) && G64LuaActive() && G64Level() == ATLANTIS1;
    check(ok, "Flood: the script runs in both games, in Atlantis 1");
    if (in_game(0)) {
        kind = G64TestSurface(&y0);
        G64PlayerPosition(0, &x, &y, &z);
    }
    snprintf(text, sizeof text, "Flood: the water is there, %.1f below the start (the glove at %.1f)", y - y0, y);
    check(kind == 1 && y - y0 > 100 && y - y0 < 200, text);
    run(160);
    if (in_game(0))
        G64TestSurface(&y1);
    snprintf(text, sizeof text, "Flood: the water rises after its wait: from %.2f to %.2f", y0, y1);
    check(y1 > y0 + 5, text);
    run(100);
    if (in_game(0)) {
        G64TestSurface(&sy);
        G64RespawnPlace(1, &x, &y, &z);
    }
    snprintf(text, sizeof text,
             "Flood: player 1's glove, put under the water at frame %.0f, dies at frame %.0f; player 0 doesn't die "
             "(%.0f deaths)",
             G64LuaGlobal("testPlaced"), G64LuaGlobal("testKill1"), G64LuaGlobal("testDeaths0"));
    check(G64LuaGlobal("testPlaced") > 0 && G64LuaGlobal("testKill1") >= G64LuaGlobal("testPlaced") &&
              G64LuaGlobal("testKill1") <= G64LuaGlobal("testPlaced") + 2 && G64LuaGlobal("testDeaths0") == 0,
          text);
    snprintf(text, sizeof text, "Flood: after the death the water lies below player 1's checkpoint: %.1f under it",
             y - sy);
    check(y - sy > 130, text);
    run(300);
    ok = in_game(1) && !G64PlayerDying(1);
    if (in_game(1))
        G64PlayerPosition(1, &x, &y, &z);
    G64TestSurface(&sy);
    snprintf(text, sizeof text, "Flood: player 1 is back and plays, %.1f above the water, after %.0f death", y - sy,
             G64LuaGlobal("testDeaths1"));
    check(ok && y > sy && G64LuaGlobal("testDeaths1") == 1, text);
    clean("Flood in Atlantis 1");
    stop(e, rom, romSize);

    if (!start(e, boot, ATLANTIS3, "packs/flood/script.lua", ""))
        return;
    run(300);
    kind = in_game(0) ? G64TestSurface(&y0) : -1;
    check(kind == 0 && G64LuaActive(), "Flood: Atlantis 3 has no flood: no surface");
    clean("Flood in Atlantis 3");
    stop(e, rom, romSize);
}

/* The test's lines for Clones: deaths, kills, new starts and clones seen are counted. With collect set, player 0's
   glove goes to each of the level's garibs in turn, one every 3 frames from frame 60. */
static const char clonesCount[] =
    "\ntestDeaths0, testKills, testStarts, testCloneSeen, testLocked = 0, 0, 0, 0, 0\n"
    "local testDeath = on_death\n"
    "function on_death(p) if p == 0 then testDeaths0 = testDeaths0 + 1 end; testDeath(p) end\n"
    "local testKill = game.kill\n"
    "game.kill = function(p) local r = testKill(p); if r then testKills = testKills + 1 end; return r end\n"
    "local testStart = game.to_start\n"
    "game.to_start = function(p) local r = testStart(p); if r then testStarts = testStarts + 1 end; return r end\n"
    "local testFrame = on_frame\n"
    "function on_frame()\n"
    "  testFrame()\n"
    "  for k = 0, 5 do if game.clone_pos(k) then testCloneSeen = testCloneSeen + 1 end end\n";
/* Players who stand still: their clones start only once they have moved away from where they came into play. Every
   200 frames each glove is put 80 further along x, and stands there. */
static const char clonesStep[] =
    "  if game.frame() % 200 == 100 then\n"
    "    for p = 0, 1 do\n"
    "      if game.has_player(p) and not game.dying(p) then\n"
    "        local x, y, z = game.pos(p)\n"
    "        game.place(p, x + 80, y, z)\n"
    "      end\n"
    "    end\n"
    "  end\n";
static const char clonesCollect[] =
    "  local f = game.frame()\n"
    "  if f >= 60 and f % 3 == 0 and game.has_player(0) then\n"
    "    local k = (f - 60) // 3\n"
    "    local x, y, z, can = game.garib(k)\n"
    "    if x then game.place(0, x, y, z) end\n"
    "  end\n";

static void clones(Engine *e, const void *boot) {
    unsigned long romSize = 0;
    const uint8_t *rom = engine_rom(e, &romSize);
    char extra[2048], text[300];
    int k, shown, locked;
    float x, y, z;
    still = 1;
    snprintf(extra, sizeof extra, "%s%send\n", clonesCount, clonesStep);
    if (!start(e, boot, ATLANTIS1, "packs/clones/script.lua", extra))
        return;
    run(400);
    locked = in_game(0) && G64ModsExitLocked();
    snprintf(text, sizeof text, "Clones: the exit is locked, and clones show (%.0f clone frames); text [%s]",
             G64LuaGlobal("testCloneSeen"), in_game(0) ? G64LuaShown(0) : "");
    check(locked && G64LuaGlobal("testCloneSeen") > 0 && strstr(G64LuaShown(0), "Purple garibs 0/") != NULL, text);
    run(1400);
    in_game(0);
    snprintf(text, sizeof text,
             "Clones: players who stand still are killed by their clones: %.0f kills, player 0 died %.0f times, "
             "%.0f new starts of the level; text [%s]",
             G64LuaGlobal("testKills"), G64LuaGlobal("testDeaths0"), G64LuaGlobal("testStarts"), G64LuaShown(0));
    check(G64LuaGlobal("testKills") >= 3 && G64LuaGlobal("testDeaths0") >= 3 && G64LuaGlobal("testStarts") >= 1 &&
              G64ModsExitLocked(),
          text);
    clean("Clones, standing still");
    stop(e, rom, romSize);

    still = 0;
    snprintf(extra, sizeof extra, "%s%send\n", clonesCount, clonesCollect);
    if (!start(e, boot, ATLANTIS1, "packs/clones/script.lua", extra))
        return;
    run(600);
    in_game(0);
    shown = 0;
    for (k = 0; k < 64; k++)
        shown += G64ClonePosition(k, &x, &y, &z);
    locked = G64ModsExitLocked();
    snprintf(text, sizeof text,
             "Clones: player 0's glove takes every garib: the exit is open (%d), no clone shows (%d) after %.0f clone "
             "frames; text [%s]",
             !locked, shown, G64LuaGlobal("testCloneSeen"), G64LuaShown(0));
    check(!locked && shown == 0 && G64LuaGlobal("testCloneSeen") > 0 && strstr(G64LuaShown(0), "Purple garibs 6/6") != NULL, text);
    clean("Clones, the purple garibs taken");
    stop(e, rom, romSize);
}

int main(int argc, char **argv) {
    EngineOptions opt;
    Engine *e;
    char err[256];
    void *boot;
    FILE *rom = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!rom) {
        printf("skipped: no ROM (mods ROM)\n");
        return 0;
    }
    fclose(rom);
    engine_default_options(&opt);
    e = engine_create(argv[1], &opt, err, sizeof err);
    if (!e) {
        printf("FAIL the engine did not start: %s\n", err);
        return 1;
    }
    boot = malloc(engine_state_size(e));
    if (!boot) {
        printf("FAIL out of memory\n");
        return 1;
    }
    engine_save(e, boot);
    flood(e, boot);
    clones(e, boot);
    printf("%s the game-mode packs keep their rules and the game the same on every machine\n", failed ? "FAIL" : "ok  ");
    free(boot);
    engine_free(e);
    return failed;
}
