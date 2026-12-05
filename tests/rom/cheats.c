/* The host's start level and the cheats of the online game with the real game (src/client/cheats.h, weemitt's
 * g64cheats.h), with the ROM.
 *
 * A host and its players run in one process over a simulated network that delays and loses messages, as in
 * instances.c. The test:
 *   - a game that starts in Atlantis 1, and one that starts in the hub's third stage: the host and a joiner start
 *     there, a player who joins later comes into it, and it is one instance of the level's own world;
 *   - a player who isn't the host asks for a cheat, by a request and by a forged message: nothing changes;
 *   - the host turns on each cheat of the game's list, the cheats that hold for the session, full health and the
 *     way back to the checkpoint. Every machine has the same cheats on;
 *   - a player who joins late runs the level's log with the cheats in it, and has the same;
 *   - the host lets everyone use the cheats: the other player's request now works, but not the switch itself;
 *   - the host sends one player, then everyone, to a level, and everyone to the hub: the right players move;
 *   - no machine is told of a desync, and every hash check of the host matches;
 *   - the control: a cheat that one machine alone has gives hash mismatches.
 *
 * Usage: cheats ROM. Without a ROM file it prints that it was skipped and exits with 0. make cheats runs it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/client/cheats.h"
#include "../../src/client/forge.h"
#include "../../src/client/forgegame.h"
#include "../../src/client/instances.h"

int G64Level(void);
int G64SessionWorld(void);
int G64HasPlayer(int player);
unsigned G64CheatOn(int player);
unsigned G64CheatUsable(int player);
unsigned G64CheatHeld(void);
int G64CheatOpen(void);
void G64CheatStart(unsigned held, int open);
void G64CheatSet(int num, int on, unsigned players);
int G64LevelUnplayable(void);
int G64ForgeParked(int player);
int G64PlayerPosition(int p, float *x, float *y, float *z);

enum { ATLANTIS1 = 10, PIRATES1 = 20, HUB3 = 2, HUB8 = 7 };

#define PLAYERS 4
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
static uint32_t now, rng = 24680;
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

/* A player's controller: A presses at first, then a walk that changes every 40 frames. With still set, nobody
   presses anything: no machine guesses an input wrong, and none goes back to an older state. */
static rb_input controller(int p, uint32_t f) {
    static const signed char dirs[4][2] = {{0, 60}, {60, 0}, {0, -60}, {-60, 0}};
    rb_input in;
    memset(&in, 0, sizeof in);
    in.present = 1;
    if (still)
        return in;
    if (f < 200) {
        in.buttons = f % 30 == 0 ? 0x8000 : 0;
    } else {
        in.x = dirs[(f / 40 + (uint32_t)p) % 4][0];
        in.y = dirs[(f / 40 + (uint32_t)p) % 4][1];
    }
    return in;
}

/* Player 1's Forge client: one check puts that player in the Forge's edit mode. */
static g64_forge_client forge1;
static void on_forge_ack(void *user, const g64_forge_ack *a) {
    (void)user;
    g64_forge_client_ack(&forge1, a);
}

static void frame(void) {
    int p;
    deliver();
    g64_ihost_tick(host);
    for (p = 0; p < PLAYERS; p++)
        if (player[p]) {
            if (p == 1 && !g64_iclient_moving(player[p]) && g64_iclient_game(player[p])) {
                uint8_t m[G64_FORGE_MSG_MAX];
                size_t n = g64_forge_client_tick(&forge1, (uint8_t)g64_iclient_instance(player[p]), m);
                if (n)
                    g64_iclient_forge_send(player[p], m, n);
            }
            g64_iclient_step(player[p], controller(p, g64_iclient_frame(player[p])));
        }
    now++;
}

static void run(int frames) {
    while (frames-- > 0)
        frame();
}

