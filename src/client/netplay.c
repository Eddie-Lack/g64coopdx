/* The online mode of the window program (netplay.h). */
#include "netplay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#ifdef _WIN32
#include <windows.h>
static void sleep_ms(int ms) { Sleep((DWORD)ms); }
static uint32_t now_ms(void) { return (uint32_t)GetTickCount(); }
#else
#include <time.h>
static void sleep_ms(int ms) {
    struct timespec t;
    t.tv_sec = ms / 1000;
    t.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&t, NULL);
}
static uint32_t now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}
#endif

#include "../net/udp.h"
#include "../rollback/engine_game.h"
#include "../rollback/rollback.h"
#include "../session/session.h"
#include "bankranges.h"
#include "canvas.h"
#include "cheats.h"
#include "freecam.h"
#include "instances.h"
#include "pack.h"
#include "packrom.h"
#include "soloslots.h"
#include "sound.h"
#include "soundout.h"
#include "../../weemitt/src/port/u8file.h"
#include "../../weemitt/src/port/soundtable.h"

/* weemitt's src/port/frame.h: the player's ROM. */
extern unsigned char *port_rom;
extern unsigned int port_rom_size;

/* weemitt's src/game/g64players.c and src/port/frame.c. */
int G64PlayerPosition(int p, float *x, float *y, float *z);
void G64SwapPlayer(int p);
void G64TipView(int p);
const char *G64LuaShown(int player);
unsigned G64LuaStops(void);
const char *G64LuaStopLine(void);
int G64LevelUnplayable(void);
/* The pause menu, a script's line and the chat's newest lines, drawn by the game in its own style (weemitt's
   g64players.c). */
void G64MenuView(const char *const *items, int count, int selected);
void G64LineView(const char *text, int top);
void G64ChatView(const char *const *lines, int count);
void G64CannonView(int p);
int G64ViewCamera(float pos[3], float target[3]);
void G64SetViewCamera(const float pos[3]);
int G64PortalShut(int player);
int G64PlayerHoldsBall(int player);
int G64PlayerCameraZoom(int player, int *step, int order[3]);
void G64NudgePlayer(int p, float dx, float dy, float dz);
int port_game_draw_view(void *tasks, int max);
/* weemitt's log (src/port/log.c): the online program has no console on Windows, so its lines go to a file too. */
void plog_printf(const char *fmt, ...);
typedef struct {
    int level, frame, player, type;
} G64TestExit;
#define TEST_EXITS 8 /* weemitt's G64_TEST_EXITS */
extern G64TestExit g64TestExits[TEST_EXITS];

/* The game starts at the first hub level. Levels 0 to HUB_LAST are the hub's stages. */
#define START_LEVEL 0
#define HUB_LAST 7
/* The host confirms a frame this many frames after its own clock: 5 frames are 250 ms. */
#define DEADLINE 5
/* A client keeps 32 savestates and predicts at most that far. */
#define WINDOW 32
/* How long a joiner waits for the start. A host waits for its players as long as it's on the page. */
#define CONNECT_TIMEOUT_MS (10 * 60 * 1000)

static net_socket *sock;
static g64_session *session;
static int active, failed, me, players;
/* The instances (instances.c): the host's part on the host, and every machine's own player. */
static g64_ihost *ihost;
static g64_iclient *iclient;
static void *boot; /* the state right after power-on: every level is built from it */
static char status[160];
/* The local player's view: it's drawn from the local game with that player swapped into the globals, from a saved
 * state that is loaded again at the next frame. */
static Engine *engine;
static void *viewState;
static int viewPending;
static uint32_t lastPrinted;
static int dropped[G64_SESSION_MAX_PLAYERS];

int netplay_active(void) { return active; }
int netplay_failed(void) { return failed; }
/* The status after a failure starts with the program's name and a colon (netplay_frame). */
const char *netplay_failure(void) { return failed && !strncmp(status, "g64coopdx: ", 11) ? status + 11 : status; }

/* Connecting, step by step (netplay_start, then netplay_poll until it isn't 0). */
enum { C_IDLE, C_RELAY, C_SESSION, C_STARTED, C_FAILED };
static int cstate = C_IDLE;
static int chost; /* this machine hosts */
static char cerror[320], cstatus[160];
static uint32_t cstart, romHash;
static int cwanted, cdeadline, chostPort, cjoined;
static char croom[NET_ROOM_CODE + 1], crelay[256], cjoin[256];
static int clevel;

static int fail_connect(const char *why) {
    snprintf(cerror, sizeof cerror, "%s", why);
    cstate = C_FAILED;
    return -1;
}

/* The host's options for the session (session.h, G64_FLAG_), set before it hosts. */
static int hostFlags;
/* The level editor's game (netplay_start_editor): its flags (G64_FLAG_EDIT, and G64_FLAG_CANVAS for the canvas), and
   1 while the session has no socket yet. The relay that its invite opens a room on, and how the invite goes: 0 not
   asked, 1 waiting for the relay, 2 open, -1 failed. */
static int editorFlags, localOnly, inviteState;
static char inviteRelay[256];
/* The player's own pack before EDIT PACK chose another, which comes back at the game's end. */
static char editorOwnPack[1024];
static int editorPackChanged;
/* The session's pack, as the host made the session: it may stay on this machine (host_offer_pack). */
static int sessionPack;
/* Singleplayer's tools (netplay_start_single): the mode (NETPLAY_SINGLE_), the save file the session started from
   (-1 for none), and that file's progress, which is the session's at its start. */
static int singleMode, singleSlot = -1;
static g64_progress singleProgress;

void netplay_set_normal_ball(int on) { hostFlags = on ? hostFlags | G64_FLAG_NORMAL_BALL : hostFlags & ~G64_FLAG_NORMAL_BALL; }

int netplay_normal_ball(void) { return session && (g64_session_flags(session) & G64_FLAG_NORMAL_BALL) != 0; }

void netplay_set_any_ball(int on) { hostFlags = on ? hostFlags | G64_FLAG_ANY_BALL : hostFlags & ~G64_FLAG_ANY_BALL; }

/* The level pack for the session (pack.h), the ROM this program was started with, and the buffer that holds that
   ROM with the pack's level file after it, which the game reads from once the session has begun. */
static g64_pack pack = {.level = -1};
static const uint8_t *baseRom;
static size_t baseRomSize;
static uint8_t *packRom;
/* On the host: the pack's four files one after another, as joiners download them (g64_pack_blob). */
static uint8_t *packBlob;
/* The folder that keeps downloaded packs, and what this joiner does with the host's offer: PACK_ASK waits for the
   player's answer (netplay_pack_answer), PACK_YES takes every offer (the --accept-pack option), PACK_NO refuses. */
static char packCache[900];
enum { PACK_NO, PACK_ASK, PACK_YES };
static int packPolicy = PACK_NO;
/* The offer that waits for the player's answer: 1 while it waits, and whether this machine has kept that pack. */
static int packAsking, packKept;
static g64_pack keptPack = {.level = -1};
/* What the check of a pack's models.bin asks the game: the retail bank numbers its bank switch has. The rules that
   need the ROM's index run before the game is built (check_pack_ids_and_models). */
static const g64_pack_banks gameBanks = {.exists = g64_rombanks_game_range};

void netplay_set_pack_cache(const char *dir) { snprintf(packCache, sizeof packCache, "%s", dir ? dir : ""); }
void netplay_set_pack_policy(int ask, int yes) { packPolicy = yes ? PACK_YES : ask ? PACK_ASK : PACK_NO; }
int netplay_pack_asking(void) { return packAsking; }
int netplay_pack_kept(void) { return packKept; }
const char *netplay_offer_name(void) { return session ? g64_session_pack_offer(session)->name : ""; }
size_t netplay_offer_size(void) {
    const g64_pack_offer *o;
    if (!session)
        return 0;
    o = g64_session_pack_offer(session);
    return o->manifestSize + o->levSize + o->scriptSize + o->modelsSize;
}
int netplay_offer_script(void) { return session && g64_session_pack_offer(session)->scriptSize > 0; }
size_t netplay_offer_models(void) { return session ? g64_session_pack_offer(session)->modelsSize : 0; }

/* The session's copy of the limit on models.bin must be the pack's. */
typedef char models_limit_matches[G64_PACK_MODELS_LIMIT == G64_PACK_MODELS_MAX ? 1 : -1];

/* The folder of the player's own pack (netplay_set_pack), and 1 when the session's pack is no longer that one: a
   joiner took the host's pack, or dropped its own for a host without one. The next session starts with the player's
   own pack again. */
static char ownPackDir[1024];
static int packTaken;

/* Loads the player's own pack from ownPackDir. Its level file must pass the check of its structure, as a download
 * must: the game's parser trusts the file, and a file that fails the check can crash the game. A folder may come
 * from another player too. */
static int load_own_pack(char *err, size_t errSize) {
    const char *why;
    if (g64_pack_load(ownPackDir, &gameBanks, &pack, err, errSize) != 0)
        return -1;
    /* A pack of a script alone has no level file. */
    why = pack.lev ? g64_pack_check_strict(&pack, NULL) : NULL;
    if (why) {
        snprintf(err, errSize, "the pack's level file doesn't pass the check (%s)", why);
        g64_pack_free(&pack);
        return -1;
    }
    return 0;
}

int netplay_set_pack(const char *dir, char *err, size_t errSize) {
    g64_pack_free(&pack);
    packTaken = 0;
    ownPackDir[0] = 0;
    if (!dir || !dir[0])
        return 0;
    if (strlen(dir) >= sizeof ownPackDir) {
        snprintf(err, errSize, "the level pack's path is too long");
        return -1;
    }
    snprintf(ownPackDir, sizeof ownPackDir, "%s", dir);
    return load_own_pack(err, errSize);
}

int netplay_pack_local(const unsigned char *rom, unsigned long romSize) {
    /* The answer for the pack that is loaded now: the look through the ROM's 48 levels is done once. */
    static char known[sizeof ownPackDir];
    static size_t knownSize;
    static int local;
    if (!pack.lev || !rom)
        return 0;
    if (strcmp(known, ownPackDir) != 0 || knownSize != pack.levSize) {
        snprintf(known, sizeof known, "%s", ownPackDir);
        knownSize = pack.levSize;
        local = g64_pack_rom_level(&pack, rom, romSize) >= 0 || g64_pack_rom_derived(&pack, rom, romSize) >= 0;
    }
    return local;
}

const char *netplay_pack_name(void) { return pack.manifest ? pack.name : ""; }
const char *netplay_pack_dir(void) { return pack.manifest ? ownPackDir : ""; }
int netplay_pack_level(void) { return pack.lev ? pack.level : -1; }

/* A level that the Forge saved from the canvas: its folder holds canvas.txt (forge_save). It plays a song chosen by the
   session's seed, as the canvas does. Such a pack holds game data and never leaves this machine, so no other machine
   has to know. */