/* Runs until every request is acknowledged and every player has a game, then until its frames are confirmed. */
static void settle(void) {
    int n, p, busy = 1;
    for (n = 0; n < 2000 && busy; n++) {
        frame();
        busy = 0;
        for (p = 0; p < PLAYERS; p++)
            busy |= player[p] && (g64_iclient_cheat_busy(player[p]) || g64_iclient_moving(player[p]) ||
                                  !g64_iclient_game(player[p]));
    }
    run(40);
}

static void start(Engine *e, const void *boot, int players, unsigned members, int level) {
    uint32_t none[16][2];
    int p;
    memset(none, 0, sizeof none);
    count = 0;
    now = 0;
    still = 0;
    host = g64_ihost_new_with(e, boot, players, members, none, level, DEADLINE, host_send, NULL);
    if (host)
        g64_ihost_set_edit(host, 1);
    for (p = 0; p < PLAYERS; p++) {
        ids[p] = p;
        player[p] = NULL;
        if (p < players && (members >> p) & 1)
            player[p] = g64_iclient_new_with(e, boot, players, members, none, p, level, WINDOW, DEADLINE, player_send,
                                             &ids[p]);
    }
}

/* Player p comes into the running session. */
static void join(Engine *e, const void *boot, int p, unsigned members, int level) {
    uint32_t none[16][2];
    memset(none, 0, sizeof none);
    player[p] = g64_iclient_new_with(e, boot, PLAYERS, members, none, p, level, WINDOW, DEADLINE, player_send, &ids[p]);
}

static void stop(void) {
    int p;
    for (p = 0; p < PLAYERS; p++) {
        g64_iclient_free(player[p]);
        player[p] = NULL;
    }
    g64_ihost_free(host);
}

/* Puts machine p's game in the engine. 0 when it has none. */
static int in_game(int p) {
    rb_engine_game *g = player[p] ? g64_iclient_game(player[p]) : NULL;
    if (!g)
        return 0;
    rb_engine_game_enter(g);
    return 1;
}

/* The cheats that are on for player who, as machine p's game has them. */
static unsigned on(int p, int who) { return in_game(p) ? G64CheatOn(who) : 0xFFFFFFFFu; }
static unsigned held(int p) { return in_game(p) ? G64CheatHeld() : 0xFFFFFFFFu; }

/* 1 when the machines of the mask have the same cheats on for each of the players of the mask, the same held
   cheats and the same switch. */
static int same(unsigned machines) {
    int p, who, first = -1, ok = 1;
    for (p = 0; p < PLAYERS; p++) {
        if (!((machines >> p) & 1))
            continue;
        if (first < 0) {
            first = p;
            continue;
        }
        for (who = 0; who < PLAYERS; who++)
            if ((machines >> who) & 1)
                ok &= on(p, who) == on(first, who);
        ok &= held(p) == held(first);
        ok &= in_game(p) && in_game(first) && (in_game(p), G64CheatOpen()) == (in_game(first), G64CheatOpen());
    }
    return ok;
}

static void ask(int p, int op, int target, int a, int b) {
    if (g64_iclient_cheat(player[p], op, target, a, b) != 0)
        check(0, "a request is taken");
    settle();
}

static void clean(int n, const char *what) {
    char text[200];
    int p;
    unsigned desyncs = 0;
    for (p = 0; p < n; p++)
        if (player[p])
            desyncs += g64_iclient_desyncs(player[p]);
    snprintf(text, sizeof text, "%s: %u desyncs, %u hash checks, %u mismatches", what, desyncs,
             g64_ihost_hash_matches(host), g64_ihost_hash_mismatches(host));
    check(desyncs == 0 && g64_ihost_hash_matches(host) > 20 && g64_ihost_hash_mismatches(host) == 0, text);
}

static void start_level(Engine *e, const void *boot, int level, int world, const char *name) {
    char text[200];
    int p, ok = 1;
    start(e, boot, PLAYERS, 3u, level);
    run(300);
    for (p = 0; p < 2; p++)
        ok &= g64_iclient_level(player[p]) == level && in_game(p) && G64Level() == level &&
              G64SessionWorld() == world && !G64LevelUnplayable() && G64HasPlayer(0) && G64HasPlayer(1);
    snprintf(text, sizeof text, "a game hosted in %s starts there for the host and the joiner", name);
    check(ok && g64_ihost_level_of(host, 0) == level && g64_ihost_level_of(host, 1) == level, text);
    join(e, boot, 2, 3u, level);
    settle();
    run(200);
    snprintf(text, sizeof text, "a player who joins later comes into %s, in the one instance", name);
    check(g64_ihost_level_of(host, 2) == level && g64_iclient_level(player[2]) == level &&
              g64_ihost_instances(host) == 1 && in_game(2) && G64Level() == level && G64HasPlayer(2),
          text);
    /* A player whom the level select sends there comes into the same instance: the level has one world. */
    ask(0, G64_CHEAT_SEND, 1, PIRATES1, 0);
    ok = g64_ihost_level_of(host, 1) == PIRATES1 && g64_ihost_instances(host) == 2;
    ask(0, G64_CHEAT_SEND, 1, level, 0);
    run(100);
    snprintf(text, sizeof text, "a player sent away and back to %s is in that instance again", name);
    check(ok && g64_ihost_level_of(host, 1) == level && g64_ihost_instances(host) == 1, text);
    snprintf(text, sizeof text, "the game in %s", name);
    clean(3, text);
    stop();
}