#define CANVAS_MARK "canvas.txt"
static int canvas_pack(void) {
    char path[sizeof ownPackDir + 16];
    FILE *f;
    if (!pack.lev || packTaken || pack.level != G64_CANVAS_LEVEL || !ownPackDir[0])
        return 0;
    snprintf(path, sizeof path, "%s/%s", ownPackDir, CANVAS_MARK);
    f = u8_fopen(path, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

void netplay_set_any_world(int on) { hostFlags = on ? hostFlags | G64_FLAG_ANY_WORLD : hostFlags & ~G64_FLAG_ANY_WORLD; }
int netplay_host_any_world(void) { return (hostFlags & G64_FLAG_ANY_WORLD) != 0; }
int netplay_any_world(void) { return session && (g64_session_flags(session) & G64_FLAG_ANY_WORLD) != 0; }
int netplay_any_ball(void) { return session && (g64_session_flags(session) & G64_FLAG_ANY_BALL) != 0; }
int netplay_editor(void) { return session && (g64_session_flags(session) & G64_FLAG_EDIT) != 0; }
int netplay_canvas(void) { return session && (g64_session_flags(session) & G64_FLAG_CANVAS) != 0; }
/* A save of the canvas plays the canvas's song: the host's flag, the same on every machine. */
static int canvas_song(void) { return session && (g64_session_flags(session) & G64_FLAG_CANVAS_SONG) != 0; }

/* This player's colors (netplay_set_colors), and weemitt's table of every player's (g64players.c). */
/* The free camera of this machine (freecam.h). */
static g64_freecam freecam = {1, 0, 0, 0, 0, 0.0f, 0.0f, 0.0f};
/* The Forge's edit mode (below, before netplay_frame). */
static void forge_ack(void *user, const g64_forge_ack *a);
static void forge_reset(void);
static void forge_start_editing(int on);
static int forgeInstance;

void netplay_set_free_camera(int on, int invertY) {
    if (freecam.on != (on != 0))
        g64_freecam_reset(&freecam);
    freecam.on = on != 0;
    freecam.invertY = invertY != 0;
}

int netplay_free_camera_motion(int dx, int dy, int sensitivity) {
    /* While the game's camera stays (a scene, the look-around mode), the mouse turns it with the C buttons. */
    if (!freecam.on || !freecam.active)
        return 0;
    g64_freecam_motion(&freecam, dx, dy, sensitivity);
    return 1;
}

static uint32_t myGlove, myBall;
static char myName[G64_NAME_MAX + 1]; /* below, with the chat */
extern unsigned g64PlayerColor[16][2];

void netplay_set_colors(uint32_t glove, uint32_t ball) {
    myGlove = glove & 0x1FFFFFFFu;
    myBall = ball & 0x1FFFFFFFu;
    /* A model past the lists is the game's own. */
    if (((myGlove >> 25) & 0xFu) >= G64_MODELS)
        myGlove &= 0x1FFFFFFu;
    if (((myBall >> 25) & 0xFu) >= G64_MODELS)
        myBall &= 0x1FFFFFFu;
    /* During a game the change goes to the others (session.h, profile). */
    if (session && active)
        g64_session_set_profile(session, myGlove, myBall, myName);
}

void netplay_apply_colors(void) {
    int p;
    for (p = 0; p < 16; p++)
        g64PlayerColor[p][0] = g64PlayerColor[p][1] = 0;
    for (p = 0; session && p < players && p < 16; p++) {
        uint32_t g, b;
        g64_session_colors(session, p, &g, &b);
        g64PlayerColor[p][0] = g;
        g64PlayerColor[p][1] = b;
    }
}

/* The level the host starts the game in: the host's choice (netplay_set_host_level; the hub's first stage unless
   chosen), the level of netplay_set_start_level for one game (a pack's test), or G64_START_LEVEL for tests. */
static int startLevel = -1, hostLevel = START_LEVEL;
void netplay_set_start_level(int level) { startLevel = level >= 0 && level < G64_NUM_LEVELS ? level : -1; }
void netplay_set_host_level(int level) {
    hostLevel = level >= 0 && level < NETPLAY_HOST_LEVELS ? level : START_LEVEL;
}
int netplay_host_level(void) { return hostLevel; }

static int start_level(void) {
    const char *v = getenv("G64_START_LEVEL");
    int level = v ? atoi(v) : startLevel >= 0 ? startLevel : hostLevel;
    return level >= 0 && level < G64_NUM_LEVELS ? level : START_LEVEL;
}

/* The host's choice to put its room on the relay's list, with a title (netplay_set_public), and when the room was
 * last announced. The list of rooms that the start screen shows comes from a socket of its own (netplay_rooms_). */
static int publicRoom;
static char publicTitle[NET_ROOM_TITLE + 1];
static uint32_t announced;
static net_socket *listSock;
static net_addr listRelays[NET_RELAY_ADDRS];
static int listRelayCount, listCount = -1;
static net_room listRooms[12];
static uint32_t listAsked, listRtt;

/* This player's name (netplay_set_name), and the chat's latest lines with the time each came. Names and chat are
 * the players' own words: they stay out of the game's state and out of its inputs. */
static char myName[G64_NAME_MAX + 1];
/* 1 after netplay_set_name: the start screen then keeps the given name and doesn't read the saved one. */
static int nameChosen;
/* The players whose removal the chat has already said (netplay_kick). */
static int kickNoted[G64_SESSION_MAX_PLAYERS];
/* On the host: each place's number of players so far as last seen (g64_session_epoch), and whether its player's
   coming was handled. On a joiner: the players who were in at the last look. */
static uint32_t seenEpoch[G64_SESSION_MAX_PLAYERS];
static int inNoted[G64_SESSION_MAX_PLAYERS];
static unsigned seenPresent;
static int startAlone;
static int banPeer, banSends;
static uint32_t banTime, listTried;
static void send_ban(void);
#define CHAT_LINES 32
/* A line: a player's name, ": " and their words (at most G64_CHAT_MAX), or "* " and the program's own note. The longest
   note is a script's stop line (G64LuaStopLine, up to 199 characters). */
#define CHAT_NOTE_MAX 199
#define CHAT_TEXT (CHAT_NOTE_MAX + 3)
typedef char chat_text_holds_a_line[CHAT_TEXT >= G64_NAME_MAX + G64_CHAT_MAX + 4 ? 1 : -1];
/* The longest note with a world's name, which a test reads whole from the picture (tests/rom/instances.c). */
typedef char chat_text_holds_the_shut_note[CHAT_TEXT >= sizeof("* That way is shut: players are in Out of This World. "
                                                                  "It opens when everyone is in the hub.") ? 1 : -1];
static char chatLines[CHAT_LINES][CHAT_TEXT];
static uint32_t chatTimes[CHAT_LINES];
static int chatCount;

void netplay_set_name(const char *name) {
    size_t i;
    for (i = 0; i < G64_NAME_MAX && name && name[i]; i++)
        myName[i] = name[i] >= 32 && name[i] < 127 ? name[i] : '?';
    myName[i] = 0;
    nameChosen = 1;
    if (session && active)
        g64_session_set_profile(session, myGlove, myBall, myName);
}

int netplay_name_chosen(void) { return nameChosen; }

/* Player p's name as the program shows it: the name they typed, or "Player N" with their number. */
const char *netplay_display_name(int p) {
    static char shown[4][G64_NAME_MAX + 12];
    static int next;
    const char *name = session ? g64_session_name(session, p) : "";
    char *out = shown[next++ % 4];
    if (name[0])
        snprintf(out, sizeof shown[0], "%s", name);
    else
        snprintf(out, sizeof shown[0], "Player %d", p + 1);
    return out;
}

const char *netplay_name(void) { return myName; }

/* The other players of the last online game (netplay_end). */
#define LAST_PLAYERS 8
static char lastNames[LAST_PLAYERS][G64_NAME_MAX + 12];
static int lastCount;
int netplay_last_count(void) { return lastCount; }
const char *netplay_last_name(int i) { return i >= 0 && i < lastCount ? lastNames[i] : ""; }

int netplay_wait_roster(const char **names, int max) {
    static char kept[G64_SESSION_MAX_PLAYERS][G64_NAME_MAX + 1];
    int p, n = 0;
    if (!session || cstate != C_SESSION || !chost) {
        if (max > 0 && session) {
            names[n++] = myName;
        }
        return n;
    }
    for (p = 0; p < cwanted && p < G64_SESSION_MAX_PLAYERS && n < max; p++) {
        const char *name = p == 0 ? myName : g64_session_name(session, p);
        if (name && name[0]) {
            snprintf(kept[n], sizeof kept[0], "%s", name);
            names[n] = kept[n];
            n++;
        }
    }
    return n;
}

/* Adds a line to the chat's list: a player's words with their name, or a notice (from < 0). */
static void chat_add(int from, const char *text) {
    char *line;
    if (chatCount == CHAT_LINES) {
        memmove(chatLines[0], chatLines[1], sizeof chatLines[0] * (CHAT_LINES - 1));
        memmove(&chatTimes[0], &chatTimes[1], sizeof chatTimes[0] * (CHAT_LINES - 1));
        chatCount--;
    }
    line = chatLines[chatCount];
    if (from < 0) {
        snprintf(line, CHAT_TEXT, "* %s", text);
    } else {
        const char *name = session ? g64_session_name(session, from) : "";
        if (name[0])
            snprintf(line, CHAT_TEXT, "%s: %s", name, text);
        else
            snprintf(line, CHAT_TEXT, "Player %d: %s", from + 1, text);
    }
    chatTimes[chatCount++] = now_ms();
    plog_printf("g64coopdx: chat: %s", line);
}

static void on_chat(void *user, int from, const char *text) {
    (void)user;
    chat_add(from, text);
}

void netplay_chat_send(const char *text) {
    char line[G64_CHAT_MAX + 1];
    size_t i;
    if (!session || failed || !text || !text[0] || g64_session_me(session) < 0)
        return;
    /* The player sees their own line as the others will: with the same characters replaced. */
    for (i = 0; i < G64_CHAT_MAX && text[i]; i++)
        line[i] = text[i] >= 32 && text[i] < 127 ? text[i] : '?';
    line[i] = 0;
    g64_session_chat(session, line);
    chat_add(g64_session_me(session), line);
}

/* The script's line for this player, as of the last picture. */
static char scriptLine[64];
const char *netplay_script_line(void) { return scriptLine; }

int netplay_chat_count(void) { return chatCount; }
const char *netplay_chat_line(int i) { return i >= 0 && i < chatCount ? chatLines[i] : ""; }
unsigned netplay_chat_age(int i) { return i >= 0 && i < chatCount ? now_ms() - chatTimes[i] : 0xFFFFFFFFu; }

static uint32_t build_hash(void);

void netplay_set_public(int on, const char *title) {
    size_t i;
    publicRoom = on != 0;
    for (i = 0; i < NET_ROOM_TITLE && title && title[i]; i++)
        publicTitle[i] = title[i] >= 32 && title[i] < 127 ? title[i] : '?';
    publicTitle[i] = 0;
}

int netplay_public(void) { return publicRoom; }
const char *netplay_public_title(void) { return publicTitle; }

/* The host tells the relay about its room. While the room has free places, before and after the game starts, the
   host announces it every two seconds. The level editor's room is never listed: friends come with its code. */
static int announcedOpen;
static void announce_room(int open) {
    uint32_t t = now_ms();
    if (!publicRoom || !sock || !session || !chost || !crelay[0] || (g64_session_flags(session) & G64_FLAG_EDIT))
        return;
    /* An open room is announced every two seconds. A full room is taken off the list once. */
    if (open ? announced && announcedOpen && t - announced < 2000 : announced && !announcedOpen)
        return;
    announced = t ? t : 1;
    announcedOpen = open;
    /* The list marks a room whose game has started. */
    net_relay_announce(sock, build_hash(), cwanted, g64_session_joined(session),
                       g64_session_flags(session) | (active ? NET_ROOM_STARTED : 0), open,
                       publicTitle[0] ? publicTitle : myName[0] ? myName : "Player 1");
}

/* The list of rooms for the start screen. netplay_rooms_refresh asks the relay again (at most once a second) and
   reads what has come; netplay_rooms_count is -1 until the relay has answered. */
void netplay_rooms_refresh(const char *relay) {
    uint8_t d[NET_MAX_DATAGRAM];
    net_addr from;
    char err[160];
    uint32_t t = now_ms();
    int n;
    if (!relay || !relay[0])
        return;
    if (!listSock) {
        /* A failed try (no network, an unknown name) is made again after three seconds. */
        if (listTried && t - listTried < 3000)
            return;
        listTried = t ? t : 1;
        if (net_init() != 0)
            return;
        listSock = net_open(0, err, sizeof err);
        listRelayCount = listSock ? net_resolve_all(relay, 27065, listRelays, NET_RELAY_ADDRS, err, sizeof err) : -1;
        if (listSock && listRelayCount < 1) {
            net_close(listSock);
            listSock = NULL;
        }
    }
    if (!listSock)
        return;
    while ((n = net_recv(listSock, &from, d, sizeof d)) >= 0) {
        int i, known = 0;
        /* Only the relay's own answer counts. */
        for (i = 0; i < listRelayCount; i++)
            known |= net_addr_equal(&from, &listRelays[i]);
        if (known) {
            /* A list that doesn't parse leaves the last good one as it was. */
            net_room fresh[sizeof listRooms / sizeof listRooms[0]];
            int got = net_rooms_parse(d, n, fresh, (int)(sizeof fresh / sizeof fresh[0]));
            if (got >= 0) {
                memcpy(listRooms, fresh, sizeof listRooms);
                listCount = got;
                /* This machine's own round trip to the relay: the list answers the last question. */
                if (listAsked && t - listAsked < 1000)
                    listRtt = t - listAsked;
            }
        }
    }
    if (listAsked == 0 || t - listAsked >= 1000) {
        listAsked = t ? t : 1;
        net_rooms_ask(listSock, listRelays, listRelayCount, build_hash());
    }
}

int netplay_rooms_count(void) { return listCount; }
/* A room's ping for the list: the host's round trip to the relay, which the relay measures, and this machine's own. 0
 * when the relay hasn't measured the host yet. */
int netplay_room_ping(int i) {
    const net_room *r = netplay_room(i);
    return r && r->ping ? (int)r->ping + (int)listRtt : 0;
}
const net_room *netplay_room(int i) { return i >= 0 && i < listCount ? &listRooms[i] : NULL; }

void netplay_rooms_close(void) {
    if (listSock)
        net_close(listSock);
    listSock = NULL;
    listCount = -1;
    listAsked = 0;
    listTried = 0;
}

/* The players of the session, for the list in the menu. Before the start only the host knows them. */
int netplay_me(void) { return session ? g64_session_me(session) : -1; }
const char *netplay_player_name(int p) { return session ? g64_session_name(session, p) : ""; }
void netplay_set_start_alone(int on) { startAlone = on != 0; }
void netplay_start_now(void) {
    if (session && chost)
        g64_session_begin(session);
}

int netplay_player_present(int p) { return session && g64_session_present(session, p); }
const char *netplay_level_name(int level) { return g64_level_name(level); }

/* Cheats (netplay.h). The view and the names are read while the local game is in the engine (netplay_frame). */
unsigned G64CheatOn(int player);
unsigned G64CheatUsable(int player);
unsigned G64CheatHeld(void);
int G64CheatOpen(void);
int G64HasPlayer(int player);
const char *G64CheatName(int num);
static netplay_cheat_view cheatView;
static char cheatNames[NETPLAY_CHEATS][24];
static void read_cheats(void) {
    int i;
    cheatView.host = me == 0;
    cheatView.open = G64CheatOpen() != 0;
    cheatView.allowed = (cheatView.host || cheatView.open) && netplay_cheats_offered();
    cheatView.held = G64CheatHeld();
    cheatView.here = 0;
    for (i = 0; i < 16; i++) {
        int in = i < players && G64HasPlayer(i);
        cheatView.player_on[i] = in ? G64CheatOn(i) : 0;
        cheatView.player_usable[i] = in ? G64CheatUsable(i) : 0;
        cheatView.here |= in ? 1u << i : 0;
    }
    cheatView.on = cheatView.player_on[me & 15];
    for (i = 0; i < NETPLAY_CHEATS; i++)
        snprintf(cheatNames[i], sizeof cheatNames[i], "%s", G64CheatName(i));
    /* A test: G64_TEST_CHEATS makes the log say each change of what the window shows. */
    {
        static int logOn = -1;
        static netplay_cheat_view last;
        if (logOn < 0)
            logOn = getenv("G64_TEST_CHEATS") != NULL;
        if (logOn > 0 && (logOn == 1 || memcmp(&last, &cheatView, sizeof last) != 0)) {
            logOn = 2;
            last = cheatView;
            plog_printf("g64coopdx: cheats: on %08x held %08x everyone %d allowed %d", cheatView.on, cheatView.held,
                        cheatView.open, cheatView.allowed);
        }
    }
}
const netplay_cheat_view *netplay_cheats(void) { return &cheatView; }
const char *netplay_cheat_name(int num) { return num >= 0 && num < NETPLAY_CHEATS ? cheatNames[num] : ""; }
static void cheat_ask(int op, int target, int a, int b) {
    if (iclient && active && cheatView.allowed)
        g64_iclient_cheat(iclient, op, target, a, b);
}
void netplay_cheat_set(int num, int on, int target) { cheat_ask(G64_CHEAT_SET, target, num, on != 0); }
void netplay_cheat_send(int target, int level) {
    cheat_ask(G64_CHEAT_SEND, target, level < 0 ? G64_CHEAT_HUB : level, 0);
}
void netplay_cheat_health(int target) { cheat_ask(G64_CHEAT_HEALTH, target, 0, 0); }
void netplay_cheat_checkpoint(int target) { cheat_ask(G64_CHEAT_CHECKPOINT, target, 0, 0); }
void netplay_cheat_open(int on) {
    if (me == 0)
        cheat_ask(G64_CHEAT_OPEN, -1, on != 0, 0);
}

/* The names over the other gloves (netplay_set_name_tags). */
static int nameTags = 1;
void netplay_set_name_tags(int on) { nameTags = on != 0; }
int netplay_name_tags(void) { return nameTags; }

/* The level player p is in, for the list of players: the host knows it, a joiner has it from the host's list. -1
 * when it isn't known. */
int netplay_player_level(int p) {
    if (!session || !active)
        return -1;
    if (ihost)
        return g64_ihost_level_of(ihost, p);
    return g64_session_player_level(session, p);
}
int netplay_player_gone(int p) {
    return session && g64_session_me(session) == 0 && p > 0 && g64_session_gone(session, p);
}

/* The ban goes to the relay five times, half a second apart: one lost packet doesn't lose it. The relay holds the
   banned player's place for ten seconds. The repeats can't reach a newcomer. */
static void send_ban(void) {
    uint32_t t = now_ms();
    if (!banSends || !sock || (banTime && t - banTime < 500))
        return;
    banTime = t ? t : 1;
    banSends--;
    net_relay_ban(sock, banPeer);
}

/* The host removes a player: their program is told, and the game goes on without them. */
void netplay_kick(int p) {
    char note[64];
    const net_addr *a;
    int place = 0;
    if (!session || g64_session_me(session) != 0 || p < 1 || p >= g64_session_players(session))
        return;
    snprintf(note, sizeof note, "%s was removed by the host",
             netplay_display_name(p));
    a = g64_session_peer_addr(session, p);
    if (a && a->family == NET_FAMILY_RELAY)
        place = a->ip[0];
    /* A second removal of the same place does nothing: it would reach whoever holds the place next. */
    if (!g64_session_kick(session, p))
        return;
    /* Through the relay the removal is also a ban: the relay refuses that player's address for this room. Only
       the relay sees addresses. The kick message went first; the relay still passes it on. */
    if (place && sock) {
        banPeer = place;
        banSends = 5;
        banTime = 0;
        send_ban();
    }
    kickNoted[p] = 1;
    chat_add(-1, note);
}

/* This program's build id: the commit it was built from (weemitt/studio.mk writes g64build.h), or "dev" for a build
 * without one. Every change to the game's code makes another game, so players of different builds can't play
 * together: the host refuses a joiner whose build differs. The Windows and Linux programs of one commit have the same
 * id. */
#ifdef G64_BUILD_HEADER
#include "g64build.h"
#endif
#ifndef G64_BUILD_ID
#define G64_BUILD_ID "dev"
#endif

const char *netplay_build(void) { return G64_BUILD_ID; }

static uint32_t build_hash(void) { return g64_rom_hash((const uint8_t *)G64_BUILD_ID, strlen(G64_BUILD_ID)); }

/* The index of the ROM's banks, for the rules that need the ROM: those of models.bin (g64_models_check_rom) and the
 * rule for the level file's object ids. With game 1 the banks' ranges come from the game, which reads them from the
 * ROM's code at power-on (port_set_rom_symbols). Before the game is built they come from the table of bankranges.h,
 * which reads the same code: the host offers its pack and a joiner checks a download before then, and from the
 * command line the game isn't even powered on. make rombanks shows that the two give the same ranges. An index
 * without banks, or one that skipped a bank, is refused (g64_rombanks_complete). Returns NULL with a message in err. */
static G64RomBanks *rom_index_of(const uint8_t *rom, size_t romSize, int game, char *err, size_t errSize) {
    G64RomImage img;
    G64RomBanks *index;
    G64RomBanksStats st;
    if (!rom) {
        snprintf(err, errSize, "there's no ROM to check the level pack with");
        return NULL;
    }
    img.rom = rom;
    img.size = romSize;
    index = game ? g64_rombanks_build_game(rom, romSize)
                 : g64_rombanks_build(rom, romSize, g64_bank_rom_range, &img);
    if (!index) {
        snprintf(err, errSize, "out of memory");
        return NULL;
    }
    g64_rombanks_stats(index, &st);
    if (!g64_rombanks_complete(&st)) {
        g64_rombanks_free(index);
        snprintf(err, errSize, "the ROM's banks couldn't be read to check the level pack");
        return NULL;
    }
    return index;
}

static G64RomBanks *rom_index(int game, char *err, size_t errSize) {
    return rom_index_of(baseRom, baseRomSize, game, err, errSize);
}

/* On the host: lets the session send the pack to joiners who lack it, when the pack may travel
 * (g64_pack_may_send). A pack whose level is a level of the ROM holds game data and never travels. A pack that doesn't
 * pass the checks a joiner makes isn't offered either: a joiner would download it and then refuse it. Joiners
 * of such a pack need its folder. The log says why a pack isn't offered. A pack whose level isn't the ROM's, whose
 * level file passes the strict check, and whose level names an object that no bank of the level has stops the session
 * here, before anyone downloads it. Returns 0, or -1 with the message in err. */
static int host_offer_pack(char *err, size_t errSize) {
    g64_pack_offer info;
    g64_pack_banks banks = gameBanks;
    G64RomBanks *index = NULL;
    size_t blobSize, at = 0;
    char why[240];
    const char *idWhy;
    int bad, rule = 0;
    free(packBlob);
    packBlob = NULL;
    if (!pack.manifest) {
        g64_session_send_pack(session, NULL, NULL);
        return 0;
    }
    /* The rule for the level file's object ids runs first, as soon as the pack's level isn't one of the ROM's and its
       level file passes the strict check: on any other file it would give the structure's message as a refused id.
       A failure stops the session even when the models rules below would refuse the pack too. The game's own tables
       aren't read yet: the ROM's code is read at power-on, after this. The rule runs here with the committed tables
       (packrom.h), which make levcheck compares with the game's. check_pack_ids_and_models runs it again with the
       game's tables when the game starts. */
    if (g64_pack_rom_level(&pack, baseRom, baseRomSize) < 0 && g64_pack_check_strict(&pack, NULL) == NULL) {
        idWhy = baseRom ? g64_pack_check_ids_rom(&pack, baseRom, baseRomSize, &rule, &at) : "there's no ROM";
        if (idWhy && rule == 2) {
            snprintf(err, errSize, "the level pack's models were refused: %s (object bank %u)", idWhy, (unsigned)at);
            return -1;
        }
        if (idWhy && rule) {
            snprintf(err, errSize,
                     "the level pack's level file didn't pass the check of its objects: %s (at byte %u)", idWhy,
                     (unsigned)at);
            return -1;
        }
        if (idWhy) {
            snprintf(err, errSize, "the level pack's objects couldn't be checked: %s", idWhy);
            return -1;
        }
    }
    if (pack.models) {
        index = rom_index(0, why, sizeof why);
        if (!index) {
            plog_printf("g64coopdx: %s: the pack isn't sent to other players", why);
            return 0;
        }
        banks.rom = index;
    }
    bad = g64_pack_may_send(&pack, baseRom, baseRomSize, &banks, why, sizeof why);
    g64_rombanks_free(index);
    if (bad) {
        plog_printf("g64coopdx: %s: the pack isn't sent to other players", why);
        return 0;
    }
    packBlob = g64_pack_blob(&pack, &blobSize);
    if (!packBlob)
        return 0;
    memset(&info, 0, sizeof info);
    snprintf(info.name, sizeof info.name, "%s", pack.name);
    info.manifestSize = pack.manifestSize;
    info.levSize = pack.levSize;
    info.scriptSize = pack.scriptSize;
    info.modelsSize = pack.modelsSize;
    g64_session_send_pack(session, &info, packBlob);
    plog_printf("g64coopdx: players without the level pack \"%s\" can download it from this host (%u KB)", pack.name,
                (unsigned)((blobSize + 1023) / 1024));
    return 0;
}

/* On a joiner: takes p as the session's pack, in place of the one this program started with. */
static void take_pack(g64_pack *p) {
    g64_pack_free(&pack);
    packTaken = 1;
    pack = *p;
    memset(p, 0, sizeof *p);
    p->level = -1;
    g64_session_pack_ready(session);
}

void netplay_pack_answer(int yes) {
    if (!packAsking || !session)
        return;
    packAsking = 0;
    if (!yes) {
        fail_connect("you didn't take the host's level pack");
        return;
    }
    if (packKept)
        take_pack(&keptPack);
    else if (g64_session_pack_accept(session) != 0)
        fail_connect("no memory for the host's level pack");
}

/* On a joiner, while it waits for the start: the host's offer of its level pack, and the download. Returns -1 when
 * the session ends here. */
static int joiner_pack(void) {
    const g64_pack_offer *o = g64_session_pack_offer(session);
    g64_pack_state st = g64_session_pack_state(session);
    char err[260];
    if (st == G64_PACK_OFFERED && !packAsking) {
        if (o->manifestSize + o->levSize + o->scriptSize + o->modelsSize == 0) {
            /* The host plays without a pack: so does this machine. */
            g64_pack none = {.level = -1};
            plog_printf("g64coopdx: the host plays without a level pack; this game does too");
            take_pack(&none);
            return 0;
        }
        if (baseRomSize >= 0x0F000000u)
            return fail_connect("the ROM is too large to play the host's level pack with");
        /* A pack that was downloaded before is read from its folder, and checked in full again. The player is
           asked all the same: the pack changes the game. */
        g64_pack_free(&keptPack);
        packKept = packCache[0] && g64_pack_cache_load(packCache, o->id, &gameBanks, &keptPack, err, sizeof err) == 0 &&
                   strcmp(keptPack.name, o->name) == 0;
        if (packPolicy == PACK_NO) {
            g64_pack_free(&keptPack);
            packKept = 0;
            snprintf(err, sizeof err, "the host plays the level pack \"%s\". Start with --pack and its folder, or with "
                                      "--accept-pack to download it from the host",
                     o->name);
            return fail_connect(err);
        }
        packAsking = 1;
        if (packPolicy == PACK_YES)
            netplay_pack_answer(1);
        return cstate == C_FAILED ? -1 : 0;
    }
    if (st == G64_PACK_LOADED) {
        /* Every byte is here, and every byte is untrusted: the pack must read as one, pass the check of its level
           file and the bank check of its models.bin, and be the pack the host named. Its models and the level file's
           object ids must also pass the rules that need this machine's own ROM. */
        const uint8_t *d = g64_session_pack_bytes(session);
        g64_pack_banks banks = gameBanks;
        G64RomBanks *index = NULL;
        g64_pack got;
        char why[200];
        int bad;
        if (o->modelsSize) {
            index = rom_index(0, why, sizeof why);
            if (!index) {
                snprintf(err, sizeof err, "the host's level pack was refused: %s", why);
                return fail_connect(err);
            }
            banks.rom = index;
        }
        bad = g64_pack_from_download(d, g64_session_pack_have(session), o->manifestSize, o->levSize,
                                     o->scriptSize, o->modelsSize, o->id, o->name, &banks, &got, why, sizeof why);
        g64_rombanks_free(index);
        if (bad) {
            snprintf(err, sizeof err, "the host's level pack was refused: %s", why);
            return fail_connect(err);
        }
        /* The rule for the level file's object ids, on this machine's ROM with the committed tables, as the host ran
           it before its offer. The download passed the strict check above. */
        {
            const char *idWhy;
            size_t at = 0;
            int rule = 0;
            idWhy = baseRom ? g64_pack_check_ids_rom(&got, baseRom, baseRomSize, &rule, &at) : "there's no ROM";
            if (idWhy) {
                g64_pack_free(&got);
                if (rule == 2)
                    snprintf(err, sizeof err, "the host's level pack was refused: %s (object bank %u)", idWhy,
                             (unsigned)at);
                else if (rule)
                    snprintf(err, sizeof err,
                             "the host's level pack was refused: its level file didn't pass the check of its "
                             "objects: %s (at byte %u)",
                             idWhy, (unsigned)at);
                else
                    snprintf(err, sizeof err, "the host's level pack was refused: its objects couldn't be checked: %s",
                             idWhy);
                return fail_connect(err);
            }
        }
        if (!packCache[0] || g64_pack_cache_save(packCache, &got, why, sizeof why) != 0)
            plog_printf("g64coopdx: the level pack wasn't kept for the next time");
        plog_printf("g64coopdx: downloaded the level pack \"%s\" from the host", got.name);
        take_pack(&got);
    }
    return 0;
}

/* The rules that need the ROM, on the session's pack before the game is built. models.bin must pass
 * g64_models_check_rom: the pack's models must not hold the ROM's own ids or data. Every object the level file names
 * must be in a bank the level will have (g64_pack_check_level_ids). The retail object banks that models.bin names
 * must have their sprites' textures (g64_pack_check_retail_sprites). The host checked these before it offered the
 * pack, and a joiner checked a download, with the table of bankranges.h. Here the banks' ranges and the level's banks
 * are the game's own, read at power-on (rom_index). The index is built for the check and freed after it. Returns 0
 * when the pack passes. */
static int check_pack_ids_and_models(char *err, size_t errSize) {
    G64RomBanks *index;
    const char *why;
    size_t at = 0;
    g64_level_banks banks;
    int n;
    /* The rule for the level file's object ids needs a level file whose structure passes the check. Every pack
       does: a folder's pack is refused at its load otherwise (load_own_pack), and so is a download. */
    int ids = g64_pack_check_strict(&pack, NULL) == NULL;
    if (!pack.models && !ids)
        return 0;
    index = rom_index(1, err, errSize);
    if (!index)
        return -1;
    why = pack.models ? g64_models_check_rom(pack.models, pack.modelsSize, index, &at) : NULL;
    if (why) {
        g64_rombanks_free(index);
        snprintf(err, errSize, "the level pack's models.bin didn't pass the check: %s (at byte %u)", why,
                 (unsigned)at);
        return -1;
    }
    if (pack.models) {
        unsigned bank;
        why = g64_pack_check_retail_sprites(pack.level, &pack.modelsInfo, index, &bank);
        if (why) {
            g64_rombanks_free(index);
            snprintf(err, errSize, "the level pack's models were refused: %s (object bank %u)", why, bank);
            return -1;
        }
    }
    if (!ids) {
        g64_rombanks_free(index);
        return 0;
    }
    /* The level's banks from the game's own tables, which power-on has read from the ROM. */
    n = g64_level_object_banks_game(pack.level, banks.num, G64_LEVEL_BANKS_MAX);
    if (n < 1 || n > G64_LEVEL_BANKS_MAX) {
        g64_rombanks_free(index);
        snprintf(err, errSize, "the banks of the level pack's level couldn't be read from the game");
        return -1;
    }
    banks.count = (unsigned)n;
    why = g64_pack_check_level_ids(&pack, &banks, g64_rombanks_bank_has, index, &at);
    g64_rombanks_free(index);
    if (why) {
        snprintf(err, errSize, "the level pack's level file didn't pass the check of its objects: %s (at byte %u)",
                 why, (unsigned)at);
        return -1;
    }
    return 0;
}

/* The checks a host runs on its pack before it offers it (host_offer_pack and check_pack_ids_and_models), on the pack
 * in dir, for MODS's CHECK. The pack is read into a copy of its own: the chosen pack stays as it is. A pack made from
 * one of the ROM's levels is checked too: it plays on this machine, and the game reads it all the same. */
int netplay_check_pack(const char *dir, const unsigned char *rom, unsigned long romSize, char *what, size_t whatSize,
                       char *err, size_t errSize) {
    g64_pack p;
    G64RomBanks *index;
    const char *why;
    size_t at = 0;
    int rule = 0;
    memset(&p, 0, sizeof p);
    p.level = -1;
    snprintf(what, whatSize, "OK");
    err[0] = 0;
    /* The files, with the bank check of models.bin. */
    if (g64_pack_load(dir, &gameBanks, &p, err, errSize) != 0) {
        snprintf(what, whatSize, "%s", strstr(err, "models.bin") ? "MODELS" : strstr(err, "level.lev") ? "LEVEL FILE"
                                        : strstr(err, "script")    ? "SCRIPT" : "FILES");
        return -1;
    }
    /* A pack of a script alone has no level file: its script was checked when it was read. */
    if (!p.lev) {
        g64_pack_free(&p);
        return 0;
    }
    /* The level file's structure. */
    why = g64_pack_check_strict(&p, &at);
    if (why) {
        snprintf(what, whatSize, "LEVEL FILE");
        snprintf(err, errSize, "the pack's level file doesn't pass the check (%s, at byte %u)", why, (unsigned)at);
        g64_pack_free(&p);
        return -1;
    }
    /* The level file's object ids against the level's banks, then the retail banks' sprites. A copy of a level of the
       ROM has the ROM's own ids. */
    if (g64_pack_rom_level(&p, rom, romSize) < 0) {
        why = rom ? g64_pack_check_ids_rom(&p, rom, romSize, &rule, &at) : "there's no ROM";
        if (why) {
            snprintf(what, whatSize, "%s", rule == 2 ? "SPRITES" : rule ? "OBJECTS" : "ROM");
            if (rule == 2)
                snprintf(err, errSize, "the level pack's models were refused: %s (object bank %u)", why, (unsigned)at);
            else if (rule)
                snprintf(err, errSize, "the level pack's level file didn't pass the check of its objects: %s (at byte %u)",
                         why, (unsigned)at);
            else
                snprintf(err, errSize, "the level pack's objects couldn't be checked: %s", why);
            g64_pack_free(&p);
            return -1;
        }
    }
    /* The rules of models.bin that need the ROM. */
    if (p.models) {
        index = rom_index_of(rom, romSize, 0, err, errSize);
        if (!index) {
            snprintf(what, whatSize, "ROM");
            g64_pack_free(&p);
            return -1;
        }
        why = g64_models_check_rom(p.models, p.modelsSize, index, &at);
        g64_rombanks_free(index);
        if (why) {
            snprintf(what, whatSize, "MODELS");
            snprintf(err, errSize, "the level pack's models.bin didn't pass the check: %s (at byte %u)", why,
                     (unsigned)at);
            g64_pack_free(&p);
            return -1;
        }
    }
    g64_pack_free(&p);
    return 0;
}

int netplay_pack_game_data(const char *dir, const unsigned char *rom, unsigned long romSize) {
    g64_pack p;
    char err[200];
    int r;
    memset(&p, 0, sizeof p);
    p.level = -1;
    if (!rom || g64_pack_load(dir, &gameBanks, &p, err, sizeof err) != 0)
        return -1;
    r = g64_pack_rom_level(&p, rom, romSize) >= 0 || g64_pack_rom_derived(&p, rom, romSize) >= 0;
    g64_pack_free(&p);
    return r;
}

/* Makes the session once the socket is ready: at once in the direct mode, after the relay's answer through it. */
static int make_session(void) {
    if (crelay[0] && !chost) {
        net_addr hostAddr = net_relay_player(0);
        session = g64_session_join(sock, &hostAddr, romHash, myName);
    } else if (crelay[0]) {
        session = g64_session_host(sock, cwanted, romHash, start_level(), cdeadline > 0 ? cdeadline : DEADLINE);
    } else if (cjoin[0]) {
        net_addr to;
        char err[160];
        if (net_resolve(cjoin, G64_DEFAULT_PORT, &to, err, sizeof err) != 0)
            return fail_connect(err);
        session = g64_session_join(sock, &to, romHash, myName);
    } else {
        session = g64_session_host(sock, cwanted, romHash, start_level(), cdeadline > 0 ? cdeadline : DEADLINE);
    }
    if (session) {
        /* The host alone decides whether a save of the canvas plays the canvas's song: canvas.txt is in its folder,
           not in the pack. Every machine then plays the same song. */
        g64_session_set_flags(session, hostFlags | editorFlags | (chost && canvas_pack() ? G64_FLAG_CANVAS_SONG : 0));
        /* The game's seed: any number, the same on every machine from the start on. */
        g64_session_set_seed(session, now_ms() * 2654435761u ^ (uint32_t)(size_t)&hostFlags);
        sessionPack = pack.manifest != NULL;
        g64_session_set_colors(session, myGlove, myBall);
        g64_session_set_build(session, build_hash());
        g64_session_set_pack(session, pack.manifest ? pack.id : NULL);
        if (chost) {
            char err[320];
            if (host_offer_pack(err, sizeof err) != 0)
                return fail_connect(err);
        }
        g64_session_set_name(session, myName);
        g64_session_on_chat(session, on_chat, NULL);
    }
    if (!session) {
        char why[96];
        snprintf(why, sizeof why, "can't start the session (2 to %d players)", G64_SESSION_MAX_PLAYERS);
        return fail_connect(why);
    }
    cstate = C_SESSION;
    cstart = now_ms();
    return 0;
}

static int start_session(const char *join, int hostPort, const char *relay, const char *room, int wanted,
                         int deadline, const uint8_t *rom, size_t romSize, char *err, size_t errSize);

int netplay_start(const char *join, int hostPort, const char *relay, const char *room, int wanted, int deadline,
                  const uint8_t *rom, size_t romSize, char *err, size_t errSize) {
    netplay_cancel();
    editorFlags = localOnly = inviteState = singleMode = 0;
    singleSlot = -1;
    inviteRelay[0] = 0;
    return start_session(join, hostPort, relay, room, wanted, deadline, rom, romSize, err, errSize);
}

/* The level editor's game has room for this many players: the host and friends who come with the invite. */
#define EDITOR_PLACES 8

int netplay_start_editor(int level, int canvas, const char *packDir, const char *relay, const uint8_t *rom,
                         size_t romSize, char *err, size_t errSize) {
    netplay_cancel();
    if (packDir && packDir[0]) {
        snprintf(editorOwnPack, sizeof editorOwnPack, "%s", ownPackDir);
        editorPackChanged = 1;
        if (netplay_set_pack(packDir, err, errSize) != 0) {
            char why[200];
            netplay_set_pack(editorOwnPack, why, sizeof why);
            editorPackChanged = 0;
            return fail_connect(err);
        }
        if (!pack.lev) {
            char why[200];
            snprintf(err, errSize, "a pack of a script alone has no level to edit");
            netplay_set_pack(editorOwnPack, why, sizeof why);
            editorPackChanged = 0;
            return fail_connect(err);
        }
        level = pack.level;
    } else if (!canvas && pack.manifest) {
        /* EDIT LEVEL edits the game's own level: the player's own pack plays no part, as in LEVEL SELECT. It comes
           back after the game. */
        snprintf(editorOwnPack, sizeof editorOwnPack, "%s", ownPackDir);
        editorPackChanged = 1;
        netplay_set_pack(NULL, err, errSize);
    }
    editorFlags = G64_FLAG_EDIT | (canvas ? G64_FLAG_CANVAS : 0);
    singleMode = 0;
    singleSlot = -1;
    localOnly = 1;
    inviteState = 0;
    snprintf(inviteRelay, sizeof inviteRelay, "%s", relay ? relay : "");
    startAlone = 1;
    netplay_set_start_level(canvas ? G64_CANVAS_LEVEL : level);
    if (start_session(NULL, 0, NULL, NULL, EDITOR_PLACES, 0, rom, romSize, err, errSize) != 0)
        return -1;
    return 0;
}

/* Solo's save file and the game's cartridge id (weemitt's platform.c and g64solo.c). */
int port_solo_save_read(unsigned char *out);
int port_solo_save_reread(unsigned char *out);
void port_solo_save_write(const unsigned char *data);
void port_solo_save_backup(void);
void G64SoloCartId(char out[4]);

int netplay_save_files(netplay_save_file out[NETPLAY_SAVE_FILES]) {
    unsigned char data[G64_SLOTS_SIZE];
    g64_slot_info info[G64_SLOTS];
    char cart[4];
    int n, i;
    memset(data, 0, sizeof data);
    n = port_solo_save_read(data);
    G64SoloCartId(cart);
    g64_slots_read(data, n > 0 ? (size_t)n : 0, cart, info);
    for (i = 0; i < NETPLAY_SAVE_FILES; i++) {
        out[i].used = info[i].used;
        snprintf(out[i].name, sizeof out[i].name, "%s", info[i].name);
        out[i].levels = info[i].levels_done;
    }
    return 0;
}

int netplay_start_single(int mode, int slot, int level, const char *packDir, const uint8_t *rom, size_t romSize,
                         char *err, size_t errSize) {
    g64_slot_info info[G64_SLOTS];
    netplay_cancel();
    singleMode = 0;
    singleSlot = -1;
    if (mode == NETPLAY_SINGLE_PACK) {
        if (!packDir || !packDir[0]) {
            snprintf(err, errSize, "there's no level pack");
            return fail_connect(err);
        }
        snprintf(editorOwnPack, sizeof editorOwnPack, "%s", ownPackDir);
        editorPackChanged = 1;
        if (netplay_set_pack(packDir, err, errSize) != 0) {
            char why[200];
            netplay_set_pack(editorOwnPack, why, sizeof why);
            editorPackChanged = 0;
            return fail_connect(err);
        }
        /* A pack of a script alone plays in the game's own levels, from the level that HOST GAME's LEVEL bar
           names. */
        level = pack.lev ? pack.level : start_level();
    } else if (mode == NETPLAY_SINGLE_LEVELS || mode == NETPLAY_SINGLE_CHEATS) {
        /* The save file's progress, read now: the session starts with it, and its progress goes back into it. */
        unsigned char data[G64_SLOTS_SIZE];
        char cart[4];
        int n;
        memset(data, 0, sizeof data);
        n = port_solo_save_read(data);
        G64SoloCartId(cart);
        g64_slots_read(data, n > 0 ? (size_t)n : 0, cart, info);
        if (slot < 0 || slot >= G64_SLOTS || !info[slot].used) {
            snprintf(err, errSize, "that save file is empty");
            return fail_connect(err);
        }
        singleProgress = info[slot].progress;
        singleSlot = slot;
        port_solo_save_backup();
        /* The player's own pack plays no part: the game's own levels are played. */
        if (pack.manifest) {
            snprintf(editorOwnPack, sizeof editorOwnPack, "%s", ownPackDir);
            editorPackChanged = 1;
            netplay_set_pack(NULL, err, errSize);
        }
    } else {
        snprintf(err, errSize, "no such mode");
        return fail_connect(err);
    }
    if (level < 0 || level >= G64_NUM_LEVELS) {
        snprintf(err, errSize, "no such level");
        if (editorPackChanged) {
            char why[200];
            netplay_set_pack(editorOwnPack, why, sizeof why);
            editorPackChanged = 0;
        }
        singleSlot = -1;
        return fail_connect(err);
    }
    singleMode = mode;
    editorFlags = 0;
    localOnly = 1;
    inviteState = 0;
    inviteRelay[0] = 0;
    startAlone = 1;
    netplay_set_start_level(level);
    if (start_session(NULL, 0, NULL, NULL, 2, 0, rom, romSize, err, errSize) != 0)
        return -1;
    return 0;
}

int netplay_single(void) { return active || cstate != C_IDLE ? singleMode : 0; }

int netplay_cheats_offered(void) { return singleMode != NETPLAY_SINGLE_LEVELS; }

/* The session's progress goes back into the save file it started from: the level bits and the all-garib bits are
   joined, and the hub's target and level take the larger value (g64_slots_merge). The file is read again first: it
   is the player's, and nothing else of it changes. */
static void single_write_back(const g64_progress *p) {
    unsigned char data[G64_SLOTS_SIZE];
    char cart[4];
    int n;
    if ((singleMode != NETPLAY_SINGLE_LEVELS && singleMode != NETPLAY_SINGLE_CHEATS) || singleSlot < 0 || !p)
        return;
    memset(data, 0, sizeof data);
    n = port_solo_save_reread(data);
    G64SoloCartId(cart);
    if (n != G64_SLOTS_SIZE || !g64_slots_merge(data, cart, singleSlot, p))
        return;
    port_solo_save_write(data);
    plog_printf("g64coopdx: save file %d: progress written: levels %08x, all garibs %08x, hub target %u, hub level %u",
                singleSlot + 1, p->levels, p->all_garibs, p->hub_target, p->hub_level);
}

static int start_session(const char *join, int hostPort, const char *relay, const char *room, int wanted,
                         int deadline, const uint8_t *rom, size_t romSize, char *err, size_t errSize) {
    cerror[0] = 0;
    packAsking = packKept = 0;
    if (packTaken) {
        /* The last session's pack was the host's. This session starts with the player's own, or with none. */
        char why[200];
        g64_pack_free(&pack);
        packTaken = 0;
        if (ownPackDir[0] && load_own_pack(why, sizeof why) != 0) {
            snprintf(err, errSize, "%s", why);
            return fail_connect(err);
        }
    }
    /* The canvas is no pack of the session's: every machine makes it from its own ROM at the start. The player's own
       pack comes back after the game. */
    if ((editorFlags & G64_FLAG_CANVAS) && pack.manifest) {
        g64_pack_free(&pack);
        packTaken = 1;
    }
    cjoined = 0;
    cstatus[0] = 0;
    chatCount = 0;
    memset(kickNoted, 0, sizeof kickNoted);
    announced = 0;
    netplay_rooms_close();
    romHash = g64_rom_hash(rom, romSize);
    baseRom = rom;
    baseRomSize = romSize;
    cwanted = wanted;
    cdeadline = deadline;
    chost = !join && !room;
    chostPort = hostPort;
    snprintf(crelay, sizeof crelay, "%s", relay ? relay : "");
    snprintf(cjoin, sizeof cjoin, "%s", join ? join : "");
    snprintf(croom, sizeof croom, "%s", room ? room : "");
    /* The level editor's game opens no network port: its invite does that later (netplay_invite). */
    if (!localOnly && net_init() != 0) {
        snprintf(err, errSize, "the network didn't start");
        return fail_connect(err);
    }
    sock = localOnly ? NULL : net_open(join || relay ? 0 : (uint16_t)hostPort, err, errSize);
    if (!sock && !localOnly)
        return fail_connect(err);
    cstart = now_ms();
    if (relay) {
        net_addr relays[NET_RELAY_ADDRS];
        int count = net_resolve_all(relay, 27065, relays, NET_RELAY_ADDRS, err, errSize);
        if (count < 0)
            return fail_connect(err);
        if (room ? net_relay_join(sock, relays, count, room) : net_relay_host(sock, relays, count)) {
            snprintf(err, errSize, "a room code has %d letters and digits", NET_ROOM_CODE);
            return fail_connect(err);
        }
        cstate = C_RELAY;
        return 0;
    }
    if (make_session() != 0) {
        snprintf(err, errSize, "%s", cerror);
        return -1;
    }
    return 0;
}

int netplay_poll(void) {
    uint32_t t = now_ms();
    if (cstate == C_FAILED)
        return -1;
    if (cstate == C_STARTED)
        return 1;
    if (cstate == C_IDLE)
        return fail_connect("not connecting");
    if (sock)
        net_relay_tick(sock, t);
    if (cstate == C_RELAY) {
        uint8_t d[NET_MAX_DATAGRAM];
        net_addr from;
        /* The relay's own answers are handled inside net_recv; nothing else comes before the room is ready. */
        while (net_recv(sock, &from, d, sizeof d) >= 0) {
        }
        if (net_relay_state(sock) < 0)
            return fail_connect(net_relay_refusal(sock) == 2   ? "that room is full"
                                : net_relay_refusal(sock) == 3 ? "the host has removed you from that room"
                                : net_relay_refusal(sock) == 4 ? "your address has 4 open games"
                                                               : "there's no room with that code");
        if (net_relay_state(sock) == 0) {
            if ((int32_t)(t - cstart) > 15000) {
                char why[300];
                snprintf(why, sizeof why, "no answer from the relay at %s", crelay);
                return fail_connect(why);
            }
            snprintf(cstatus, sizeof cstatus, "Connecting to the relay...");
            return 0;
        }
        if (!croom[0])
            snprintf(croom, sizeof croom, "%s", net_relay_code(sock));
        if (make_session() != 0)
            return -1;
    }
    {
        g64_session_state st = g64_session_poll(session, t, NULL, NULL);
        if (st == G64_SESSION_FAILED)
            return fail_connect(g64_session_error(session));
        /* The relay's word of a ban, for a joiner whose kick message was lost. The relay's word isn't sealed, so
           it counts only once the host has also been silent for three seconds. */
        if (!chost && crelay[0] && net_relay_state(sock) < 0 && g64_session_host_silent(session, t) > 3000)
            return fail_connect("the host has removed you from that room");
        send_ban();
        /* A host that asked for it starts alone; the others join the running game. */
        if (chost && startAlone && st == G64_SESSION_WAITING) {
            g64_session_begin(session);
            st = g64_session_poll(session, t, NULL, NULL);
        }
        announce_room(g64_session_joined(session) < cwanted);
        if (st == G64_SESSION_STARTED) {
            me = g64_session_me(session);
            players = g64_session_players(session);
            clevel = g64_session_level(session);
            cstate = C_STARTED;
            active = 1;
            return 1;
        }
        /* The session can be made in this same call, a moment after t was read: the difference is signed. */
        if (!chost && (int32_t)(t - cstart) > CONNECT_TIMEOUT_MS)
            return fail_connect("nobody came");
        cjoined = g64_session_joined(session);
        if (!chost && joiner_pack() != 0)
            return -1;
        if (chost)
            snprintf(cstatus, sizeof cstatus, "%d of %d players are in", cjoined, cwanted);
        else if (packAsking)
            snprintf(cstatus, sizeof cstatus, "The host plays a level pack.");
        else if (g64_session_pack_state(session) == G64_PACK_LOADING)
            snprintf(cstatus, sizeof cstatus, "Downloading the level pack: %u of %u KB",
                     (unsigned)(g64_session_pack_have(session) / 1024), (unsigned)((netplay_offer_size() + 1023) / 1024));
        else
            snprintf(cstatus, sizeof cstatus, "Waiting for the host to start...");
    }
    return 0;
}

static void keep_last_names(void) {
    /* Who played: the start screen shows them as friends. */
    if (session && players > 0) {
        int p;
        lastCount = 0;
        for (p = 0; p < players && lastCount < LAST_PLAYERS; p++)
            if (p != me && (g64_session_present(session, p) || ((g64_session_start_members(session) >> p) & 1)) &&
                g64_session_name(session, p)[0])
                snprintf(lastNames[lastCount++], sizeof lastNames[0], "%s", g64_session_name(session, p));
    }
}

void netplay_cancel(void) {
    keep_last_names();
    /* A host that gives up takes its room off the list. */
    if (session && sock && chost && publicRoom && crelay[0] && cstate != C_STARTED)
        net_relay_announce(sock, build_hash(), cwanted, 0, 0, 0, publicTitle[0] ? publicTitle : myName);
    netplay_rooms_close();
    packAsking = packKept = 0;
    g64_pack_free(&keptPack);
    /* The others learn at once that this player has gone, and a host's room closes at the relay at once. */
    if (session && !failed)
        g64_session_bye(session);
    if (sock && chost && crelay[0])
        net_relay_close(sock);
    if (session) {
        g64_session_free(session);
        session = NULL;
    }
    if (sock) {
        net_close(sock);
        sock = NULL;
    }
    cstate = C_IDLE;
    active = 0;
}

const char *netplay_wait_status(void) { return cstatus; }
const char *netplay_error(void) { return cerror; }
const char *netplay_room_code(void) { return cstate >= C_SESSION && crelay[0] ? croom : ""; }
int netplay_joined(void) { return cjoined; }
int netplay_level(void) { return clevel; }
int netplay_players(void) { return players; }
int netplay_is_host(void) { return chost; }

/* The level editor's invite: the game, which runs alone with no socket, gets one now and a room on the relay. Players
 * then join the running game by the room's code, as any started game takes them. Nothing in the game changes. */
int netplay_can_invite(void) {
    /* A pack that stays on this machine can't go to joiners: the host would refuse them all. */
    return active && !failed && chost && localOnly && inviteState <= 0 && inviteRelay[0] &&
           (!sessionPack || packBlob != NULL);
}

void netplay_invite(void) {
    net_addr relays[NET_RELAY_ADDRS];
    char err[200];
    int count;
    if (!netplay_can_invite())
        return;
    if (net_init() != 0) {
        chat_add(-1, "The network didn't start.");
        inviteState = -1;
        return;
    }
    count = net_resolve_all(inviteRelay, 27065, relays, NET_RELAY_ADDRS, err, sizeof err);
    if (count >= 0 && !sock)
        sock = net_open(0, err, sizeof err);
    if (count < 0 || !sock || net_relay_host(sock, relays, count) != 0) {
        chat_add(-1, count < 0 || !sock ? err : "The relay didn't answer.");
        if (sock) {
            net_close(sock);
            sock = NULL;
        }
        inviteState = -1;
        return;
    }
    cstart = now_ms();
    inviteState = 1;
    plog_printf("g64coopdx: invite: asking the relay at %s for a room", inviteRelay);
}

/* Once a frame: the relay's answer to the invite. */
static void invite_poll(void) {
    uint8_t d[NET_MAX_DATAGRAM];
    net_addr from;
    if (inviteState != 1 || !sock)
        return;
    net_relay_tick(sock, now_ms());
    /* Nothing but the relay's own answers comes before the room is ready. */
    while (net_recv(sock, &from, d, sizeof d) >= 0) {
    }
    if (net_relay_state(sock) == 0 && (int32_t)(now_ms() - cstart) <= 15000)
        return;
    if (net_relay_state(sock) <= 0) {
        chat_add(-1, "The relay didn't answer.");
        net_close(sock);
        sock = NULL;
        inviteState = -1;
        return;
    }
    snprintf(croom, sizeof croom, "%s", net_relay_code(sock));
    snprintf(crelay, sizeof crelay, "%s", inviteRelay);
    g64_session_set_socket(session, sock);
    localOnly = 0;
    inviteState = 2;
    {
        char note[64];
        snprintf(note, sizeof note, "Room code: %s", croom);
        chat_add(-1, note);
    }
    printf("g64coopdx: Room code: %s\n", croom);
    fflush(stdout);
    plog_printf("g64coopdx: invite: room %s is open", croom);
}

int netplay_inviting(void) { return inviteState; }

static int (*waitHook)(void);
void netplay_set_wait_hook(int (*hook)(void)) { waitHook = hook; }

int netplay_connect(const char *join, int hostPort, const char *relay, const char *room, int wanted, int deadline,
                    const uint8_t *rom, size_t romSize, int *level, int *outPlayers, char *err, size_t errSize) {
    int r, lastJoined = 0, shownCode = 0;
    if (relay)
        printf("g64coopdx: connecting to the relay at %s\n", relay);
    else if (join)
        printf("g64coopdx: joining %s\n", join);
    else
        printf("g64coopdx: hosting on UDP port %d for %d players\n", hostPort, wanted);
    fflush(stdout);
    if (netplay_start(join, hostPort, relay, room, wanted, deadline, rom, romSize, err, errSize) != 0)
        return -1;
    while ((r = netplay_poll()) == 0) {
        if (relay && !room && !shownCode && netplay_room_code()[0]) {
            shownCode = 1;
            printf("g64coopdx: hosting for %d players. Room code: %s\n", wanted, netplay_room_code());
            printf("g64coopdx: the others join with --online-join %s\n", netplay_room_code());
            fflush(stdout);
        }
        if (!join && !room && netplay_joined() != lastJoined) {
            lastJoined = netplay_joined();
            printf("g64coopdx: %d of %d players\n", lastJoined, wanted);
            fflush(stdout);
        }
        if (waitHook && waitHook()) {
            netplay_cancel();
            err[0] = 0;
            return NETPLAY_GAVE_UP;
        }
        sleep_ms(10);
    }
    if (r < 0) {
        snprintf(err, errSize, "%s", netplay_error());
        return -1;
    }
    *level = netplay_level();
    *outPlayers = players;
    if (room)
        printf("g64coopdx: joined room %s\n", room);
    printf("g64coopdx: the game starts; you're player %d of %d\n", me + 1, players);
    fflush(stdout);
    return 0;
}

/* On the host, its own player and the host's part talk through a queue, in this program: each message waits until
 * the next netplay_frame. */
#define LOCAL_QUEUE 256
typedef struct {
    int to_host;
    size_t len;
    uint8_t data[1200];
} local_message;
static local_message localQueue[LOCAL_QUEUE];
static int localCount;

static void queue_local(int to_host, const uint8_t *data, size_t len) {
    if (localCount >= LOCAL_QUEUE || len > sizeof localQueue[0].data)
        return;
    localQueue[localCount].to_host = to_host;
    localQueue[localCount].len = len;
    memcpy(localQueue[localCount].data, data, len);
    localCount++;
}

static void flush_local(void) {
    static local_message batch[LOCAL_QUEUE];
    int i, n = localCount;
    /* Handling a message can queue new ones: they wait for the next flush. */
    memcpy(batch, localQueue, sizeof(local_message) * (size_t)n);
    localCount = 0;
    for (i = 0; i < n; i++) {
        if (batch[i].to_host)
            g64_ihost_receive(ihost, 0, batch[i].data, batch[i].len);
        else
            g64_iclient_receive(iclient, batch[i].data, batch[i].len);
    }
}

/* The session's game messages go to the instances. */
static void on_game(void *user, int from, const uint8_t *data, size_t len) {
    (void)user;
    if (ihost)
        g64_ihost_receive(ihost, from, data, len);
    else if (iclient)
        g64_iclient_receive(iclient, data, len);
}

static void host_send(void *user, int to, const uint8_t *data, size_t len) {
    (void)user;
    if (to == 0)
        queue_local(0, data, len);
    else
        g64_session_send_game(session, to, data, len);
}

static void client_send(void *user, int to, const uint8_t *data, size_t len) {
    (void)user, (void)to;
    if (ihost)
        queue_local(1, data, len);
    else
        g64_session_send_game(session, 0, data, len);
}

/* For tests of the whole program: G64_TEST_EXITS="level:frame:player:type,..." gives weemitt's g64TestExits. Every
 * machine of the session must have the same value. */
static void read_test_exits(void) {
    const char *v = getenv("G64_TEST_EXITS");
    int i = 0;
    while (v && *v && i < TEST_EXITS) {
        G64TestExit t;
        if (sscanf(v, "%d:%d:%d:%d", &t.level, &t.frame, &t.player, &t.type) != 4)
            break;
        g64TestExits[i++] = t;
        v = strchr(v, ',');
        if (v)
            v++;
    }
}

/* The host's self-check. On the host, its own player's game and the host's reference copy of the same instance run
 * in one process. Every 10th confirmed frame, their states must be equal. When they aren't, the log lists where the
 * game's memory differs, as N64 addresses (no contents): the place to look for what isn't deterministic. */
#define CHECK_EVERY 10
#define CHECK_KEEP 4
#define CHECK_REPORTS 5
#define RAM_BYTES 0x1800000u
typedef struct {
    int used, instance;
    uint32_t frame;
    void *state;
} kept_state;
static kept_state kept[CHECK_KEEP];
static unsigned char *ramCopy;
static int reports;

static void on_reference_final(void *user, int instance, uint32_t frame, const void *state) {
    kept_state *k = &kept[(frame / CHECK_EVERY) % CHECK_KEEP];
    (void)user;
    if (frame % CHECK_EVERY != 0 || instance != g64_iclient_instance(iclient) || !k->state)
        return;
    memcpy(k->state, state, engine_state_used(state));
    k->used = 1;
    k->instance = instance;
    k->frame = frame;
}

/* Lists the ranges of the game's memory where two states differ (at most 40, merged across gaps under 16 bytes). */
static void report_difference(const void *reference, const void *local, int instance, uint32_t frame) {
    const unsigned char *ram = engine_ram(engine);
    uint32_t i, start = 0, end = 0, total = 0;
    int ranges = 0, open = 0;
    char line[1024];
    size_t n;
    rb_engine_release();
    engine_load(engine, reference);
    memcpy(ramCopy, ram, RAM_BYTES);
    engine_load(engine, local);
    n = (size_t)snprintf(line, sizeof line, "g64coopdx: self-check: level %d (instance %d), frame %u differs at",
                         g64_iclient_level(iclient), instance, frame);
    for (i = 0; i < RAM_BYTES; i++) {
        if (ram[i] == ramCopy[i])
            continue;
        total++;
        if (open && i - end < 16) {
            end = i + 1;
            continue;
        }
        if (open && ranges < 40 && n < sizeof line - 40)
            n += (size_t)snprintf(line + n, sizeof line - n, " %08x+%u", 0x80000000u + start, end - start);
        if (open)
            ranges++;
        open = 1;
        start = i;
        end = i + 1;
    }
    if (open && ranges < 40 && n < sizeof line - 40)
        n += (size_t)snprintf(line + n, sizeof line - n, " %08x+%u", 0x80000000u + start, end - start);
    if (open)
        ranges++;
    plog_printf("%s; %u bytes in %d ranges", line, total, ranges);
}

static void on_move(void *user, int player, int exit_type, int from_level, int level, int world, uint32_t join,
                    const g64_progress *g) {
    (void)user;
    plog_printf(exit_type < 0 ? "g64coopdx: player %d came into the game (%d): from level %d to level %d (world %d), "
                                "joining at frame %u; progress: levels %08x, all garibs %08x, hub target %u, "
                                "hub level %u, worlds done %02x"
                              : "g64coopdx: player %d took exit type %d: level %d to level %d (world %d), joining at "
                                "frame %u; "
                "progress: levels %08x, all garibs %08x, hub target %u, hub level %u, worlds done %02x",
                player + 1, exit_type, from_level, level, world, join, g->levels, g->all_garibs, g->hub_target,
                g->hub_level, g->worlds_done);
    single_write_back(g);
}

/* A test: G64_TEST_HASH=N prints the hash of the local game's state at its confirmed frame N, in the first game of
   each online game (tests/rom/menu.py). */
static long testHashAt = -2;
static int testHashDone;

static void on_local_final(void *user, int instance, uint32_t frame, const void *state) {
    kept_state *k = &kept[(frame / CHECK_EVERY) % CHECK_KEEP];
    const rb_game_ops *ops = rb_engine_ops(engine);
    (void)user;
    if (testHashAt == -2)
        testHashAt = getenv("G64_TEST_HASH") ? atol(getenv("G64_TEST_HASH")) : -1;
    if (testHashAt >= 0 && !testHashDone && frame == (uint32_t)testHashAt) {
        testHashDone = 1;
        printf("g64coopdx: test hash: %s frame %u: %016llx\n", ihost ? "host" : "join", frame,
               (unsigned long long)ops->hash_state(state));
        fflush(stdout);
    }
    if (!ihost)
        return;
    if (frame % CHECK_EVERY != 0 || reports >= CHECK_REPORTS || !k->used || k->instance != instance ||
        k->frame != frame || !ramCopy)
        return;
    k->used = 0;
    if (ops->hash_state(k->state) == ops->hash_state(state))
        return;
    reports++;
    report_difference(k->state, state, instance, frame);
}

/* The local player's input delay (netplay_set_input_delay). */
#define INPUT_DELAY 1
static int inputDelay = INPUT_DELAY;

void netplay_set_input_delay(int frames) { inputDelay = frames < 0 ? 0 : frames > 8 ? 8 : frames; }
int netplay_input_delay(void) { return inputDelay; }
int netplay_host_normal_ball(void) { return (hostFlags & G64_FLAG_NORMAL_BALL) != 0; }
int netplay_host_any_ball(void) { return (hostFlags & G64_FLAG_ANY_BALL) != 0; }

/* The sound (sound.h, soundout.h): the reader of the local game's sound table, and the game it last read. */
static g64_sound *sound;
static int soundInstance = -1, soundMoved;
static int soundVolumes[3] = {-1, -1, -1};

void netplay_set_volumes(int master, int music, int effects) {
    if (master == soundVolumes[0] && music == soundVolumes[1] && effects == soundVolumes[2])
        return;
    soundVolumes[0] = master;
    soundVolumes[1] = music;
    soundVolumes[2] = effects;
    soundout_volumes(master, music, effects);
}

/* Solo's sound. Solo's game runs in this program, without the engine's instances: it is the local game, and its
   player is player 0. The start screen set the volumes behind netplay_set_volumes's back. */
void netplay_solo_sound_begin(void) {
    soundtable_enable(1);
    soundVolumes[0] = soundVolumes[1] = soundVolumes[2] = -1;
    if (!sound && soundout_open(port_rom, port_rom_size) == 0)
        sound = g64_sound_new(soundout_backend());
}

void netplay_solo_sound_frame(int master, int music, int effects) {
    if (!sound || active)
        return;
    netplay_set_volumes(master, music, effects);
    g64_sound_update(sound, 0);
    soundout_tick();
}

int netplay_begin(Engine *e, char *err, size_t errSize) {
    uint32_t deadline = (uint32_t)g64_session_deadline(session);
    engine = e;
    read_test_exits();
    boot = malloc(engine_state_size(e));
    viewState = malloc(engine_state_size(e));
    if (!boot || !viewState) {
        snprintf(err, errSize, "out of memory");
        return -1;
    }
    /* The engine holds the state right after power-on (platform.c calls port_game_boot when online). Power-on sets the
       game's variables, so every player's colors go in after it, and the saved state holds them. */
    netplay_apply_colors();
    /* The game records its sound in its sound table from the start: every game built from this state does. */
    soundtable_enable(1);
    engine_save(e, boot);
    if (soundout_open(port_rom, port_rom_size) == 0)
        sound = g64_sound_new(soundout_backend());
    /* The host's rule for the ball, before any game is built. */
    g64_instances_any_ball(netplay_any_ball());
    g64_instances_one_world(!netplay_any_world());
    /* The pack's level file, script and models go after the ROM's bytes in a buffer of this program's own, and the
       game reads its ROM from there: the level's loader then finds the file as it finds the ROM's. The host has
       checked that every player has the same pack. */
    g64_instances_pack(-1, 0, 0);
    g64_instances_pack_script(0, 0);
    g64_instances_pack_models(0, 0, 0, 0);
    g64_instances_canvas(netplay_canvas() || canvas_song(), g64_session_seed(session));
    if (canvas_song())
        plog_printf("g64coopdx: a save of the canvas: the canvas's song, song seed %08x",
                    (unsigned)g64_session_seed(session));
    /* Singleplayer's LEVEL SELECT and CHEATS start with the save file's progress. */
    g64_instances_start_progress(singleSlot >= 0 ? &singleProgress : NULL);
    if (netplay_canvas()) {
        /* The level editor's canvas: level 38 without its boss, from this machine's own ROM. It takes level 38's
           place as a pack's level does. No machine sends it: every machine makes the same from the same ROM. */
        uint8_t *lev = NULL;
        size_t levSize = 0;
        const char *why = g64_canvas_level(baseRom, baseRomSize, &lev, &levSize);
        char perr[200];
        g64_pack_free(&pack);
        packTaken = 1;
        if (why || g64_pack_make(G64_CANVAS_NAME, G64_CANVAS_LEVEL, lev, levSize, NULL, 0, NULL, 0, &gameBanks, &pack,
                                 perr, sizeof perr) != 0) {
            snprintf(err, errSize, "the canvas couldn't be made: %s", why ? why : perr);
            free(lev);
            return -1;
        }
        free(lev);
        plog_printf("g64coopdx: the canvas: level %d without its boss, %u bytes, song seed %08x", G64_CANVAS_LEVEL,
                    (unsigned)pack.levSize, (unsigned)g64_session_seed(session));
    }
    if (pack.manifest && (!baseRom || baseRomSize >= 0x0F000000u)) {
        /* The other machines play the pack: this one must not start without it. */
        snprintf(err, errSize, "the ROM is too large to play a level pack with");
        return -1;
    }
    if (pack.lev && check_pack_ids_and_models(err, errSize) != 0)
        return -1;
    if (pack.manifest) {
        g64_pack_layout l;
        g64_pack_layout_of(&pack, baseRomSize, &l);
        free(packRom);
        packRom = malloc(l.size);
        if (!packRom) {
            snprintf(err, errSize, "out of memory");
            return -1;
        }
        memcpy(packRom, baseRom, baseRomSize);
        g64_pack_layout_fill(&pack, &l, packRom);
        if (l.texSize) {
            /* The game loads the pack's own banks in the pack's level (weemitt's g64packbanks.c). */
            g64_instances_pack_models((unsigned)l.texAt, (unsigned)l.texSize, (unsigned)l.objAt, (unsigned)l.objSize);
            plog_printf("g64coopdx: the level pack has models: a texture bank of %u bytes and an object bank of %u "
                        "bytes",
                        (unsigned)l.texSize, (unsigned)l.objSize);
        }
        if (pack.models && (pack.modelsInfo.numTex || pack.modelsInfo.numObj)) {
            /* The retail banks it names: each machine loads them from its own ROM, which the hello showed is the
               host's. */
            g64_instances_pack_retail(pack.modelsInfo.flags & 1, pack.modelsInfo.tex, pack.modelsInfo.numTex,
                                      pack.modelsInfo.obj, pack.modelsInfo.numObj);
            plog_printf("g64coopdx: the level pack names %u retail texture banks and %u retail object banks",
                        (unsigned)pack.modelsInfo.numTex, (unsigned)pack.modelsInfo.numObj);
        }
        engine_set_rom(e, packRom, (unsigned long)l.size);
        /* A pack of a script alone takes no level's place: its script plays in the game's own levels. */
        if (pack.lev)
            g64_instances_pack(pack.level, (unsigned)baseRomSize, (unsigned)pack.levSize);
        /* The pack's script, after the level file. Every game runs it from its start. */
        if (pack.script) {
            g64_instances_pack_script((unsigned)l.scriptAt, (unsigned)pack.scriptSize);
            plog_printf("g64coopdx: the level pack has a script of %u bytes", (unsigned)pack.scriptSize);
        }
        if (pack.lev)
            plog_printf("g64coopdx: level pack \"%s\" takes the place of level %d", pack.name, pack.level);
        else
            plog_printf("g64coopdx: level pack \"%s\" is a script for the game's own levels", pack.name);
    }
    {
        /* The first game has the players who were in at the start, with their colors. A player who comes later
           has no game at first: the host's move brings it. */
        uint32_t colors[16][2];
        unsigned members = g64_session_start_members(session);
        int p;
        memset(colors, 0, sizeof colors);
        for (p = 0; p < players && p < 16; p++)
            g64_session_start_colors(session, p, &colors[p][0], &colors[p][1]);
        if (me == 0) {
            ihost = g64_ihost_new_with(e, boot, players, members, colors, clevel, deadline, host_send, NULL);
            if (!ihost) {
                snprintf(err, errSize, "can't start the host's instances");
                return -1;
            }
            /* Only the level editor's game has edit mode. The host enforces it for every player. */
            g64_ihost_set_edit(ihost, netplay_editor());
            /* Singleplayer's LEVEL SELECT has no cheats: the host refuses them, its own too. */
            g64_ihost_set_cheats(ihost, netplay_cheats_offered());
            for (p = 0; p < players && p < G64_SESSION_MAX_PLAYERS; p++) {
                seenEpoch[p] = g64_session_epoch(session, p);
                inNoted[p] = (int)((members >> p) & 1);
                dropped[p] = 0;
            }
        }
        /* Who is in now: a player who comes later isn't told of everyone who came before. */
        seenPresent = 0;
        for (p = 0; p < players; p++)
            seenPresent |= (unsigned)g64_session_present(session, p) << p;
        iclient = g64_iclient_new_with(e, boot, players, members, colors, me, clevel, WINDOW, deadline, client_send,
                                       NULL);
        if (iclient)
            g64_iclient_on_forge_ack(iclient, forge_ack, NULL);
        forge_reset();
        forgeInstance = -1;
        /* The level editor starts in edit mode. The enter waits until the game lets the player edit. */
        forge_start_editing(netplay_editor());
    }
    {
        /* A test: G64_TEST_NO_START=1 makes the program's first game fail to start here, after the host's instances
           are made (tests/rom/menu.py). */
        static int failedOnce;
        if (iclient && !failedOnce && getenv("G64_TEST_NO_START")) {
            failedOnce = 1;
            g64_iclient_free(iclient);
            iclient = NULL;
        }
    }
    if (!iclient) {
        snprintf(err, errSize, "can't start the game");
        return -1;
    }
    /* The level editor alone has no input delay: nobody else's input can come late. */
    g64_iclient_set_input_delay(iclient, localOnly ? 0 : inputDelay);
    if (ihost) {
        int i;
        ramCopy = malloc(RAM_BYTES);
        for (i = 0; i < CHECK_KEEP && ramCopy; i++)
            kept[i].state = malloc(engine_state_size(e));
        g64_ihost_on_final(ihost, on_reference_final, NULL);
        g64_ihost_on_move(ihost, on_move, NULL);
    }
    g64_iclient_on_final(iclient, on_local_final, NULL);
    testHashDone = 0;
    plog_printf("g64coopdx: build %s", netplay_build());
    {
        static const char *const singleNames[] = {"", ", singleplayer: level select", ", singleplayer: cheats",
                                                  ", singleplayer: level pack"};
        char single[64] = "";
        if (singleMode > 0 && singleMode <= NETPLAY_SINGLE_PACK)
            snprintf(single, sizeof single, "%s%s", singleNames[singleMode], singleSlot >= 0 ? ", save file " : "");
        if (singleSlot >= 0)
            snprintf(single + strlen(single), sizeof single - strlen(single), "%d", singleSlot + 1);
        plog_printf("g64coopdx: player %d of %d, level %d, deadline %u, input delay %d%s%s", me + 1, players, clevel,
                    deadline, localOnly ? 0 : inputDelay, netplay_editor() ? ", level editor" : "", single);
    }
    {
        int p;
        for (p = 0; p < players && p < 16; p++)
            plog_printf("g64coopdx: player %d's colors: glove %07x, ball %07x", p + 1, g64PlayerColor[p][0],
                        g64PlayerColor[p][1]);
    }
    return 0;
}

/* Counts the online games that netplay_end has ended. */
static int levelGeneration;

/* Smoothing of the other gloves. A correction after a wrong prediction moves another glove at once. The drawn glove
 * keeps the old place, and the gap closes over a few frames: offset is the gap still to close, per player. Only the
 * drawn picture changes, never the game. */
#define SMOOTH_KEEP 0.7f    /* the part of the gap that remains after each game frame */
#define SMOOTH_LIMIT 400.0f /* a larger jump is a real move (a respawn): it isn't smoothed */
static float before[G64_SESSION_MAX_PLAYERS][3], offset[G64_SESSION_MAX_PLAYERS][3];
static int haveBefore[G64_SESSION_MAX_PLAYERS];
static float corrected; /* the distance corrections moved other gloves since the last status line */
static rb_engine_game *smoothGame;

/* Where each other player's glove is in the local game's newest frame. */
static void read_positions(rb_engine_game *game, float pos[][3], int *have) {
    int p;
    rb_engine_game_enter(game);
    for (p = 0; p < players && p < G64_SESSION_MAX_PLAYERS; p++)
        have[p] = p != me && G64PlayerPosition(p, &pos[p][0], &pos[p][1], &pos[p][2]);
}

/* After the messages: the newest frame again. A glove that moved since before was moved by a correction. */
static void measure_corrections(void) {
    rb_engine_game *game = g64_iclient_game(iclient);
    float after[G64_SESSION_MAX_PLAYERS][3];
    int have[G64_SESSION_MAX_PLAYERS], p, k;
    if (!game || game != smoothGame) {
        memset(offset, 0, sizeof offset);
        memset(haveBefore, 0, sizeof haveBefore);
        smoothGame = game;
        return;
    }
    read_positions(game, after, have);
    for (p = 0; p < players && p < G64_SESSION_MAX_PLAYERS; p++) {
        float d[3], len2 = 0;
        if (!have[p] || !haveBefore[p]) {
            memset(offset[p], 0, sizeof offset[p]);
            continue;
        }
        for (k = 0; k < 3; k++) {
            d[k] = before[p][k] - after[p][k];
            len2 += d[k] * d[k];
        }
        if (len2 > SMOOTH_LIMIT * SMOOTH_LIMIT) {
            memset(offset[p], 0, sizeof offset[p]);
            continue;
        }
        for (k = 0; k < 3; k++)
            offset[p][k] += d[k];
        corrected += sqrtf(len2);
    }
}

/* Puts the game back from the local player's view (netplay_frame) to the state the local game left. */
static void restore_view(void) {
    if (viewPending) {
        engine_load(engine, viewState);
        viewPending = 0;
    }
}

/* Each player's own pause menu. It doesn't stop the game: while it's open the player's glove gets no input. A
 * choice that acts in the game goes in the player's input (weemitt's G64_ACTION_BUTTON, g64players.h) for a few frames.
 * The host confirms it even if one input is lost. Doing it twice does nothing more. */
#define ACTION_BUTTON 0x0080
/* A player who came into a running level runs a little behind the host's clock, and on a slow connection their
   first inputs after a pause may come too late for the host: the choice is held for 8 frames. */
#define ACTION_FRAMES 8
enum { PAUSE_RESUME, PAUSE_CHECKPOINT, PAUSE_HUB, PAUSE_INVITE, PAUSE_LEAVE, PAUSE_KINDS };
/* The level editor's menu has Invite before Leave. Once the room is open, the row shows its code. */
static int pause_count(void) {
    return netplay_editor() && chost && (inviteState > 0 || netplay_can_invite()) ? PAUSE_KINDS : PAUSE_KINDS - 1;
}
static int pause_kind(int i) { return pause_count() == PAUSE_KINDS || i < PAUSE_INVITE ? i : i + 1; }
static const char *pause_label(int i) {
    static char room[24];
    switch (pause_kind(i)) {
    case PAUSE_RESUME: return "Resume";
    case PAUSE_CHECKPOINT: return "Back to checkpoint";
    case PAUSE_HUB: return "Back to the hub";
    case PAUSE_INVITE:
        if (inviteState == 2) {
            snprintf(room, sizeof room, "Room %s", croom);
            return room;
        }
        return "Invite";
    case PAUSE_LEAVE: return netplay_editor() || singleMode ? "Leave" : "Leave the online game";
    default: return "";
    }
}
#define PAUSE_ITEMS pause_count()
static int pauseOpen, pauseSelection, pauseQuit, actionFrames, action;
/* Leave asks once more: the menu then holds Yes and No (leaveAsk), with No chosen at first. */
enum { LEAVE_YES, LEAVE_NO, LEAVE_ITEMS };
static const char *const leaveItems[LEAVE_ITEMS] = {"Yes", "No"};
static int leaveAsk, leaveSelection;

const char *netplay_leave_question(void) {
    return "Leave?";
}
/* The game the choice was made in: it isn't repeated in the next one. */
static int actionInstance;
static uint16_t lastButtons;
/* The buttons held when the menu opened or closed. The game gets none of them until each is released: the press that
   closes the menu must not also jump or grab. */
static uint16_t heldBack;
static int8_t lastStickY;

void netplay_pause_toggle(void) {
    pauseOpen = !pauseOpen;
    /* A test: G64_TEST_MENU_LOG=1 says in the log when the pause menu opens and closes (tests/rom/startscreen.py). */
    if (getenv("G64_TEST_MENU_LOG"))
        plog_printf("menu test: the pause menu is %s", pauseOpen ? "open" : "closed");
    pauseSelection = 0;
    leaveAsk = 0;
    heldBack = lastButtons;
}

int netplay_pause_open(void) { return pauseOpen; }
int netplay_pause_selection(void) { return pauseSelection; }
int netplay_pause_items(void) { return PAUSE_ITEMS; }
const char *netplay_pause_item(int i) { return i >= 0 && i < PAUSE_ITEMS ? pause_label(i) : ""; }
int netplay_quit_requested(void) { return pauseQuit; }

void netplay_pause_pick(int item) {
    if (item < 0 || item >= PAUSE_ITEMS)
        return;
    switch (pause_kind(item)) {
    case PAUSE_INVITE:
        netplay_invite();
        break;
    case PAUSE_CHECKPOINT:
        action = 1;
        actionFrames = ACTION_FRAMES;
        actionInstance = iclient ? g64_iclient_instance(iclient) : -1;
        break;
    case PAUSE_HUB:
        action = 2;
        actionFrames = ACTION_FRAMES;
        actionInstance = iclient ? g64_iclient_instance(iclient) : -1;
        break;
    case PAUSE_LEAVE:
        pauseQuit = 1;
        break;
    default:
        break;
    }
}

/* The menu, driven by the local controller: Start opens it; up and down choose; A picks; B or Start closes it. One
 * press moves one row: after a move, the next one waits until the d-pad's up and down and the stick are at rest. A
 * key that drives both, or a press that two frames see, then can't move two rows. */
static int moveHeld;
static void pause_menu(uint16_t buttons, int8_t stickY) {
    uint16_t pressed = (uint16_t)(buttons & ~lastButtons);
    int up = (pressed & 0x0800) || (stickY > 40 && lastStickY <= 40);
    int down = (pressed & 0x0400) || (stickY < -40 && lastStickY >= -40);
    int rest = !(buttons & 0x0C00) && stickY >= -40 && stickY <= 40;
    lastButtons = buttons;
    lastStickY = stickY;
    if (moveHeld && !rest)
        up = down = 0;
    moveHeld = (moveHeld || up || down) && !rest;
    if (!pauseOpen) {
        if (pressed & 0x1000)
            netplay_pause_toggle();
        return;
    }
    if (leaveAsk) {
        /* B or Start goes back to the menu, at Leave. */
        if (pressed & (0x1000 | 0x4000)) {
            leaveAsk = 0;
            return;
        }
        if (up || down)
            leaveSelection = (leaveSelection + 1) % LEAVE_ITEMS;
        if (pressed & 0x8000) {
            if (leaveSelection == LEAVE_YES)
                pauseQuit = 1;
            leaveAsk = 0;
        }
        return;
    }
    if (pressed & (0x1000 | 0x4000)) {
        netplay_pause_toggle();
        return;
    }
    if (up)
        pauseSelection = (pauseSelection + PAUSE_ITEMS - 1) % PAUSE_ITEMS;
    if (down)
        pauseSelection = (pauseSelection + 1) % PAUSE_ITEMS;
    if (!(pressed & 0x8000))
        return;
    if (pause_kind(pauseSelection) == PAUSE_LEAVE) {
        leaveAsk = 1;
        leaveSelection = LEAVE_NO;
        return;
    }
    netplay_pause_pick(pauseSelection);
    netplay_pause_toggle();
}

/* The tip that the local player reads (weemitt's g64players.c, "Tips"): the page's lines, copied from the local
 * game's memory while the engine holds it. The game holds the reader's glove and takes their A; the window only
 * draws the box. The text never leaves this machine. */
#define TIP_LINES 8
#define TIP_CHARS 96
int G64TipPage(int player, const char **lines, int max, int *more);
static char tipText[TIP_LINES][TIP_CHARS];
static int tipLines, tipMore;

/* The game's font has signs for the controller's buttons above the ASCII range (the tips name them): the window's
   font has none, so the box names the button in words. Any other sign becomes a space. */
static const char *tip_sign(unsigned char c) {
    switch (c) {
    case 0xA3: return "A";
    case 0xA4: return "B";
    case 0xA5: return "Z";
    case 0xA6: return "THE STICK";
    case 0xA9: return "R";
    case 0xAA: return "C-LEFT";
    case 0xAB: return "C-RIGHT";
    default: return " ";
    }
}

static void read_tip(void) {
    const char *lines[TIP_LINES];
    int i, k, n;
    tipMore = 0;
    tipLines = G64TipPage(me, lines, TIP_LINES, &tipMore);
    for (i = 0; i < tipLines; i++) {
        n = 0;
        for (k = 0; lines[i] && lines[i][k]; k++) {
            unsigned char c = (unsigned char)lines[i][k];
            const char *word = tip_sign(c);
            if (c >= 0x20 && c < 0x7F) {
                if (n < TIP_CHARS - 1)
                    tipText[i][n++] = (char)c;
                continue;
            }
            while (*word && n < TIP_CHARS - 1)
                tipText[i][n++] = *word++;
        }
        tipText[i][n] = 0;
    }
}

int netplay_tip_lines(void) { return tipLines; }

/* Whether this player's glove holds the ball in the frame drawn last: the mouse's clicks take A or B by it (weemitt's
   src/port/mouselook.c). It's read from the game the player is in, and only chooses which button the player's own
   input holds. */
static int holdsBall;
int netplay_holds_ball(void) { return holdsBall; }
/* This player's camera zoom in the frame drawn last: its step, the steps from the nearest to the farthest, and
   whether C-down steps it now. The mouse's wheel presses C-down by it (weemitt's src/port/mouselook.c). */
static int zoomStep = 1, zoomOrder[3] = {0, 1, 2}, zoomUsable;
int netplay_camera_zoom(int *step, int order[3]) {
    *step = zoomStep;
    memcpy(order, zoomOrder, sizeof zoomOrder);
    return zoomUsable;
}
const char *netplay_tip_line(int i) { return i >= 0 && i < tipLines ? tipText[i] : ""; }
int netplay_tip_more(void) { return tipMore; }

/* The game has ended for this player: the reason goes to the log and into the picture. */
static void fail_game(const char *why) {
    failed = 1;
    tipLines = 0;
    pauseOpen = 0;
    snprintf(status, sizeof status, "g64coopdx: %s", why);
    plog_printf("%s", status);
}

/* After a failure: the last frame of the local game, drawn again with the reason over it. Returns the count of
 * tasks, or -1 when there's no game to draw. */
static int draw_failed(void *tasks, int max) {
    rb_engine_game *game = g64_iclient_game(iclient);
    if (!game)
        return -1;
    rb_engine_game_enter(game);
    engine_save(engine, viewState);
    viewPending = 1;
    G64LineView(netplay_failure(), 50);
    G64SwapPlayer(me);
    return port_game_draw_view(tasks, max);
}

/* The name tags' places (netplay_tag). */
static float tagPos[G64_SESSION_MAX_PLAYERS][3];
static int tagHave[G64_SESSION_MAX_PLAYERS];

int netplay_tag(int p, float *x, float *y, float *z) {
    if (p < 0 || p >= G64_SESSION_MAX_PLAYERS || !tagHave[p] || failed)
        return 0;
    *x = tagPos[p][0];
    *y = tagPos[p][1];
    *z = tagPos[p][2];
    return 1;
}

/* ---- The Forge's edit mode. The player's machine keeps the mode it wants, the edit camera, the picked object and
 * where the player has dragged it. The game's state holds the truth: whether the player is parked, and where each
 * object is. Edits go to the host through forgeOut; the picture shows the picked object at the dragged place at
 * once, on the view's copy of the state. */
#include "editcam.h"
#include "forge.h"
#include "forgegame.h"
#include "forgelev.h"

void G64SetViewCameraAt(const float pos[3], const float target[3]);
void G64ForgeViewFog(void);
/* weemitt's gfx.h: the latest drawn picture's camera, and a point's place in the window. */
typedef struct {
    int valid;
    float vp[16];
    float vpScale[2], vpTrans[2];
    float frameX, frameY, frameW, frameH;
} GfxSceneView;
int gfx_scene_view(GfxSceneView *v);
int gfx_scene_project(const GfxSceneView *v, float x, float y, float z, float *sx, float *sy, float *depth);

#define FORGE_OBJECTS 2048
/* Frames between two moves of a drag. */
#define FORGE_DRAG_EVERY 3
/* The farthest an object can be picked from, and the farthest that gets a mark. */
#define FORGE_PICK_FAR 4000.0f
#define FORGE_MARK_FAR 3000.0f
static const int forgeSnaps[4] = {0, 15, 45, 90};

static g64_forge_client forgeOut;
static g64_editcam forgeCam;
static netplay_forge_controls forgeIn;
static netplay_forge_view forgeView;
static G64ForgeObject forgeObjects[FORGE_OBJECTS];
static int forgeCount;
static int forgeWant;          /* the mode this player wants: 1 editing */
static int forgeLogParked;     /* the log said the game parked this player */
static int forgeWaitEnter;     /* the player wants to edit, and the game doesn't let them yet: the enter waits */
static int forgeParked;        /* the game has this player parked, in the view drawn last */
static int forgeGrace;         /* frames in which the wanted mode may differ from the game's */
static int forgeInstance = -1; /* the instance all of this belongs to */
static int forgeCamSet;        /* the edit camera has a place */
/* The Forge's back sides: this machine's choice (on at first), and whether the view drawn last was the edit view.
   They change only the picture (gfx_set_back_faces). */
static int forgeBackSides = 1;
static int forgeEditDrawn;
static float forgeGameEye[3], forgeGameLook[3]; /* the game's camera while the player played */
static int forgePicked;        /* an object is picked: forgeRef */
static uint16_t forgeRef;
static float forgePlace[3], forgeTurn[3]; /* where the player has put the picked object: its anchor, and qy, qw, yaw */
static float forgeFrom[3], forgeTurnFrom[3]; /* where it was when the drag began */
static int forgeDragging, forgeTurning, forgeDragFrames;
static int forgeSettle;        /* frames since the last edit: the place then follows the game again */
static int forgeUndoKept;      /* 1 an undo, 2 a redo: the game did nothing, and its step is still in the history */
static uint8_t forgeSnap[2][4096]; /* each platform's and enemy's snap: an index into forgeSnaps */
static uint32_t forgeRefusedAt;
static uint16_t forgeRefusedRef; /* the object of the refused undo or redo */
static uint32_t forgeMissAt;     /* when a pick last found nothing */
static float forgeMissX, forgeMissY;
static int forgeTurnHeld;        /* game frames a smooth turn has been held */
static int forgeAimed = -1;    /* the object under the aim, an index into forgeObjects, or -1 */
/* The palette: what the level's banks hold, by kind, and the chosen row of each kind. */
static int forgePalette, forgePalKind, forgePalRow[4];
static G64ForgeChoice forgeChoices[NETPLAY_FORGE_CHOICES];
static netplay_forge_choice forgeChoiceRows[NETPLAY_FORGE_CHOICES];
static int forgeChoiceCount;
static int forgeAdding;          /* an add is on its way: its object is picked when the host answers */
static int forgeCopyTurn;        /* that add is a copy: the new object takes forgeCopy's turn */
static float forgeCopy[3];
static int forgePickNew = -1;    /* the ref of an added object to pick once the game lists it, or -1 */
static uint32_t forgeEditRefusedAt; /* when an add, a delete or a lock was last refused */
static int forgeEditRefusedButton;  /* the button it belongs to (NETPLAY_FORGE_AT_ADD and the others) */
static int forgeAddIsCopy;          /* the add on its way is a copy */
static int forgeSaveExists;         /* a saved pack has the save's name */
static uint32_t forgeSaveLooked;    /* when that was last looked up */
static char forgeSaveName[33];
static uint32_t forgeSavedAt;
static int forgeSaveOk;
/* Room for every object that has a ref: three kinds of G64_FORGE_SLOTS, and the enemies. */
static G64ForgeObject forgeAll[G64_FORGE_SLOTS * 3 + 64];

/* A red cross beside a button for two seconds. */
static void forge_refuse(int button) {
    forgeEditRefusedAt = now_ms() ? now_ms() : 1;
    forgeEditRefusedButton = button;
}

static void forge_ack(void *user, const g64_forge_ack *a) {
    (void)user;
    g64_forge_client_ack(&forgeOut, a);
}

static void forge_reset(void) {
    g64_forge_client_reset(&forgeOut);
    memset(&forgeIn, 0, sizeof forgeIn);
    memset(&forgeView, 0, sizeof forgeView);
    memset(forgeSnap, 0, sizeof forgeSnap);
    forgeWant = forgeParked = forgeGrace = forgeCamSet = forgePicked = forgeDragging = forgeTurning = 0;
    forgeEditDrawn = 0;
    forgeWaitEnter = forgeLogParked = 0;
    forgeAimed = -1;
    forgeCount = 0;
    forgeCam.speed = 2;
    forgePalette = forgeAdding = forgeCopyTurn = forgeAddIsCopy = 0;
    forgePickNew = -1;
    forgeSaveName[0] = 0;
    forgeSaveLooked = 0;
}

/* The level editor's start: edit mode is asked for as soon as the player is in the level's instance, and begins
   when the game lets the player edit. */
static int forgeAutoEnter;
static void forge_start_editing(int on) { forgeAutoEnter = on; }

int netplay_forge_active(void) { return active && !failed && forgeWant && !forgeWaitEnter; }
int netplay_forge_waiting(void) { return active && !failed && forgeWant && forgeWaitEnter; }
const netplay_forge_view *netplay_forge_panel(void) { return &forgeView; }

void netplay_forge_set_back_sides(int on) { forgeBackSides = on != 0; }
int netplay_forge_back_sides(void) { return forgeBackSides; }
int netplay_forge_back_faces(void) { return forgeBackSides && forgeEditDrawn && !netplay_failed(); }

void netplay_forge_input(const netplay_forge_controls *in) {
    unsigned pressed = forgeIn.pressed | in->pressed;
    int mx = forgeIn.mouseX + in->mouseX, my = forgeIn.mouseY + in->mouseY;
    int dx = forgeIn.dragX + in->dragX, dy = forgeIn.dragY + in->dragY;
    float zoom = in->zoom;
    /* Wheel steps add up; a held zoom is a level. */
    if (forgeIn.zoom > 1.0f || forgeIn.zoom < -1.0f)
        zoom += forgeIn.zoom;
    forgeIn = *in;
    forgeIn.pressed = pressed;
    forgeIn.mouseX = mx;
    forgeIn.mouseY = my;
    forgeIn.dragX = dx;
    forgeIn.dragY = dy;
    forgeIn.zoom = zoom;
}

static float forge_clamp(float v) {
    return v < -G64_FORGE_COORD ? -G64_FORGE_COORD : v > G64_FORGE_COORD ? G64_FORGE_COORD : v;
}

void netplay_forge_toggle(void) {
    if (!active || failed || !iclient || g64_iclient_moving(iclient) || pauseOpen || !netplay_editor())
        return;
    if (forgeWant && forgeWaitEnter) {
        /* A second press while the enter waits takes the wish back. */
        forgeWant = forgeWaitEnter = 0;
        plog_printf("g64coopdx: forge: edit off before it began");
        return;
    }
    if (!forgeWant) {
        /* The enter goes out once the game would park the player (forge_view). */
        forgeWant = forgeWaitEnter = 1;
        plog_printf("g64coopdx: forge: edit on");
        return;
    } else {
        float eye[3], look[3];
        int k;
        g64_editcam_view(&forgeCam, eye, look);
        for (k = 0; k < 3; k++)
            eye[k] = forge_clamp(eye[k]);
        if (!g64_forge_client_leave(&forgeOut, eye))
            return;
        forgeOut.leaveResult = -1;
        forgeWant = 0;
        forgePicked = forgeDragging = forgeTurning = 0;
        plog_printf("g64coopdx: forge: edit off at %.0f %.0f %.0f", (double)eye[0], (double)eye[1], (double)eye[2]);
    }
    forgeGrace = 40;
}

/* The picked object in the list of the view drawn last, or NULL when it is gone. */
static const G64ForgeObject *forge_picked(void) {
    int i;
    if (!forgePicked)
        return NULL;
    for (i = 0; i < forgeCount; i++)
        if (forgeObjects[i].ref == forgeRef)
            return &forgeObjects[i];
    return NULL;
}

/* An object's turn as an edit carries it: a platform's quaternion (qy, qw) with yaw 0, an enemy's yaw. */
static void forge_turn_of(const G64ForgeObject *o, float out[3]) {
    if (o->kind == G64_FORGE_ENEMY) {
        out[0] = 0.0f;
        out[1] = 1.0f;
        out[2] = fmodf(o->yaw, 6.2831853f);
    } else {
        out[0] = o->qy;
        out[1] = o->qw;
        out[2] = 0.0f;
    }
}

static float forge_degrees(const float turn[3], int kind) {
    float d = (kind == G64_FORGE_ENEMY ? turn[2] : 2.0f * atan2f(turn[0], turn[1])) * 57.29578f;
    d = fmodf(d, 360.0f);
    if (d < 0)
        d += 360.0f;
    /* -0 and a hair under a full turn read as 0. */
    return d >= 359.995f || d < 0.005f ? 0.0f : d;
}

static void forge_turn_to(int kind, float degrees, float out[3]) {
    float r;
    degrees = fmodf(degrees, 360.0f);
    if (degrees < 0)
        degrees += 360.0f;
    r = degrees * 0.0174532925f;
    if (kind == G64_FORGE_ENEMY) {
        out[0] = 0.0f;
        out[1] = 1.0f;
        out[2] = r;
    } else {
        out[0] = sinf(r * 0.5f);
        out[1] = cosf(r * 0.5f);
        out[2] = 0.0f;
    }
}

static void forge_take(const G64ForgeObject *o);
static void forge_new_place(const G64ForgeObject *o, int kind, float at[3]);

static uint8_t *forge_snap_of(uint16_t ref) {
    static uint8_t none;
    none = 0;
    return (ref >> 12) < 2 ? &forgeSnap[ref >> 12][ref & 0xFFF] : &none;
}

static void forge_send_move(int last) {
    if (g64_forge_client_edit(&forgeOut, G64_FORGE_MOVE, forgeRef, forgeFrom, forgePlace) && last)
        plog_printf("g64coopdx: forge: moved %04x to %.1f %.1f %.1f", forgeRef, (double)forgePlace[0],
                    (double)forgePlace[1], (double)forgePlace[2]);
    if (last)
        g64_forge_client_close(&forgeOut);
    forgeSettle = 0;
}

static void forge_send_turn(int kind) {
    if (g64_forge_client_edit(&forgeOut, G64_FORGE_TURN, forgeRef, forgeTurnFrom, forgeTurn))
        plog_printf("g64coopdx: forge: turned %04x to %.1f", forgeRef, (double)forge_degrees(forgeTurn, kind));
    forgeSettle = 0;
}

static void forge_drop(void) {
    if (forgeDragging)
        forge_send_move(1);
    g64_forge_client_close(&forgeOut);
    forgePicked = forgeDragging = forgeTurning = 0;
    g64_editcam_drop(&forgeCam);
}

/* Picks an object: the camera orbits it from now on. */
static void forge_take(const G64ForgeObject *o) {
    forgePicked = 1;
    forgeRef = o->ref;
    memcpy(forgePlace, o->anchor, sizeof forgePlace);
    forge_turn_of(o, forgeTurn);
    forgeSettle = 0;
    g64_editcam_pick(&forgeCam, o->draw);
    {
        /* The orbit comes near enough to see the object, and stays outside it. */
        float r = o->radius > 5.0f ? o->radius : 5.0f;
        float want = r * 3.0f + 150.0f, least = r * 1.5f + 40.0f;
        /* Nearer than the model's own size the camera would stand inside it: the orbit backs out. */
        g64_editcam_approach(&forgeCam, forgeCam.dist < least ? least : forgeCam.dist < want ? forgeCam.dist : want,
                             r * 1.2f);
    }
    plog_printf("g64coopdx: forge: picked %04x %s", forgeRef, o->name);
}

/* Where an added object goes. With an object picked: beside it, to the camera's right. With nothing picked: where
   the middle of the view meets the ground, within 1,500 units, else 300 units ahead of the camera. The game's own
   look for a floor keeps it out of the ground and over the water (G64ForgeGround). */
static void forge_new_place(const G64ForgeObject *o, int kind, float at[3]) {
    float eye[3], look[3], d[3], from[3], to[3], len, lift = kind == G64_FORGE_PLATFORM ? 0.0f : 20.0f;
    int k;
    if (o) {
        float r = o->radius > 5.0f ? o->radius : 5.0f;
        g64_editcam_ground(&forgeCam, 1.0f, 0.0f, d);
        len = r * 2.0f + 30.0f;
        /* The way starts at the picked object's edge, a little above its place: the object's own faces are a
           floor too, and the new object must not come to stand on the picked one. */
        for (k = 0; k < 3; k++) {
            from[k] = forgePlace[k] + d[k] * r;
            to[k] = forge_clamp(forgePlace[k] + d[k] * len);
        }
        from[1] += 10.0f;
        G64ForgeGround(from, to, lift, at);
    } else {
        g64_editcam_view(&forgeCam, eye, look);
        for (k = 0; k < 3; k++)
            d[k] = look[k] - eye[k];
        len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (len < 0.001f)
            len = 1.0f;
        for (k = 0; k < 3; k++)
            to[k] = forge_clamp(eye[k] + d[k] / len * 1500.0f);
        if (!G64ForgeGround(eye, to, lift, at)) {
            for (k = 0; k < 3; k++)
                to[k] = forge_clamp(eye[k] + d[k] / len * 300.0f);
            /* A view down at nothing, such as a sea that is only drawn: the object stays near the camera's
               height, where the player sees it. */
            if (to[1] < eye[1] - 60.0f)
                to[1] = eye[1] - 60.0f;
            G64ForgeGround(eye, to, lift, at);
        }
    }
    for (k = 0; k < 3; k++)
        at[k] = forge_clamp(at[k]);
}

void netplay_forge_set_place(float x, float y, float z) {
    const G64ForgeObject *o = forge_picked();
    if (!netplay_forge_active() || !o || !(o->flags & G64_FORGE_MOVABLE) || (o->state & G64_FORGE_LOCKED) ||
        !(x == x) || !(y == y) || !(z == z))
        return;
    if (!forgeDragging)
        memcpy(forgeFrom, forgePlace, sizeof forgeFrom);
    forgePlace[0] = forge_clamp(x);
    forgePlace[1] = forge_clamp(y);
    forgePlace[2] = forge_clamp(z);
    forgeDragging = 0;
    g64_forge_client_close(&forgeOut);
    forge_send_move(1);
}

void netplay_forge_set_yaw(float degrees) {
    const G64ForgeObject *o = forge_picked();
    if (!netplay_forge_active() || !o || !(o->flags & G64_FORGE_TURNABLE) || (o->state & G64_FORGE_LOCKED) ||
        !(degrees > -100000.0f && degrees < 100000.0f))
        return;
    memcpy(forgeTurnFrom, forgeTurn, sizeof forgeTurnFrom);
    forge_turn_to(o->kind, degrees, forgeTurn);
    g64_forge_client_close(&forgeOut);
    forge_send_turn(o->kind);
    g64_forge_client_close(&forgeOut);
}

void netplay_forge_press(unsigned buttons) { forgeIn.pressed |= buttons; }

void netplay_forge_palette_choose(int kind, int row) {
    if (kind < 0 || kind > 3)
        return;
    forgePalKind = kind;
    if (row >= 0 && row < NETPLAY_FORGE_CHOICES)
        forgePalRow[kind] = row;
}

void netplay_forge_set_save_name(const char *name) {
    size_t n = name ? strlen(name) : 0, i;
    if (n < 1 || n > 32)
        return;
    for (i = 0; i < n; i++)
        if (name[i] < 0x20 || name[i] > 0x7E)
            return;
    memcpy(forgeSaveName, name, n + 1);
}

/* The names of the garibs' and the pick-ups' types, which the game has no text for. */
static const char *forge_type_name(int kind, int type) {
    static const char *const garibs[4] = {"Garib", "Bang", "Extra life", "Mad garib"};
    static const char *const pickups[15] = {"Stun",         "Death",        "Frog",        "Suction",       "Hercules",
                                            "Speed up",     "Rotor blades", "Bowling ball", "Power ball",   "Ball bearing",
                                            "Beach ball",   "Snowball",     "Crystal ball", "Boomerang ball", "Vanish ball"};
    if (kind == G64_FORGE_GARIB && type >= 0 && type < 4)
        return garibs[type];
    if (kind == G64_FORGE_PICKUP && type >= 0 && type < 15)
        return pickups[type];
    return "";
}

/* The folder of a saved pack with a name: packs/forge-NAME in the program's folder for settings. The folder's name
   starts with forge-, once. Returns 0 when there is no such folder. */
static int forge_save_dir(const char *name, char *dir, size_t dirSize) {
    char folder[40];
    g64_forge_folder_name(name, folder, sizeof folder);
    return packCache[0] && snprintf(dir, dirSize, "%s/packs/%s%s", packCache,
                                    strncmp(folder, "forge-", 6) == 0 ? "" : "forge-", folder) < (int)dirSize;
}

/* Saves the level as a pack, from the view's copy of the state: the level's own file with what the edits changed
   (forgelev.h). The pack's folder is one of those the start screen's PACK bar lists. A pack made from one of the
   ROM's levels plays on this machine and is never sent to another (g64_pack_may_send). */
static void forge_save(void) {
    /* The level that the game runs. A bonus level's game goes on to another level by itself. */
    int level = G64Level(), n, changes = 0, rule = 0;
    const uint8_t *lev = NULL;
    size_t levSize = 0, at = 0, outSize = 0;
    uint8_t *out = NULL;
    const char *why = NULL;
    char err[240], dir[1100];
    int own = pack.lev && pack.level == level;
    g64_pack made;
    memset(&made, 0, sizeof made);
    err[0] = 0;
    forgeSavedAt = now_ms() ? now_ms() : 1;
    forgeSaveOk = 0;
    if (own) {
        lev = pack.lev;
        levSize = pack.levSize;
    } else if (!baseRom || (why = g64_pack_level_from_rom(baseRom, baseRomSize, level, &at, &levSize)) != NULL) {
        why = why ? why : "there's no ROM";
    } else {
        lev = baseRom + at;
    }
    if (!why) {
        n = G64ForgeAll(forgeAll, (int)(sizeof forgeAll / sizeof forgeAll[0]));
        if (n >= (int)(sizeof forgeAll / sizeof forgeAll[0]))
            why = "the level has more objects than a save holds";
    }
    /* The parser stops a level file that takes too many of the game's memory blocks. */
    if (!why && !G64ForgeSaveFits())
        why = "the level is larger than the game loads";
    if (!why) {
        why = g64_forge_level_write(lev, levSize, forgeAll, n, G64ForgeTokens, &out, &outSize, &changes);
    }
    /* One of the ROM's levels without a change is no pack: a pack's level is never the ROM's own. */
    if (!why && !own && changes == 0)
        why = "nothing was changed";
    if (!why && !forgeSaveName[0])
        snprintf(forgeSaveName, sizeof forgeSaveName, "Forge %.20s",
                 netplay_canvas() ? G64_CANVAS_NAME : g64_level_name(level));
    /* The session's script and models go with the level: the level may use the pack's models. */
    if (!why && g64_pack_make(forgeSaveName, level, out, outSize, pack.script, pack.scriptSize, pack.models,
                              pack.modelsSize, &gameBanks, &made, err, sizeof err) != 0)
        why = err;
    if (!why && baseRom) {
        why = g64_pack_check_ids_rom(&made, baseRom, baseRomSize, &rule, &at);
    }
    if (!why) {
        if (!forge_save_dir(forgeSaveName, dir, sizeof dir))
            why = "there's no folder to keep the level pack in";
        else if (g64_pack_save(dir, &made, err, sizeof err) != 0)
            why = err;
    }
    if (!why && level == G64_CANVAS_LEVEL && (netplay_canvas() || canvas_song())) {
        /* A save of the canvas keeps the canvas's song: the folder gets canvas.txt. */
        char mark[sizeof dir + 16];
        FILE *f;
        snprintf(mark, sizeof mark, "%s/%s", dir, CANVAS_MARK);
        f = u8_fopen(mark, "wb");
        if (f) {
            fputs("The level editor's canvas: the song comes from the session's seed.\n", f);
            fclose(f);
        }
    }
    if (why) {
        plog_printf("g64coopdx: forge: not saved: %s", why);
    } else {
        forgeSaveOk = 1;
        forgeSaveLooked = 0;
        plog_printf("g64coopdx: forge: saved \"%s\" to %s (%d changes, %u bytes)", forgeSaveName, dir, changes,
                    (unsigned)outSize);
    }
    g64_pack_free(&made);
    free(out);
}

void netplay_forge_set_snap(int degrees) {
    int i;
    if (!forgePicked)
        return;
    for (i = 0; i < 4; i++)
        if (forgeSnaps[i] == degrees)
            *forge_snap_of(forgeRef) = (uint8_t)i;
}

static float forge_aspect(void) { return forgeIn.aspect > 0.1f && forgeIn.aspect < 10.0f ? forgeIn.aspect : 4.0f / 3.0f; }

/* A place's spot in the window (fractions) and an object's size there, in picture heights: how far the point at its
   radius to the camera's right lies from its middle. It is the same seen from any side. Returns 0 behind the camera. */
static int forge_on_screen(const GfxSceneView *view, const float at[3], float radius, const float right[3], float *sx,
                           float *sy, float *size) {
    float tx, ty, depth, dx, dy;
    if (!gfx_scene_project(view, at[0], at[1], at[2], sx, sy, &depth))
        return 0;
    *size = 0.0f;
    if (gfx_scene_project(view, at[0] + right[0] * radius, at[1] + right[1] * radius, at[2] + right[2] * radius, &tx,
                          &ty, &depth)) {
        dx = (tx - *sx) * forge_aspect();
        dy = ty - *sy;
        *size = sqrtf(dx * dx + dy * dy) / view->frameH;
    }
    return 1;
}

/* The object under the aim: the nearest to it in the picture, within its own size there. Something too small to
   see, or farther than FORGE_PICK_FAR, can't be picked. Returns its index, or -1. */
static int forge_aim(void) {
    GfxSceneView view;
    float ax = forgeIn.aimMouse ? forgeIn.aimX : 0.5f, ay = forgeIn.aimMouse ? forgeIn.aimY : 0.5f;
    float best = 0, eye[3], look[3], right[3];
    int i, found = -1;
    if (!gfx_scene_view(&view) || !view.valid || view.frameW <= 0 || view.frameH <= 0)
        return -1;
    if (!forgeIn.aimMouse) {
        ax = view.frameX + view.frameW * 0.5f;
        ay = view.frameY + view.frameH * 0.5f;
    }
    g64_editcam_view(&forgeCam, eye, look);
    g64_editcam_ground(&forgeCam, 1.0f, 0.0f, right);
    for (i = 0; i < forgeCount; i++) {
        const G64ForgeObject *o = &forgeObjects[i];
        float sx, sy, size, d, reach, dx, dy, dz, away;
        dx = o->draw[0] - eye[0], dy = o->draw[1] - eye[1], dz = o->draw[2] - eye[2];
        away = sqrtf(dx * dx + dy * dy + dz * dz);
        if (away > FORGE_PICK_FAR || !forge_on_screen(&view, o->draw, o->radius, right, &sx, &sy, &size))
            continue;
        if (size < 0.004f)
            continue;
        /* Distances in the picture count in picture heights. */
        dx = (sx - ax) * forge_aspect();
        dy = sy - ay;
        d = sqrtf(dx * dx + dy * dy) / view.frameH;
        reach = size < (away < 1500.0f ? 0.03f : 0.015f) ? (away < 1500.0f ? 0.03f : 0.015f) : size > 0.4f ? 0.4f : size;
        if (d > reach)
            continue;
        /* Small things in front of a large one win: the distance counts against the reach. */
        d = d / reach + away * 0.00002f;
        if (found < 0 || d < best) {
            found = i;
            best = d;
        }
    }
    return found;
}

/* Before the frame's input goes out: the edits to send, and what the mode does to the controller. Returns 1 while
   the player edits: their glove then gets no input. */
static int forge_before_step(void) {
    uint8_t m[G64_FORGE_MSG_MAX];
    size_t n;
    if (g64_iclient_moving(iclient) || !g64_iclient_game(iclient)) {
        if (forgeWant || forgeInstance != -1)
            forge_reset();
        forgeInstance = -1;
        return 0;
    }
    if (g64_iclient_instance(iclient) != forgeInstance) {
        forge_reset();
        forgeInstance = g64_iclient_instance(iclient);
        if (forgeAutoEnter) {
            forgeAutoEnter = 0;
            forgeWant = forgeWaitEnter = 1;
            plog_printf("g64coopdx: forge: edit on");
        }
    }
    n = g64_forge_client_tick(&forgeOut, (uint8_t)forgeInstance, m);
    /* A message that can't go out counts as refused: the edits behind it don't wait for it. */
    if (n && g64_iclient_forge_send(iclient, m, n) < 0)
        g64_forge_client_fail(&forgeOut);
    /* The game didn't park the player (a cameo began, a death): the enter waits until it can. The host's refusal
       ends the wish. */
    if (forgeOut.enterResult == G64_FORGE_NOTHING && forgeWant) {
        plog_printf("g64coopdx: forge: edit waits");
        forgeOut.enterResult = -1;
        forgeWaitEnter = 1;
    } else if (forgeOut.enterResult > G64_FORGE_DONE) {
        plog_printf("g64coopdx: forge: edit refused (%d)", forgeOut.enterResult);
        forgeOut.enterResult = -1;
        forgeWant = forgeWaitEnter = 0;
    }
    if (forgeOut.editResult >= 0) {
        static const char *const ops[5] = {"add", "delete", "restore", "lock", "unlock"};
        int op = forgeOut.editOp >= G64_FORGE_ADD && forgeOut.editOp <= G64_FORGE_UNLOCK ? forgeOut.editOp - G64_FORGE_ADD : 0;
        if (forgeOut.editResult != G64_FORGE_DONE) {
            forge_refuse(forgeOut.editOp == G64_FORGE_ADD      ? (forgeAddIsCopy ? NETPLAY_FORGE_AT_COPY : NETPLAY_FORGE_AT_ADD)
                         : forgeOut.editOp == G64_FORGE_DELETE ? NETPLAY_FORGE_AT_DELETE
                                                               : NETPLAY_FORGE_AT_LOCK);
            plog_printf("g64coopdx: forge: %s refused (%d)", ops[op], forgeOut.editResult);
        } else if (forgeOut.editOp == G64_FORGE_ADD) {
            plog_printf("g64coopdx: forge: added %04x", forgeOut.editRef);
            forgePickNew = forgeOut.editRef;
        } else {
            plog_printf("g64coopdx: forge: %s %04x done", ops[op], forgeOut.editRef);
        }
        if (forgeOut.editOp == G64_FORGE_ADD)
            forgeAdding = 0;
        forgeOut.editResult = -1;
        forgeSettle = 0;
    }
    if (forgeOut.undoResult >= 0) {
        if (forgeOut.undoResult != G64_FORGE_DONE) {
            forgeRefusedAt = now_ms() ? now_ms() : 1;
            /* The game did nothing. A lock is the one cause that passes: the step then stays in the history.
               Anything else (the object is gone) ends the step. forge_view reads the lock. */
            if (forgeOut.undoResult == G64_FORGE_NOTHING)
                forgeUndoKept = forgeOut.undoKind;
            plog_printf("g64coopdx: forge: undo refused (%d)", forgeOut.undoResult);
        } else {
            plog_printf("g64coopdx: forge: undone or done again");
        }
        forgeRefusedRef = forgeOut.undoRef;
        forgeOut.undoResult = -1;
        forgeSettle = 0;
    }
    return forgeWant && !forgeWaitEnter;
}

/* In the view's copy of the state, with this player in the game's variables, before the draw: the camera, the pick,
   the drag, and the panel's numbers. */
static void forge_view(void) {
    const G64ForgeObject *o;
    netplay_forge_controls in = forgeIn;
    float eye[3], look[3];
    int k, busy = g64_forge_client_busy(&forgeOut);
    forgeEditDrawn = 0;
    forgeIn.pressed = 0;
    forgeIn.mouseX = forgeIn.mouseY = 0;
    forgeIn.dragX = forgeIn.dragY = 0;
    forgeIn.zoom = forgeIn.zoom > 1.0f || forgeIn.zoom < -1.0f ? 0.0f : forgeIn.zoom;
    forgeParked = G64ForgeParked(me);
    /* A waiting enter goes out as soon as the game would park the player. */
    if (forgeWant && forgeWaitEnter && !busy && !forgeParked && G64ForgeCanPark(me) &&
        g64_forge_client_enter(&forgeOut)) {
        forgeOut.enterResult = -1;
        forgeWaitEnter = 0;
        forgeGrace = 40;
        busy = 1;
    }
    /* The wanted mode follows the game once the toggle's edit is answered. */
    if (forgeGrace > 0)
        forgeGrace--;
    else if (!busy && !forgeWaitEnter && forgeWant != forgeParked) {
        forgeWant = forgeParked;
    }
    if (forgeParked && !forgeLogParked) {
        plog_printf("g64coopdx: forge: parked");
    }
    forgeLogParked = forgeParked;
    memset(&forgeView, 0, sizeof forgeView);
    forgeView.waiting = forgeWant && forgeWaitEnter;
    if (!forgeWant || forgeWaitEnter) {
        /* The edit camera starts where the game's camera was while the player played. */
        if (!forgeParked) {
            G64ViewCamera(forgeGameEye, forgeGameLook);
            forgeCamSet = 0;
        }
        forgePicked = 0;
        forgeAimed = -1;
        if (!forgeParked)
            return;
    }
    if (!forgeCamSet) {
        g64_editcam_start(&forgeCam, forgeGameEye, forgeGameLook);
        forgeCamSet = 1;
        {
            /* For tests: G64_TEST_EDITCAM=X,Y,Z,YAW,PITCH starts the edit camera there (tests/rom/forge_window.py). */
            const char *v = getenv("G64_TEST_EDITCAM");
            float e[3], yaw, pitch;
            if (v && sscanf(v, "%f,%f,%f,%f,%f", &e[0], &e[1], &e[2], &yaw, &pitch) == 5) {
                memcpy(forgeCam.eye, e, sizeof e);
                forgeCam.yaw = yaw;
                forgeCam.pitch = pitch;
            }
        }
    }
    if (pauseOpen)
        memset(&in, 0, sizeof in);
    /* The camera: the right stick and the mouse turn it. */
    {
        float sens = (float)(in.sensitivity < 1 ? 10 : in.sensitivity > 40 ? 40 : in.sensitivity) * (3.14159265f / 18000.0f);
        float pitch = in.lookY * G64_EC_TURN - (float)(in.invertY ? -in.mouseY : in.mouseY) * sens;
        g64_editcam_turn(&forgeCam, -in.lookX * G64_EC_TURN - (float)in.mouseX * sens,
                         pitch);
    }
    if (in.pressed & NETPLAY_FORGE_SPEED)
        g64_editcam_next_speed(&forgeCam, 1);
    if (in.pressed & NETPLAY_FORGE_SLOWER)
        g64_editcam_next_speed(&forgeCam, -1);
    /* The save reads the game's own state: before the picked object is shown where the player drags it, which
       changes the view's copy. A drag under way is saved where the host last put it. */
    if ((in.pressed & NETPLAY_FORGE_SAVE) && forgeParked)
        forge_save();
    forgeCount = forgeParked ? G64ForgeObjects(forgeObjects, FORGE_OBJECTS) : 0;
    o = forge_picked();
    if (forgePicked && !o)
        forge_drop();
    if (o && forgeParked) {
        float step[3], rate = g64_editcam_speed(&forgeCam) * (forgeCam.dist < 200.0f ? 200.0f : forgeCam.dist) * 0.012f;
        int dragged = in.dragX != 0 || in.dragY != 0;
        /* A locked object stays as it is: the game would refuse the edit. */
        int free = !(o->state & G64_FORGE_LOCKED);
        int moving = (in.moveX != 0 || in.moveY != 0 || in.lift != 0 || dragged) && (o->flags & G64_FORGE_MOVABLE) && free;
        uint8_t *snap = forge_snap_of(forgeRef);
        /* With no edit under way the place is the game's. */
        if (!forgeDragging && !busy && ++forgeSettle > 4) {
            memcpy(forgePlace, o->anchor, sizeof forgePlace);
            forge_turn_of(o, forgeTurn);
        }
        if (moving) {
            if (!forgeDragging) {
                memcpy(forgeFrom, forgePlace, sizeof forgeFrom);
                forgeDragging = 1;
                forgeDragFrames = 0;
            }
            g64_editcam_ground(&forgeCam, in.moveX, in.moveY, step);
            forgePlace[0] = forge_clamp(forgePlace[0] + step[0] * rate);
            forgePlace[1] = forge_clamp(forgePlace[1] + in.lift * rate);
            forgePlace[2] = forge_clamp(forgePlace[2] + step[2] * rate);
            if (dragged) {
                /* The mouse drags the object on the ground plane: a window's height of motion is about the
                   picture's height at the object's distance. The mouse up is away from the camera. */
                float per = forgeCam.dist * 1.4f / 1000.0f;
                g64_editcam_ground(&forgeCam, (float)in.dragX * per, -(float)in.dragY * per, step);
                forgePlace[0] = forge_clamp(forgePlace[0] + step[0]);
                forgePlace[2] = forge_clamp(forgePlace[2] + step[2]);
            }
            if (++forgeDragFrames % FORGE_DRAG_EVERY == 0)
                forge_send_move(0);
        } else if (forgeDragging) {
            forgeDragging = 0;
            forge_send_move(1);
        }
        if ((in.pressed & NETPLAY_FORGE_SNAP) && (o->flags & G64_FORGE_TURNABLE))
            *snap = (uint8_t)((*snap + 1) % 4);
        if ((o->flags & G64_FORGE_TURNABLE) && free && !forgePalette) {
            int dir = 0, degrees = forgeSnaps[*snap % 4];
            float now = forge_degrees(forgeTurn, o->kind), to = now;
            if (degrees) {
                /* A step for each press, onto the snap's own angles. */
                dir = (in.pressed & NETPLAY_FORGE_RIGHT ? 1 : 0) - (in.pressed & NETPLAY_FORGE_LEFT ? 1 : 0);
                if (dir > 0)
                    to = floorf(now / (float)degrees + 1.001f) * (float)degrees;
                else if (dir < 0)
                    to = ceilf(now / (float)degrees - 1.001f) * (float)degrees;
            } else {
                /* Slow at first, for fine angles, then faster. */
                dir = (in.held & NETPLAY_FORGE_RIGHT ? 1 : 0) - (in.held & NETPLAY_FORGE_LEFT ? 1 : 0);
                forgeTurnHeld = dir ? forgeTurnHeld + 1 : 0;
                to = now + (forgeTurnHeld > 10 ? 3.0f : 0.5f) * (float)dir;
            }
            if (in.pressed & NETPLAY_FORGE_RESET) {
                dir = 1;
                to = 0.0f;
            }
            if (dir) {
                if (!forgeTurning || degrees || (in.pressed & NETPLAY_FORGE_RESET)) {
                    g64_forge_client_close(&forgeOut);
                    memcpy(forgeTurnFrom, forgeTurn, sizeof forgeTurnFrom);
                }
                forge_turn_to(o->kind, to, forgeTurn);
                forgeTurning = !degrees && !(in.pressed & NETPLAY_FORGE_RESET);
                forge_send_turn(o->kind);
                if (!forgeTurning)
                    g64_forge_client_close(&forgeOut);
            } else if (forgeTurning) {
                forgeTurning = 0;
                g64_forge_client_close(&forgeOut);
            }
        }
        /* The picture shows the object where the player has put it, before the host's frame brings it there. */
        if (o->flags & G64_FORGE_MOVABLE)
            G64ForgeMove(me, forgeRef, forgePlace[0], forgePlace[1], forgePlace[2]);
        if (o->flags & G64_FORGE_TURNABLE)
            G64ForgeTurn(me, forgeRef, forgeTurn[0], forgeTurn[1], forgeTurn[2]);
        forgeCount = G64ForgeObjects(forgeObjects, FORGE_OBJECTS);
        o = forge_picked();
    }
    /* An undo or a redo that the game didn't carry out left its step in the history. It stays there when the
       object is locked, and goes when it is not: the object is gone, and no later try would do more. */
    if (forgeUndoKept) {
        G64ForgeObject kept;
        if (!G64ForgeFind(forgeRefusedRef, &kept) || !(kept.state & G64_FORGE_LOCKED))
            g64_forge_client_forget(&forgeOut, forgeUndoKept);
        forgeUndoKept = 0;
    }
    /* An undo or a redo of a locked object's step is not sent: the game would refuse it. The step stays. */
    for (k = 1; k <= 2; k++) {
        const g64_forge_step *step = k == 1 ? (forgeOut.undoCount ? &forgeOut.undo[forgeOut.undoCount - 1] : NULL)
                                            : (forgeOut.redoCount ? &forgeOut.redo[forgeOut.redoCount - 1] : NULL);
        G64ForgeObject of;
        if (!(in.pressed & (k == 1 ? NETPLAY_FORGE_UNDO : NETPLAY_FORGE_REDO)) || !step)
            continue;
        if ((step->ref >> 12) < G64_FORGE_KINDS && G64ForgeFind(step->ref, &of) && (of.state & G64_FORGE_LOCKED)) {
            forgeRefusedAt = now_ms() ? now_ms() : 1;
            forgeRefusedRef = step->ref;
            plog_printf("g64coopdx: forge: %s refused here: %04x is locked", k == 1 ? "undo" : "redo", step->ref);
        } else if (k == 1) {
            g64_forge_client_undo(&forgeOut);
        } else {
            g64_forge_client_redo(&forgeOut);
        }
    }
    /* An added object is picked as soon as the game lists it. A copy then takes its model's turn. */
    if (forgePickNew >= 0) {
        for (k = 0; k < forgeCount; k++)
            if (forgeObjects[k].ref == forgePickNew) {
                forge_drop();
                forge_take(&forgeObjects[k]);
                o = &forgeObjects[k];
                if (forgeCopyTurn && (o->flags & G64_FORGE_TURNABLE)) {
                    memcpy(forgeTurnFrom, forgeTurn, sizeof forgeTurnFrom);
                    memcpy(forgeTurn, forgeCopy, sizeof forgeTurn);
                    forge_send_turn(o->kind);
                    g64_forge_client_close(&forgeOut);
                }
                forgeCopyTurn = 0;
                forgePickNew = -1;
                break;
            }
    }
    /* The palette: what the level's banks hold of the chosen kind, and whether each would fit now. */
    if ((in.pressed & NETPLAY_FORGE_PALETTE) || (forgePalette && (in.pressed & NETPLAY_FORGE_CLOSE))) {
        forgePalette = !forgePalette;
        plog_printf("g64coopdx: forge: palette %s", forgePalette ? "open" : "closed");
    }
    if (forgePalette) {
        int *row;
        if (in.pressed & NETPLAY_FORGE_KIND_NEXT)
            forgePalKind = (forgePalKind + 1) % 4;
        if (in.pressed & NETPLAY_FORGE_KIND_PREV)
            forgePalKind = (forgePalKind + 3) % 4;
        forgeChoiceCount = G64ForgePalette(forgePalKind, forgeChoices, NETPLAY_FORGE_CHOICES);
        row = &forgePalRow[forgePalKind];
        if (in.pressed & NETPLAY_FORGE_NEXT)
            (*row)++;
        if (in.pressed & NETPLAY_FORGE_PREV)
            (*row)--;
        if (*row >= forgeChoiceCount)
            *row = forgeChoiceCount - 1;
        if (*row < 0)
            *row = 0;
        for (k = 0; k < forgeChoiceCount; k++) {
            const G64ForgeChoice *c = &forgeChoices[k];
            const char *name = c->name[0] ? c->name : forge_type_name(forgePalKind, c->what & 0xFFF);
            snprintf(forgeChoiceRows[k].name, sizeof forgeChoiceRows[k].name, "%s", name);
            forgeChoiceRows[k].fits = c->fits;
            forgeChoiceRows[k].size = c->size & 3;
            forgeChoiceRows[k].level = (c->size & G64_FORGE_CHOICE_LEVEL) != 0;
        }
    }
    if ((in.pressed & NETPLAY_FORGE_ADD) && forgePalette && !forgeAdding) {
        const G64ForgeChoice *c = forgeChoiceCount > 0 ? &forgeChoices[forgePalRow[forgePalKind]] : NULL;
        float at[3];
        forge_new_place(o, forgePalKind, at);
        /* The palette stays open: the next add needs no second press. */
        if (c && c->fits && g64_forge_client_add(&forgeOut, c->what, at)) {
            forgeAdding = 1;
            forgeCopyTurn = forgeAddIsCopy = 0;
            plog_printf("g64coopdx: forge: add %04x at %.0f %.0f %.0f", c->what, (double)at[0], (double)at[1],
                        (double)at[2]);
        } else {
            /* It doesn't fit: the banks lack it, or the heap or one of the game's lists is full. */
            forge_refuse(NETPLAY_FORGE_AT_ADD);
            plog_printf("g64coopdx: forge: add refused here");
        }
    }
    if ((in.pressed & NETPLAY_FORGE_COPY) && o && !forgeAdding) {
        float at[3];
        forge_new_place(o, o->kind, at);
        if ((o->what & 0xFFF) != G64_FORGE_NO_WHAT && G64ForgeCanAdd(o->what) &&
            g64_forge_client_add(&forgeOut, o->what, at)) {
            forgeAdding = 1;
            forgeCopyTurn = forgeAddIsCopy = 1;
            memcpy(forgeCopy, forgeTurn, sizeof forgeCopy);
            plog_printf("g64coopdx: forge: copy %04x at %.0f %.0f %.0f", forgeRef, (double)at[0], (double)at[1],
                        (double)at[2]);
        } else {
            forge_refuse(NETPLAY_FORGE_AT_COPY);
            plog_printf("g64coopdx: forge: copy refused here");
        }
    }
    if ((in.pressed & NETPLAY_FORGE_LOCK) && o && !g64_forge_client_lock(&forgeOut, forgeRef, !(o->state & G64_FORGE_LOCKED)))
        forge_refuse(NETPLAY_FORGE_AT_LOCK);
    if ((in.pressed & NETPLAY_FORGE_DELETE) && o) {
        /* A delete that can't be done leaves the object picked. One that is done takes the object out of the
           list, and the pick ends with it. */
        int can = (o->flags & G64_FORGE_DELETABLE) && !(o->state & G64_FORGE_LOCKED);
        if (can && forgeDragging) {
            forgeDragging = 0;
            forge_send_move(1);
        }
        if (!can || !g64_forge_client_delete(&forgeOut, forgeRef)) {
            forge_refuse(NETPLAY_FORGE_AT_DELETE);
            plog_printf("g64coopdx: forge: delete refused here");
        } else {
            plog_printf("g64coopdx: forge: delete %04x", forgeRef);
        }
    }
    /* The camera's place: it orbits the picked object, or flies. */
    if (o) {
        g64_editcam_orbit(&forgeCam, o->draw, in.zoom);
    } else {
        g64_editcam_fly(&forgeCam, in.moveX, in.moveY, in.rise);
    }
    forgeAimed = forgeParked ? forge_aim() : -1;
    {
        /* For tests: G64_TEST_FORGE_PICK=REF (four hex digits) makes a pick with nothing under the aim take that
           object. */
        static int testRef = -2;
        if (testRef == -2) {
            const char *v = getenv("G64_TEST_FORGE_PICK");
            testRef = v ? (int)strtol(v, NULL, 16) : -1;
        }
        if (testRef >= 0 && forgeAimed < 0 && (in.pressed & NETPLAY_FORGE_PICK)) {
            int i;
            for (i = 0; i < forgeCount; i++)
                if (forgeObjects[i].ref == testRef)
                    forgeAimed = i;
        }
    }
    if (in.pressed & NETPLAY_FORGE_DROP) {
        forge_drop();
        o = NULL;
    } else if (in.pressed & NETPLAY_FORGE_PICK) {
        if (forgeAimed >= 0 && (!forgePicked || forgeObjects[forgeAimed].ref != forgeRef)) {
            forge_drop();
            o = &forgeObjects[forgeAimed];
            forge_take(o);
        } else if (forgeAimed < 0) {
            forge_drop();
            o = NULL;
            forgeMissAt = now_ms() ? now_ms() : 1;
            forgeMissX = in.aimMouse ? in.aimX : -1.0f;
            forgeMissY = in.aimMouse ? in.aimY : -1.0f;
        }
    }
    g64_editcam_view(&forgeCam, eye, look);
    G64SetViewCameraAt(eye, look);
    forgeEditDrawn = 1;
    /* The edit view sees the whole level: the fog stands at the far end, in the view's copy only. */
    G64ForgeViewFog();
    /* The panel's numbers. */
    forgeView.active = 1;
    forgeView.aimMouse = in.aimMouse;
    forgeView.speed = g64_editcam_speed(&forgeCam);
    forgeView.undo = forgeOut.undoCount;
    forgeView.redo = forgeOut.redoCount;
    forgeView.busy = g64_forge_client_busy(&forgeOut);
    forgeView.refused = forgeRefusedAt != 0 && now_ms() - forgeRefusedAt < 2000u;
    forgeView.editRefused = forgeEditRefusedAt != 0 && now_ms() - forgeEditRefusedAt < 2000u ? forgeEditRefusedButton : 0;
    forgeView.saveHold = in.saveHold;
    forgeView.palette = forgePalette;
    forgeView.paletteKind = forgePalKind;
    forgeView.paletteChoice = forgePalRow[forgePalKind];
    forgeView.paletteCount = forgePalette ? forgeChoiceCount : 0;
    forgeView.choices = forgeChoiceRows;
    forgeView.saved = forgeSavedAt != 0 && now_ms() - forgeSavedAt < 2000u ? (forgeSaveOk ? 1 : -1) : 0;
    if (forgeSaveName[0])
        snprintf(forgeView.saveName, sizeof forgeView.saveName, "%s", forgeSaveName);
    else
        snprintf(forgeView.saveName, sizeof forgeView.saveName, "Forge %.20s",
                 netplay_canvas() ? G64_CANVAS_NAME : g64_level_name(G64Level()));
    /* A saved pack with this name: a save writes over it. Looked up twice a second. */
    if (forgeSaveLooked == 0 || now_ms() - forgeSaveLooked > 500u) {
        char path[1200];
        FILE *f = forge_save_dir(forgeView.saveName, path, sizeof path - 16) ? (strcat(path, "/pack.txt"), u8_fopen(path, "rb")) : NULL;
        forgeSaveExists = f != NULL;
        if (f)
            fclose(f);
        forgeSaveLooked = now_ms() ? now_ms() : 1;
    }
    forgeView.saveExists = forgeSaveExists;
    g64_editcam_ground(&forgeCam, 1.0f, 0.0f, forgeView.right);
    if (forgeView.refused) {
        for (k = 0; k < forgeCount; k++)
            if (forgeObjects[k].ref == forgeRefusedRef) {
                forgeView.haveRefused = 1;
                memcpy(forgeView.refusedAt, forgeObjects[k].draw, sizeof forgeView.refusedAt);
                forgeView.refusedRadius = forgeObjects[k].radius;
            }
    }
    if (forgeMissAt != 0 && now_ms() - forgeMissAt < 500u) {
        forgeView.missedPick = 1;
        forgeView.missX = forgeMissX;
        forgeView.missY = forgeMissY;
    }
    /* A mark on each object that can be picked, near enough. */
    for (k = 0; k < forgeCount && forgeView.marks < NETPLAY_FORGE_MARKS; k++) {
        const G64ForgeObject *m = &forgeObjects[k];
        float dx = m->draw[0] - eye[0], dy = m->draw[1] - eye[1], dz = m->draw[2] - eye[2];
        netplay_forge_mark *mk;
        if ((o && m->ref == o->ref) || dx * dx + dy * dy + dz * dz > FORGE_MARK_FAR * FORGE_MARK_FAR)
            continue;
        mk = &forgeView.mark[forgeView.marks++];
        memcpy(mk->at, m->draw, sizeof mk->at);
        mk->radius = m->radius;
        mk->kind = m->kind;
        mk->locked = !(m->flags & G64_FORGE_MOVABLE);
        mk->padlock = (m->state & G64_FORGE_LOCKED) != 0;
    }
    if (forgeAimed >= 0 && (!o || forgeObjects[forgeAimed].ref != o->ref)) {
        forgeView.haveAim = 1;
        memcpy(forgeView.aim, forgeObjects[forgeAimed].draw, sizeof forgeView.aim);
        forgeView.aimRadius = forgeObjects[forgeAimed].radius;
    }
    if (o) {
        static const char *const kinds[4] = {"Platform", "Enemy", "Garib", "Pick-up"};
        const char *type = forge_type_name(o->kind, o->type);
        forgeView.picked = 1;
        forgeView.kind = o->kind;
        forgeView.padlock = (o->state & G64_FORGE_LOCKED) != 0;
        forgeView.locked = !(o->flags & G64_FORGE_MOVABLE) || forgeView.padlock;
        forgeView.turnable = (o->flags & G64_FORGE_TURNABLE) != 0 && !forgeView.padlock;
        forgeView.deletable = (o->flags & G64_FORGE_DELETABLE) != 0 && !forgeView.padlock;
        forgeView.copyable = (o->what & 0xFFF) != G64_FORGE_NO_WHAT && G64ForgeCanAdd(o->what);
        snprintf(forgeView.name, sizeof forgeView.name, "%s", o->name[0] ? o->name : type[0] ? type : kinds[o->kind & 3]);
        for (k = 0; k < 3; k++)
            forgeView.pos[k] = forgeView.locked ? o->anchor[k] : forgePlace[k];
        forgeView.yaw = forgeView.turnable ? forge_degrees(forgeTurn, o->kind) : 0.0f;
        forgeView.snap = forgeSnaps[*forge_snap_of(forgeRef) % 4];
        forgeView.havePicked = 1;
        memcpy(forgeView.pickedAt, o->draw, sizeof forgeView.pickedAt);
        forgeView.pickedRadius = o->radius;
        if (forgeView.turnable) {
            /* A turn by a about the vertical axis takes the object's front (+z) to (sin a, 0, cos a). */
            float a = forgeView.yaw * 0.0174532925f, r = o->radius > 20.0f ? o->radius : 20.0f;
            forgeView.haveFront = 1;
            forgeView.pickedFront[0] = o->draw[0] + sinf(a) * r;
            forgeView.pickedFront[1] = o->draw[1];
            forgeView.pickedFront[2] = o->draw[2] + cosf(a) * r;
        }
    }
}

int netplay_frame(uint16_t buttons, int8_t stickX, int8_t stickY, void *tasks, int max) {
    rb_input in;
    rb_engine_game *game;
    if (!active)
        return -1;
    restore_view();
    {
        /* For tests: G64_TEST_LEAVE=FRAME leaves the game at that frame, or once it has failed, as Leave does
           (tests/rom/menu.py). */
        const char *leave = getenv("G64_TEST_LEAVE");
        if (leave && (failed || g64_iclient_frame(iclient) >= (uint32_t)atoi(leave)))
            pauseQuit = 1;
    }
    if (failed)
        return draw_failed(tasks, max);
    if (g64_iclient_game(iclient) && g64_iclient_game(iclient) == smoothGame)
        read_positions(smoothGame, before, haveBefore);
    else
        memset(haveBefore, 0, sizeof haveBefore);
    {
        /* For tests: G64_TEST_INVITE=FRAME presses the level editor's Invite at that frame (tests/rom/forge_window.py). */
        const char *invite = getenv("G64_TEST_INVITE");
        if (invite && inviteState == 0 && g64_iclient_frame(iclient) >= (uint32_t)atoi(invite))
            netplay_invite();
    }
    invite_poll();
    if (sock)
        net_relay_tick(sock, now_ms());
    send_ban();
    if (g64_session_poll(session, now_ms(), on_game, NULL) == G64_SESSION_FAILED) {
        fail_game(g64_session_error(session));
        return draw_failed(tasks, max);
    }
    /* The relay's word of a ban, for a joiner whose kick message was lost. The relay's word isn't sealed, so it
       counts only once the host has also been silent for three seconds. */
    if (!chost && crelay[0] && net_relay_state(sock) < 0 && g64_session_host_silent(session, now_ms()) > 3000) {
        fail_game("the host removed you from the game");
        return draw_failed(tasks, max);
    }
    if (ihost) {
        int p;
        for (p = 1; p < players; p++) {
            /* A new player took this place: what the place's last player left ends first. */
            if (g64_session_epoch(session, p) != seenEpoch[p]) {
                seenEpoch[p] = g64_session_epoch(session, p);
                g64_ihost_drop(ihost, p);
                dropped[p] = 0;
                kickNoted[p] = 0;
                inNoted[p] = 0;
            }
            /* A player is in: their colors go to every game. Their program asks for a game by itself. */
            if (g64_session_present(session, p) && !inNoted[p]) {
                char note[64];
                uint32_t glove, ball;
                inNoted[p] = 1;
                g64_session_colors(session, p, &glove, &ball);
                g64_ihost_set_colors(ihost, p, glove, ball);
                snprintf(note, sizeof note, "%s joined the game",
                         netplay_display_name(p));
                chat_add(-1, note);
                plog_printf("g64coopdx: player %d joined the running game", p + 1);
            }
        }
        for (p = 1; p < players; p++)
            if (g64_session_gone(session, p) && !dropped[p]) {
                dropped[p] = 1;
                g64_ihost_drop(ihost, p);
                /* A place that only a hello took, with no sealed message after it, had no player. */
                if (!inNoted[p])
                    continue;
                plog_printf(kickNoted[p] ? "g64coopdx: player %d was removed; the game goes on without them"
                                         : "g64coopdx: player %d stopped answering; the game goes on without them",
                            p + 1);
                if (!kickNoted[p]) {
                    char note[64];
                    snprintf(note, sizeof note, "%s left the game",
                             netplay_display_name(p));
                    chat_add(-1, note);
                }
            }
        /* A player's new colors or models during the game (the profile message, or the host's own): every game gets
           them through a colors event at a frame. Colors that the games have already change nothing. */
        for (p = 0; p < players; p++)
            if (inNoted[p] || p == 0) {
                static uint32_t shown[G64_SESSION_MAX_PLAYERS][2];
                uint32_t glove, ball;
                g64_session_colors(session, p, &glove, &ball);
                g64_ihost_set_colors(ihost, p, glove, ball);
                if (p < G64_SESSION_MAX_PLAYERS && (shown[p][0] != glove || shown[p][1] != ball)) {
                    shown[p][0] = glove;
                    shown[p][1] = ball;
                    plog_printf("g64coopdx: player %d's colors and models are %08x %08x", p + 1, glove, ball);
                }
            }
        flush_local();
        g64_ihost_tick(ihost);
        flush_local();
        /* Each player's level goes to the joiners with the list of players. It's for the list only. */
        for (p = 0; p < players; p++)
            g64_session_set_level(session, p, g64_session_present(session, p) ? g64_ihost_level_of(ihost, p) : -1);
        /* The room stays on the list while it has free places. */
        announce_room(g64_session_joined(session) < players);
    } else {
        /* A joiner learns who comes and goes from the host's list of players. */
        unsigned now = 0;
        int p;
        for (p = 0; p < players; p++)
            now |= (unsigned)g64_session_present(session, p) << p;
        for (p = 1; p < players; p++)
            if (p != me && ((now ^ seenPresent) >> p) & 1) {
                char note[64];
                snprintf(note, sizeof note, "%s %s the game",
                         netplay_display_name(p),
                         (now >> p) & 1 ? "joined" : "left");
                chat_add(-1, note);
            }
        seenPresent = now;
    }
    {
        /* Another player who goes to another level: the chat says where, by the level names of g64pack levels. The
           host knows at once; a joiner learns it with the list of players. */
        static int levelSeen[G64_SESSION_MAX_PLAYERS];
        static int levelsFor = -1;
        int p;
        if (levelsFor != levelGeneration) {
            levelsFor = levelGeneration;
            for (p = 0; p < G64_SESSION_MAX_PLAYERS; p++)
                levelSeen[p] = -1;
        }
        for (p = 0; p < players && p < G64_SESSION_MAX_PLAYERS; p++) {
            int level = p != me && g64_session_present(session, p) ? netplay_player_level(p) : -1;
            if (level >= 0 && levelSeen[p] >= 0 && level != levelSeen[p]) {
                char note[80];
                snprintf(note, sizeof note, "%s went to %s", netplay_display_name(p), g64_level_name(level));
                chat_add(-1, note);
            }
            if (level >= 0 || p == me || !g64_session_present(session, p))
                levelSeen[p] = level;
        }
    }
    {
        /* For tests: G64_TEST_KICK=FRAME makes the host remove player 2 at that frame. */
        static int kicked;
        const char *kick = kicked ? NULL : getenv("G64_TEST_KICK");
        if (kick && ihost && g64_iclient_frame(iclient) >= (uint32_t)atoi(kick)) {
            kicked = 1;
            netplay_kick(1);
        }
    }
    {
        /* For tests: G64_TEST_CHAT is a line that this player says at frame 300. */
        static int said;
        const char *say = said ? NULL : getenv("G64_TEST_CHAT");
        if (say && g64_iclient_frame(iclient) >= 300) {
            said = 1;
            netplay_chat_send(say);
        }
    }
    measure_corrections();
    memset(&in, 0, sizeof in);
    /* The menu's own button never comes from the controller. */
    buttons = (uint16_t)(buttons & ~ACTION_BUTTON);
    /* In the Forge's edit mode the glove gets no input. Start still opens this player's pause menu, and the menu
       reads the controller while it is open. */
    if (forge_before_step() && !pauseOpen) {
        buttons &= 0x1000;
        stickX = stickY = 0;
    }
    pause_menu(buttons, stickY);
    heldBack &= buttons;
    /* A choice ends with the game it was made in: "Back to the hub" must not act again in the hub it led to. */
    if (actionFrames > 0 && (g64_iclient_moving(iclient) || g64_iclient_instance(iclient) != actionInstance))
        actionFrames = 0;
    if (actionFrames > 0) {
        actionFrames--;
        in.buttons = ACTION_BUTTON;
        in.x = (int8_t)action;
    } else if (!pauseOpen) {
        /* Start opens the menu; the game never sees it. */
        in.buttons = (uint16_t)(buttons & ~0x1000 & ~heldBack);
        in.x = stickX;
        in.y = stickY;
        /* The free camera turns the stick by its angle, and takes C-left and C-right (freecam.h). */
        g64_freecam_input(&freecam, &in.buttons, &in.x, &in.y);
    }
    if (forgeWant && actionFrames == 0) {
        in.buttons = 0;
        in.x = in.y = 0;
    }
    /* The host decides who is present; the core fills it in. */
    in.present = 1;
    g64_iclient_step(iclient, in);
    if (g64_iclient_moving(iclient)) {
        snprintf(status, sizeof status, "g64coopdx - player %d of %d - going to level %d...", me + 1, players,
                 g64_iclient_level(iclient));
    } else {
        snprintf(status, sizeof status, "g64coopdx - player %d of %d - level %d - %u frames ahead - %u desyncs",
                 me + 1, players, g64_iclient_level(iclient),
                 g64_iclient_frame(iclient) - g64_iclient_confirmed(iclient), g64_iclient_desyncs(iclient));
    }
    if (g64_iclient_frame(iclient) % 100 == 0 && g64_iclient_frame(iclient) != lastPrinted) {
        lastPrinted = g64_iclient_frame(iclient);
        char line[256];
        int n = snprintf(line, sizeof line, "g64coopdx: level %d, frame %u, %u confirmed, %llu frames run again, %u desyncs",
                         g64_iclient_level(iclient), g64_iclient_frame(iclient), g64_iclient_confirmed(iclient),
                         (unsigned long long)g64_iclient_rollback_frames(iclient), g64_iclient_desyncs(iclient));
        if (n > 0 && (size_t)n < sizeof line)
            n += snprintf(line + n, sizeof line - (size_t)n, ", corrections moved others by %.0f", (double)corrected);
        corrected = 0;
        if (ihost && n > 0 && (size_t)n < sizeof line)
            snprintf(line + n, sizeof line - (size_t)n, ", %d instances, %u hash checks, %u mismatches",
                     g64_ihost_instances(ihost), g64_ihost_hash_matches(ihost), g64_ihost_hash_mismatches(ihost));
        plog_printf("%s", line);
    }
    /* While the player moves to another level, nothing is drawn. */
    game = g64_iclient_game(iclient);
    if (!game) {
        memset(tagHave, 0, sizeof tagHave);
        soundMoved = 1;
        tipLines = 0;
        holdsBall = 0;
        zoomUsable = 0;
        forgeEditDrawn = 0;
        return 0;
    }
    /* The engine may hold another game (the host's instances): the local game's newest frame goes back in, and is
       drawn with this player swapped into the globals. */
    rb_engine_game_enter(game);
    holdsBall = G64PlayerHoldsBall(me) != 0;
    zoomUsable = G64PlayerCameraZoom(me, &zoomStep, zoomOrder) != 0;
    read_cheats();
    engine_save(engine, viewState);
    viewPending = 1;
    read_tip();
    /* The sound of the local game's newest frame, before this player is swapped into the globals. A new game (after a
       move) starts the reader afresh. */
    if (sound) {
        if (soundMoved || g64_iclient_instance(iclient) != soundInstance) {
            g64_sound_reset(sound);
            soundInstance = g64_iclient_instance(iclient);
            soundMoved = 0;
        }
        /* In the Forge's edit mode the player hears from the edit camera: the game's camera is far above the level. */
        if (forgeWant && forgeCamSet) {
            float eye[3], look[3];
            g64_editcam_view(&forgeCam, eye, look);
            g64_sound_set_listener(sound, eye, atan2f(look[0] - eye[0], look[2] - eye[2]));
        } else {
            g64_sound_set_listener(sound, NULL, 0.0f);
        }
        g64_sound_update(sound, me);
        soundout_tick();
    }
    {
        /* The shifts go by player number, so they come before the swap, which moves this player into the globals. */
        int p, k;
        for (p = 0; p < players && p < G64_SESSION_MAX_PLAYERS; p++) {
            if (p == me)
                continue;
            G64NudgePlayer(p, offset[p][0], offset[p][1], offset[p][2]);
            for (k = 0; k < 3; k++) {
                offset[p][k] *= SMOOTH_KEEP;
                if (offset[p][k] > -0.05f && offset[p][k] < 0.05f)
                    offset[p][k] = 0;
            }
        }
    }
    /* The other gloves' places as they're drawn, for the name tags over the picture. Reading them changes nothing. */
    {
        int p;
        for (p = 0; p < G64_SESSION_MAX_PLAYERS; p++)
            tagHave[p] = p < players && p != me && G64PlayerPosition(p, &tagPos[p][0], &tagPos[p][1], &tagPos[p][2]);
    }
    {
        /* A portal to another world was shut for this player: they are told why, at most every five seconds. */
        static const char *const worlds[] = {"", "Atlantis", "Carnival", "Pirates", "Prehistoric", "Fortress of Fear",
                                             "Out of This World"};
        static uint32_t told;
        int w = G64PortalShut(me);
        if (w >= 1 && w <= 6 && (told == 0 || now_ms() - told > 5000)) {
            char note[120];
            told = now_ms() ? now_ms() : 1;
            snprintf(note, sizeof note, "That way is shut: players are in %s. It opens when everyone is in the hub.",
                     worlds[w]);
            chat_add(-1, note);
        }
    }
    {
        /* The level this player is in can't be played (a level pack's level names something the game doesn't
           have): they are told once, and the game sends them back to the hub. */
        static uint32_t told;
        /* Back to the hub can't help when the hub itself is the level that can't be loaded: the game ends here. */
        if (G64LevelUnplayable() && g64_iclient_level(iclient) <= HUB_LAST) {
            fail_game("This level couldn't be loaded.");
            return draw_failed(tasks, max);
        }
        if (G64LevelUnplayable() && (told == 0 || now_ms() - told > 5000)) {
            told = now_ms() ? now_ms() : 1;
            chat_add(-1, "This level couldn't be loaded. You go back to the hub.");
        }
    }
    {
        /* A level pack's script stopped in this game: the log's line goes to the chat too, once. Each game counts
           its own stops from 0. */
        static unsigned stopsSeen;
        static int stopsInstance = -1;
        unsigned stops = G64LuaStops();
        if (g64_iclient_instance(iclient) != stopsInstance) {
            stopsInstance = g64_iclient_instance(iclient);
            stopsSeen = 0;
        }
        if (stops > stopsSeen) {
            stopsSeen = stops;
            chat_add(-1, G64LuaStopLine());
        }
    }
    /* The line of text that a level pack's script shows to this player, if any (weemitt's g64lua.c). It is read from
       the game that is about to be drawn, so it follows rollbacks. */
    snprintf(scriptLine, sizeof scriptLine, "%s", G64LuaShown(me));
    /* This program's own text goes into the picture in the game's style: the chat's newest lines, each for a few
       seconds, the script's line, and the pause menu over them. */
    {
        const char *lines[6];
        int n = 0, i;
        for (i = chatCount - 1; i >= 0 && n < 6 && now_ms() - chatTimes[i] <= 8000u; i--)
            n++;
        for (i = 0; i < n; i++)
            lines[i] = chatLines[chatCount - n + i];
        if (n > 0)
            G64ChatView(lines, n);
        /* The pause menu covers the middle of the picture: the script's line waits behind it. */
        if (pauseOpen && leaveAsk) {
            G64LineView(netplay_leave_question(), 40);
            G64MenuView(leaveItems, LEAVE_ITEMS, leaveSelection);
        } else if (pauseOpen) {
            const char *items[PAUSE_KINDS];
            for (i = 0; i < PAUSE_ITEMS; i++)
                items[i] = pause_label(i);
            G64MenuView(items, PAUSE_ITEMS, pauseSelection);
        }
        else if (scriptLine[0] != 0)
            G64LineView(scriptLine, tipLines > 0 ? 22 : 50); /* above an open tip's box */
    }
    /* The tip that this player reads, in the game's own box. None in the Forge's edit mode. */
    if (!forgeWant || forgeWaitEnter)
        G64TipView(me);
    /* In the Carnival bonus level the cannon points where this player aims. */
    G64CannonView(me);
    G64SwapPlayer(me);
    {
        /* The free camera stands in for this player's camera in the picture only: the state is loaded again after
           the view. */
        float game[3], target[3], at[3];
        int allowed = G64ViewCamera(game, target);
        if (!forgeWant && !G64ForgeParked(me) &&
            g64_freecam_view(&freecam, game, target, allowed, g64_iclient_instance(iclient), at))
            G64SetViewCamera(at);
    }
    /* The Forge's edit mode: its camera, its pick and its drag, on the view's copy of the state. */
    forge_view();
    return port_game_draw_view(tasks, max);
}

const char *netplay_status(void) { return status; }

/* The end of an online game, back to the start screen. Everything netplay_begin made goes: the instances, the states,
   the pack's ROM, the sound reader and the checks' copies. The engine reads the player's own ROM again. The choices
   that come from the player (name, colors, input delay, the host's options, the pack) stay. */
void netplay_end(void) {
    int i;
    netplay_cancel();
    rb_engine_release();
    if (iclient) {
        g64_iclient_free(iclient);
        iclient = NULL;
    }
    if (ihost) {
        /* The progress of a save file's session goes back into the file, also when no exit wrote it yet. */
        single_write_back(g64_ihost_progress(ihost));
        g64_ihost_free(ihost);
        ihost = NULL;
    }
    rb_engine_release();
    if (engine && baseRom)
        engine_set_rom(engine, baseRom, (unsigned long)baseRomSize);
    free(packRom);
    packRom = NULL;
    free(packBlob);
    packBlob = NULL;
    free(boot);
    boot = NULL;
    free(viewState);
    viewState = NULL;
    viewPending = 0;
    free(ramCopy);
    ramCopy = NULL;
    for (i = 0; i < CHECK_KEEP; i++) {
        free(kept[i].state);
        memset(&kept[i], 0, sizeof kept[i]);
    }
    reports = 0;
    if (sound) {
        g64_sound_free(sound);
        sound = NULL;
    }
    soundout_stop_all();
    soundInstance = -1;
    soundMoved = 0;
    soundVolumes[0] = soundVolumes[1] = soundVolumes[2] = -1;
    g64_instances_pack(-1, 0, 0);
    g64_instances_pack_script(0, 0);
    g64_instances_pack_models(0, 0, 0, 0);
    g64_instances_any_ball(0);
    g64_instances_one_world(0);
    g64_instances_canvas(0, 0);
    g64_instances_start_progress(NULL);
    singleMode = 0;
    singleSlot = -1;
    /* The player's own pack comes back: after the canvas, and after EDIT PACK chose another. */
    if (editorPackChanged) {
        char why[200];
        netplay_set_pack(editorOwnPack, why, sizeof why);
        editorPackChanged = 0;
    } else if (packTaken) {
        char why[200];
        g64_pack_free(&pack);
        packTaken = 0;
        if (ownPackDir[0])
            load_own_pack(why, sizeof why);
    }
    editorFlags = localOnly = inviteState = sessionPack = 0;
    inviteRelay[0] = 0;
    forge_reset();
    forgeInstance = -1;
    failed = 0;
    status[0] = 0;
    me = players = 0;
    lastPrinted = 0;
    memset(dropped, 0, sizeof dropped);
    memset(seenEpoch, 0, sizeof seenEpoch);
    memset(inNoted, 0, sizeof inNoted);
    memset(kickNoted, 0, sizeof kickNoted);
    seenPresent = 0;
    localCount = 0;
    chatCount = 0;
    scriptLine[0] = 0;
    pauseOpen = pauseSelection = pauseQuit = actionFrames = action = 0;
    leaveAsk = leaveSelection = 0;
    actionInstance = -1;
    lastButtons = heldBack = 0;
    lastStickY = 0;
    moveHeld = 0;
    tipLines = tipMore = 0;
    holdsBall = 0;
    zoomUsable = 0;
    memset(tagHave, 0, sizeof tagHave);
    memset(before, 0, sizeof before);
    memset(offset, 0, sizeof offset);
    memset(haveBefore, 0, sizeof haveBefore);
    corrected = 0;
    smoothGame = NULL;
    memset(&cheatView, 0, sizeof cheatView);
    startLevel = -1;
    startAlone = 0;
    testHashDone = 0;
    levelGeneration++;
    engine = NULL;
}