static void cheats(Engine *e, const void *boot) {
    char text[200];
    uint8_t forged[G64_CHEAT_MSG_SIZE] = {G64_IMSG_CHEAT, 200, G64_CHEAT_SET, G64_CHEAT_EVERYONE, 8, 1};
    uint8_t bad[5][G64_CHEAT_MSG_SIZE] = {{G64_IMSG_CHEAT, 0, G64_CHEAT_SET, 0, 8, 1},
                                          {G64_IMSG_CHEAT, 1, G64_CHEAT_SET, 0, 26, 1},
                                          {G64_IMSG_CHEAT, 1, G64_CHEAT_SEND, 16, 3, 0},
                                          {G64_IMSG_CHEAT, 1, G64_CHEAT_SEND, 0, 42, 0},
                                          {G64_IMSG_CHEAT, 1, 9, 0, 0, 0}};
    g64_cheat_msg m;
    int num, k, ok;
    unsigned want;
    start(e, boot, PLAYERS, 3u, ATLANTIS1);
    run(300);

    /* A player who isn't the host: a request, a forged message, and the switch. */
    ask(1, G64_CHEAT_SET, -1, 8, 1);
    ask(1, G64_CHEAT_SET, -1, 6, 1);
    ask(1, G64_CHEAT_SEND, 0, PIRATES1, 0);
    ask(1, G64_CHEAT_OPEN, -1, 1, 0);
    g64_ihost_receive(host, 1, forged, sizeof forged);
    forged[1] = 201;
    forged[2] = G64_CHEAT_OPEN;
    forged[4] = 1;
    forged[5] = 0;
    g64_ihost_receive(host, 1, forged, sizeof forged);
    run(60);
    check(on(0, 0) == 0 && on(1, 0) == 0 && on(1, 1) == 0 && g64_ihost_cheats(host) == 0 &&
              !g64_ihost_cheats_open(host) && g64_ihost_level_of(host, 0) == ATLANTIS1,
          "a player who isn't the host changes nothing: by a request, by a forged message, by the switch");
    m.number = 1, m.op = G64_CHEAT_SET, m.target = G64_CHEAT_EVERYONE, m.a = 8, m.b = 1;
    check(g64_ihost_cheat(host, 1, &m) == -1 && g64_ihost_cheat(host, 4, &m) == -1 && g64_ihost_cheat(host, -1, &m) == -1,
          "the host refuses the request of a player who may not, and of a player number that is none");
    ok = 1;
    for (k = 0; k < 5; k++)
        ok &= g64_ihost_receive(host, 0, bad[k], sizeof bad[k]) == -1;
    ok &= g64_ihost_receive(host, 0, forged, sizeof forged - 1) == -1;
    check(ok, "a request with a field out of range is malformed, also from the host");

    /* Each cheat of the game's list, from the host, for everyone in the level. */
    for (num = 0; num < G64_CHEAT_COUNT; num++) {
        if (num == G64_CHEAT_ALL_OFF || ((G64_CHEAT_HELD >> num) & 1))
            continue;
        ask(0, G64_CHEAT_SET, -1, num, 1);
        snprintf(text, sizeof text, "cheat %d on: both machines have the same cheats on (%07x)", num, on(0, 0));
        /* The camera turns have no state to show. A spell shows while it lasts. */
        check(same(3u) && (num == 11 || num == 12 || !((1u << num) & ~(0x7Fu << 14)) || ((on(0, 0) >> num) & 1)), text);
    }
    clean(2, "after every cheat of the list");

    /* A spell for one player only. */
    ask(0, G64_CHEAT_SET, -1, G64_CHEAT_ALL_OFF, 0);
    check(same(3u) && on(0, 0) == 0 && on(0, 1) == 0 && on(1, 1) == 0, "ALL CHEATS OFF! turns every cheat off");
    ask(0, G64_CHEAT_SET, 1, 16, 1);
    check(same(3u) && ((on(0, 1) >> 16) & 1) && !((on(0, 0) >> 16) & 1) && ((on(1, 1) >> 16) & 1),
          "HERCULES for player 2 alone is on for player 2 alone, on both machines");
    ask(0, G64_CHEAT_SET, 1, 16, 0);
    check(same(3u) && !((on(0, 1) >> 16) & 1) && !((on(1, 1) >> 16) & 1), "and off again");

    /* The cheats of the session. */
    ask(0, G64_CHEAT_SET, -1, 3, 1);
    ask(0, G64_CHEAT_SET, -1, 6, 1);
    ask(0, G64_CHEAT_SET, -1, 24, 1);
    ask(0, G64_CHEAT_SET, -1, 25, 1);
    want = G64_CHEAT_HELD;
    check(g64_ihost_cheats(host) == want && held(0) == want && held(1) == want && (on(0, 0) & want) == want &&
              (on(1, 1) & want) == want && same(3u),
          "the cheats of the session are held in every machine's game");
    ask(0, G64_CHEAT_SET, -1, 8, 1);
    ask(0, G64_CHEAT_SET, -1, 9, 1);
    ask(0, G64_CHEAT_SET, -1, 7, 1);
    ask(0, G64_CHEAT_SET, -1, 4, 1);
    ask(0, G64_CHEAT_HEALTH, -1, 0, 0);
    ask(0, G64_CHEAT_HEALTH, 1, 0, 0);
    ask(0, G64_CHEAT_CHECKPOINT, -1, 0, 0);
    ask(0, G64_CHEAT_CHECKPOINT, 1, 0, 0);
    clean(2, "after the session's cheats, full health and the way back to the checkpoint");

    /* A player who joins late runs the level's log, with every cheat in it. */
    join(e, boot, 2, 3u, ATLANTIS1);
    settle();
    run(200);
    check(g64_ihost_level_of(host, 2) == ATLANTIS1 && same(7u) && held(2) == want && ((on(2, 2) >> 8) & 1) &&
              ((on(2, 0) >> 9) & 1) && ((on(2, 2) >> 7) & 1) && ((on(2, 2) >> 4) & 1),
          "a player who joins late has the same cheats on, from the level's log");
    clean(3, "with the late joiner");

    /* The host lets everyone. */
    ask(0, G64_CHEAT_OPEN, -1, 1, 0);
    check(g64_ihost_cheats_open(host) && in_game(1) && G64CheatOpen() && in_game(2) && G64CheatOpen(),
          "the host lets everyone use the cheats, and every machine knows");
    ask(1, G64_CHEAT_SET, -1, 8, 0);
    check(same(7u) && !((on(0, 0) >> 8) & 1) && !((on(2, 0) >> 8) & 1), "now another player's request works");
    ask(1, G64_CHEAT_OPEN, -1, 0, 0);
    check(g64_ihost_cheats_open(host) == 1, "but the switch stays the host's");

    /* Level select. */
    ask(0, G64_CHEAT_SEND, 1, PIRATES1, 0);
    check(g64_ihost_level_of(host, 0) == ATLANTIS1 && g64_ihost_level_of(host, 1) == PIRATES1 &&
              g64_ihost_level_of(host, 2) == ATLANTIS1 && g64_iclient_level(player[1]) == PIRATES1 &&
              g64_iclient_level(player[0]) == ATLANTIS1 && in_game(1) && G64Level() == PIRATES1 &&
              G64SessionWorld() != 0 && held(1) == want,
          "level select sends the chosen player, and nobody else; the new game has the session's cheats");
    ask(2, G64_CHEAT_SEND, 2, PIRATES1, 0);
    check(g64_ihost_level_of(host, 2) == PIRATES1 && g64_ihost_instances(host) == 2 && same(6u),
          "a player sends themselves to a running level and has its cheats");
    ask(0, G64_CHEAT_SEND, -1, PIRATES1, 0);
    check(g64_ihost_level_of(host, 0) == PIRATES1 && g64_ihost_level_of(host, 1) == PIRATES1 &&
              g64_ihost_level_of(host, 2) == PIRATES1 && g64_ihost_instances(host) == 1,
          "level select for everyone brings everyone to the level");
    run(200);
    ask(0, G64_CHEAT_SEND, -1, G64_CHEAT_HUB, 0);
    check(g64_ihost_level_of(host, 0) == HUB8 && g64_ihost_level_of(host, 1) == HUB8 &&
              g64_ihost_level_of(host, 2) == HUB8 && g64_ihost_instances(host) == 1 && same(7u),
          "everyone back to the hub: with OPEN PORTALS held, its last stage");
    /* A player in the Forge's edit mode stays where they are. */
    {
        int tries, in = 0;
        g64_forge_client_reset(&forge1);
        g64_iclient_on_forge_ack(player[1], on_forge_ack, NULL);
        for (tries = 0; tries < 10 && !in; tries++) {
            forge1.enterResult = -1;
            g64_forge_client_enter(&forge1);
            run(100);
            in = forge1.enterResult == G64_FORGE_DONE;
        }
        ask(0, G64_CHEAT_SEND, -1, ATLANTIS1, 0);
        check(in && g64_ihost_level_of(host, 0) == ATLANTIS1 && g64_ihost_level_of(host, 1) == HUB8 &&
                  g64_ihost_level_of(host, 2) == ATLANTIS1 && in_game(1) && G64ForgeParked(1),
              "level select leaves a player in the Forge's edit mode where they are");
        {
            /* Back into play below the place where the glove is parked. */
            float at[3] = {0};
            G64PlayerPosition(1, &at[0], &at[1], &at[2]);
            at[1] -= G64_FORGE_PARK_LIFT - 40.0f;
            forge1.leaveResult = -1;
            g64_forge_client_leave(&forge1, at);
            for (tries = 0; tries < 400 && g64_forge_client_busy(&forge1); tries++)
                frame();
            run(50);
        }
        ask(0, G64_CHEAT_SEND, -1, ATLANTIS1, 0);
        check(g64_ihost_level_of(host, 1) == ATLANTIS1 && g64_ihost_instances(host) == 1,
              "and takes them once they play again");
    }
    /* A player who may use cheats floods the host with requests. A game's line takes two events of a player at a
       time. A request that finds no room isn't acknowledged, and nothing of it happens. The host's own request
       still gets its frame. */
    {
        uint8_t d[G64_CHEAT_MSG_SIZE];
        g64_cheat_msg f;
        int n, k, r1, r2, r3, number = 100;
        ask(0, G64_CHEAT_SET, -1, 8, 0);
        f.number = 1, f.op = G64_CHEAT_SET, f.target = 2, f.a = 11, f.b = 1;
        r1 = g64_ihost_cheat(host, 2, &f);
        r2 = g64_ihost_cheat(host, 2, &f);
        r3 = g64_ihost_cheat(host, 2, &f);
        check(r1 == 0 && r2 == 0 && r3 == 1, "a player's third waiting request for a game finds no room");
        for (n = 0; n < 300; n++) {
            for (k = 0; k < 4; k++) {
                f.number = (uint8_t)(number = number % 255 + 1);
                g64_ihost_receive(host, 2, d, g64_write_cheat(d, &f));
            }
            if (n == 100)
                g64_iclient_cheat(player[0], G64_CHEAT_SET, -1, 8, 1);
            frame();
        }
        settle();
        check(((on(0, 0) >> 8) & 1) && ((on(2, 2) >> 8) & 1) && same(7u),
              "a flood of one player's requests doesn't lose the host's request");
        ask(0, G64_CHEAT_SET, -1, 8, 0);
    }
    ask(0, G64_CHEAT_SET, -1, G64_CHEAT_ALL_OFF, 0);
    check(g64_ihost_cheats(host) == 0 && held(0) == 0 && held(1) == 0 && held(2) == 0 && on(0, 0) == 0 && on(2, 2) == 0,
          "ALL CHEATS OFF! also ends the cheats of the session");
    run(200);
    clean(3, "after the level select");
    stop();
}

/* Spells in a level's first frames. The other players' gloves are made when the level's opening has ended, as copies
   of the first player's. A spell before that would be copied with the glove: a frog's object would then be freed
   twice, which crashed the Pirates boss level. A player's own cheat does nothing until then. */
static void early_spells(Engine *e, const void *boot, int level) {
    static const int spells[] = {20, 16, 17, 18, 19};
    char text[200], name[48];
    unsigned i, mask = 0x7Fu << 14;
    int early, late, refused;
    start(e, boot, PLAYERS, 3u, level);
    /* Nobody moves: a glove that a boss kills loses its spells. */
    still = 1;
    run(10);
    /* In the Pirates boss level the opening is still on: no spell can go on yet. */
    refused = level != 23 || (in_game(0) && !(G64CheatUsable(0) & mask) && !(G64CheatUsable(1) & mask));
    for (i = 0; i < sizeof spells / sizeof spells[0]; i++)
        ask(0, G64_CHEAT_SET, -1, spells[i], 1);
    /* What the first player has, the second has too, on both machines. */
    early = ((on(0, 0) ^ on(0, 1)) & mask) == 0 && ((on(1, 0) ^ on(1, 1)) & mask) == 0 && same(3u);
    run(500);
    ask(0, G64_CHEAT_SET, -1, 20, 1);
    ask(0, G64_CHEAT_SET, -1, 16, 1);
    /* The machines agree. In the Pirates boss level, where the crash was, both players have both spells. Elsewhere
       a boss's own rules may keep a spell from a glove. */
    late = in_game(0) && G64Level() == level && on(0, 0) == on(1, 0) && on(0, 1) == on(1, 1) && same(3u);
    if (level == 23)
        late = late && ((on(0, 0) >> 20) & 1) && ((on(1, 1) >> 20) & 1) && ((on(0, 0) >> 16) & 1) &&
               ((on(1, 1) >> 16) & 1);
    /* The game refuses the death spell in a boss level: the window is told so, and a request does nothing. */
    late = late && in_game(0) && !(G64CheatUsable(0) & (3u << 14)) && (G64CheatUsable(0) & (1u << 16));
    ask(0, G64_CHEAT_SET, -1, 14, 1);
    late = late && !((on(0, 0) >> 14) & 1) && !((on(1, 1) >> 14) & 1);
    /* The frogs end, by ALL CHEATS OFF! and by their own time. */
    ask(0, G64_CHEAT_SET, -1, G64_CHEAT_ALL_OFF, 0);
    run(300);
    snprintf(text, sizeof text,
             "level %d: spells asked in the first frames are the same for both players (%d), and spells asked "
             "once the level has opened are the same on both machines (%d)", level, early, late);
    check(early && late && refused && (on(0, 0) & mask) == 0 && (on(1, 1) & mask) == 0, text);
    snprintf(name, sizeof name, "level %d after the early spells", level);
    clean(2, name);
    stop();
}

/* The control: a cheat that one machine alone has must show as hash mismatches. Without it, equal hashes would
   prove nothing. */
static void control(Engine *e, const void *boot, int kind) {
    char text[200];
    uint32_t before;
    start(e, boot, 2, 3u, ATLANTIS1);
    run(300);
    still = 1;
    run(100);
    before = g64_ihost_hash_mismatches(host);
    if (in_game(1)) {
        if (kind == 0)
            G64CheatSet(8, 1, 0xFFFFu);
        else
            G64CheatStart(1u << 6, kind == 2);
    }
    run(100);
    snprintf(text, sizeof text, "the control: %s on one machine alone gives hash mismatches (%u before, %u after)",
             kind == 0 ? "LOW GRAVITY" : kind == 1 ? "a held cheat" : "the switch", before,
             g64_ihost_hash_mismatches(host));
    check(before == 0 && g64_ihost_hash_mismatches(host) > 0, text);
    stop();
}

/* Singleplayer's LEVEL SELECT: the session starts with a save file's progress on every machine, and the host takes
   no cheat, not even its own. */
static void single_file(Engine *e, const void *boot) {
    g64_progress p;
    g64_cheat_msg m;
    const g64_progress *got;
    memset(&p, 0, sizeof p);
    p.levels = 0x1;
    p.all_garibs = 0x1;
    p.hub_target = 2;
    p.hub_level = 1;
    g64_instances_start_progress(&p);
    start(e, boot, PLAYERS, 3u, ATLANTIS1 + 1);
    g64_ihost_set_cheats(host, 0);
    run(300);
    got = g64_ihost_progress(host);
    check(got && got->levels == 0x1 && got->all_garibs == 0x1 && got->hub_target == 2 && got->hub_level == 1,
          "a save file's progress is the session's progress at the start");
    check(same(3u), "both machines start with it: the same state");
    m.number = 1, m.op = G64_CHEAT_SET, m.target = G64_CHEAT_EVERYONE, m.a = 8, m.b = 1;
    check(g64_ihost_cheat(host, 0, &m) == -1, "with cheats off, the host refuses its own request");
    ask(0, G64_CHEAT_SET, -1, 8, 1);
    run(60);
    check(on(0, 0) == 0 && on(1, 0) == 0 && g64_ihost_cheats(host) == 0, "with cheats off, no cheat comes on");
    stop();
    g64_instances_start_progress(NULL);
}

int main(int argc, char **argv) {
    EngineOptions opt;
    Engine *e;
    char err[256];
    void *boot;
    FILE *rom = argc > 1 ? fopen(argv[1], "rb") : NULL;
    if (!rom) {
        printf("skipped: no ROM (cheats ROM)\n");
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
    start_level(e, boot, ATLANTIS1, 1, "Atlantis 1");
    start_level(e, boot, HUB3, 0, "Hub 3");
    cheats(e, boot);
    single_file(e, boot);
    {
        /* The boss levels. */
        static const int bosses[] = {13, 18, 23, 28, 33, 38, 40};
        unsigned i;
        for (i = 0; i < sizeof bosses / sizeof bosses[0]; i++)
            early_spells(e, boot, bosses[i]);
    }
    control(e, boot, 0);
    control(e, boot, 1);
    control(e, boot, 2);
    printf("%s the start level and the cheats keep the game the same on every machine\n", failed ? "FAIL" : "ok  ");
    free(boot);
    engine_free(e);
    return failed;
}
