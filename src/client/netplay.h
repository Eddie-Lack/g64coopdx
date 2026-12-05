/* The online mode of the window program (weemitt's studio build at 64 bits): the session, the instances, the
 * rollback core and the game, put together. weemitt/src/port/platform.c calls these functions.
 *
 * One player hosts; the others join by room code or by address. The game starts when everyone is in, or when the host
 * starts it with the players who are in (netplay_start_now, netplay_set_start_alone). Others then join the running
 * game while it has places. Player 0 is the host, and each joiner controls the glove the host gave it. Each level
 * that has players in it is its own game, an instance (instances.h): a machine runs the one its player is in, and the
 * host runs a copy of every one. */
#ifndef G64_NETPLAY_H
#define G64_NETPLAY_H

#include <stddef.h>
#include <stdint.h>

#include "../net/udp.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The lobby's relay, which carries the game for players who join by room code. */
#define NET_RELAY_DEFAULT "g64coopdx-lobby.fly.dev:27065"
/* The letters and digits of a room code (src/net/udp.h's NET_ROOM_CODE). */
#define NETPLAY_ROOM_CODE 6

typedef struct Engine Engine;

/* Connects before the game starts and waits (printing progress on standard output) until it starts; then gives the
 * level and the number of players. Returns 0, or -1 with a message in err. The ways to connect:
 *   relay set, room NULL: host through the relay at relay (HOST[:PORT]); it prints the room's code
 *   relay set, room set: join the room with that code through the relay
 *   relay NULL, join NULL: host directly on UDP port hostPort (the host forwards that port)
 *   relay NULL, join set: join the host at join (HOST[:PORT]) directly
 * A host confirms each frame deadline frames after its own clock (0: 5 frames, 250 ms). While it waits it calls the
 * hook of netplay_set_wait_hook, if there is one: when that returns nonzero, it stops and returns NETPLAY_GAVE_UP. */
#define NETPLAY_GAVE_UP (-2)
void netplay_set_wait_hook(int (*hook)(void));
int netplay_connect(const char *join, int hostPort, const char *relay, const char *room, int players, int deadline,
                    const uint8_t *rom, size_t romSize, int *level, int *outPlayers, char *err, size_t errSize);
/* The same, one step at a time, for a window that keeps drawing while it waits: netplay_start, then netplay_poll
 * each frame until it returns 1 (the game starts: netplay_level and netplay_players say how) or -1 (netplay_error
 * says why). netplay_cancel stops at any point. Returns of netplay_start: 0, or -1 with a message in err. */
int netplay_start(const char *join, int hostPort, const char *relay, const char *room, int players, int deadline,
                  const uint8_t *rom, size_t romSize, char *err, size_t errSize);
int netplay_poll(void);
/* Stops connecting, or leaves the game. The other players are told at once (session.h, "bye"). */
void netplay_cancel(void);
/* Ends an online game that netplay_begin started, and everything it made: the session, the games, the states, the pack's
   ROM in the engine, the sound. The program goes back to the start screen after it, and the next game starts as the
   first one did. The player's own choices stay. */
void netplay_end(void);
/* While connecting: a line for the player, the room's code once the relay has given one ("" before), and how many
 * players are in (on the host). */
const char *netplay_wait_status(void);
/* The ping of open game i of the list (netplay_room): the host's round trip through the relay and this machine's,
 * in ms, or 0 before the relay has measured the host. */
int netplay_room_ping(int i);
const char *netplay_room_code(void);
int netplay_joined(void);
int netplay_is_host(void);
const char *netplay_error(void);
int netplay_level(void);
int netplay_players(void);
/* 1 once the game has started: netplay_poll has returned 1, also inside netplay_connect. netplay_cancel sets it back
 * to 0. */
int netplay_active(void);
/* The reason after a failure without the program's name, for the picture and the menu. */
const char *netplay_failure(void);
/* The host's option: the game's normal ball controls (1) or the easy ones (0, the default). Call it before
 * netplay_start. Every machine plays with the host's choice: netplay_normal_ball gives it after the start. */
void netplay_set_normal_ball(int on);
int netplay_normal_ball(void);
/* The host's option: a glove may take any free ball (1), or only its own (0, the default). A ball that is lost
 * kills its real owner either way. Call it before netplay_start; netplay_any_ball gives it after the start. */
void netplay_set_any_ball(int on);
/* The level pack for the session: a folder with a custom level that takes the place of one of the game's levels
 * (pack.h). Every player of a session must have the same pack. Call it
 * before netplay_start. An empty dir means no pack. Returns 0, or -1 with a message in err. */
int netplay_set_pack(const char *dir, char *err, size_t errSize);
const char *netplay_pack_name(void);
/* The folder of the player's own pack (netplay_set_pack), or "" without one. */
const char *netplay_pack_dir(void);
/* A joiner who lacks the host's pack can download it from the host (session.h). The host sends a pack only when its
 * level file passes the check (levcheck.h) and is not a level of the ROM, and its models.bin, if it has one, passes
 * the bank check and the rules that need the host's ROM (bankcheck.h). The joiner checks the same on its own ROM.
 * netplay_set_pack_cache names the folder that keeps downloaded packs (in DIR/packs). netplay_set_pack_policy says
 * what a joiner does with the host's offer: ask the player (ask 1), take it (yes 1), or end the session with a
 * message (both 0, the default). Call both before netplay_start.
 * While netplay_pack_asking is 1 during netplay_poll, the offer waits. These functions describe it: netplay_offer_name,
 * netplay_offer_size (bytes, all of the pack), netplay_offer_script (1 for a pack with a script) and
 * netplay_offer_models (the bytes of its models.bin, 0 for none). netplay_pack_kept is 1 when this machine has kept
 * that pack from an earlier download. netplay_pack_answer gives the player's answer. A downloaded pack is used only
 * when it reads as a pack, passes the check, and has the id the host named. */
void netplay_set_pack_cache(const char *dir);
void netplay_set_pack_policy(int ask, int yes);
int netplay_pack_asking(void);
int netplay_pack_kept(void);
const char *netplay_offer_name(void);
size_t netplay_offer_size(void);
int netplay_offer_script(void);
size_t netplay_offer_models(void);
void netplay_pack_answer(int yes);
int netplay_pack_level(void);
/* 1 when the loaded pack's level is made from one of the ROM's own levels, as a Forge save of a level of the game
 * is. Such a pack holds game data: it plays on this machine and is never sent to another player. */
int netplay_pack_local(const unsigned char *rom, unsigned long romSize);
/* MODS's CHECK: the checks a host runs on its pack before it offers it, on the pack in dir, with the player's ROM:
 * the files and the bank check of models.bin, the level file's structure, its object ids against the level's banks,
 * the retail banks' sprites, and the rules of models.bin that need the ROM. The chosen pack doesn't change. Returns
 * 0 with "OK" in what, or -1 with the failed check's short name in what (FILES, SCRIPT, LEVEL FILE, OBJECTS, SPRITES,
 * MODELS or ROM) and the reason in err. */
int netplay_check_pack(const char *dir, const unsigned char *rom, unsigned long romSize, char *what, size_t whatSize,
                       char *err, size_t errSize);
/* 1 when the pack in dir holds game data (a copy of a level of the ROM, or a level made from one), 0 when it doesn't,
 * -1 when it doesn't load. */
int netplay_pack_game_data(const char *dir, const unsigned char *rom, unsigned long romSize);
/* The host's choice that players may go to different worlds. Without it the session is in one world at a time: a
 * portal from the hub to another world is shut while players are in a world, and opens when everyone is in the
 * hub. Call it before netplay_start; netplay_any_world gives it after the start. */
void netplay_set_any_world(int on);
int netplay_any_world(void);
int netplay_host_any_world(void);
int netplay_any_ball(void);
int netplay_host_any_ball(void);
/* This player's glove and ball colors: G64_COLOR_SET (session.h) plus 0xRRGGBB, or 0 for the color of their player
 * number. Call it before netplay_start. After the start, netplay_apply_colors gives every player's colors to the game
 * (netplay_begin calls it after power-on). */
void netplay_set_colors(uint32_t glove, uint32_t ball);
void netplay_apply_colors(void);
/* The local player's input delay in frames (0 to 8; the default is 1): an input is for the frame that many frames
 * later and reaches the others sooner, so they predict less. Call it before netplay_begin. */
void netplay_set_input_delay(int frames);
/* The player's own sound volumes, in percent: the master volume, the songs and the effects (Settings). Call it each
 * window frame; only changes reach the sound player. */
void netplay_set_volumes(int master, int music, int effects);
/* Solo's sound, as an online game's: the reader follows solo's game as player 0. netplay_solo_sound_begin goes after
 * solo's power-on and before the game's first frame; from there the game records its sound. netplay_solo_sound_frame
 * goes once per window frame, with the player's volumes. netplay_end stops it. */
void netplay_solo_sound_begin(void);
void netplay_solo_sound_frame(int master, int music, int effects);
int netplay_input_delay(void);
/* The host's own choice of ball controls before it hosts (netplay_set_normal_ball). */
int netplay_host_normal_ball(void);
/* After power-on (port_game_boot) with the engine attached: saves that state, from which every level is built, and
 * builds the first level. */
int netplay_begin(Engine *e, char *err, size_t errSize);
/* One game frame (20 a second in a level): sends the local controller, runs the host's instances and the local
 * game, and gives the display-list tasks of the local game's newest frame (weemitt's PortFrameTask), drawn from the
 * local player's view. Returns their count: 0 while the player moves to another level, -1 when the session failed.
 * The tasks point into the game's memory, and the game keeps that view's state until the next call, which puts the
 * game back first. The window can draw the tasks again until then. */
int netplay_frame(uint16_t buttons, int8_t stickX, int8_t stickY, void *tasks, int max);
/* Each player's own pause menu (it doesn't stop the game). Start opens it in netplay_frame; netplay_pause_toggle
 * opens or closes it. The window draws it from these. netplay_pause_pick does what item i does without the menu (the
 * window's Esc menu offers the same choices to the mouse). netplay_quit_requested is 1 after the player chose to
 * leave the online game. */
void netplay_pause_toggle(void);
void netplay_pause_pick(int item);
int netplay_pause_open(void);
/* 1 when this player's glove held the ball in the frame drawn last (the mouse's clicks, weemitt's mouselook.h). */
int netplay_holds_ball(void);
/* This player's camera zoom step in the frame drawn last, and the three steps from the nearest to the farthest.
   Returns 1 when C-down steps the zoom now (the mouse's wheel, weemitt's mouselook.h). */
int netplay_camera_zoom(int *step, int order[3]);
int netplay_pause_selection(void);
int netplay_pause_items(void);
const char *netplay_pause_item(int i);
int netplay_quit_requested(void);
/* The question before leaving, the same for the host and the joiners. */
const char *netplay_leave_question(void);
/* The free camera of this machine (freecam.h): on or off, and the mouse's up and down the other way round. */
void netplay_set_free_camera(int on, int invertY);
/* Mouse motion for the free camera. Returns 1 when the free camera stood in for the game's in the last view and took
 * it: the mouse then presses no C button. */
int netplay_free_camera_motion(int dx, int dy, int sensitivity);
/* The tip that the local player reads, as of the last netplay_frame: the number of lines on its page (0 when the
 * player reads none), each line, and 1 when another page follows. The game holds the reader and takes their A. */
int netplay_tip_lines(void);
const char *netplay_tip_line(int i);
int netplay_tip_more(void);
/* The host's choice, before netplay_start: put the room on the relay's list (1), with a title of up to 32
 * characters, for players of the same build to find; or keep it to the room code (0, the default). The room stays
 * on the list while it has a free place, also after the game starts. */
void netplay_set_public(int on, const char *title);
int netplay_public(void);
const char *netplay_public_title(void);
/* The relay's list of rooms, for the start screen. Call netplay_rooms_refresh every frame while the list shows: it
 * asks the relay at most once a second. netplay_rooms_count is -1 until the relay has answered. netplay_rooms_close
 * ends it. */
void netplay_rooms_refresh(const char *relay);
int netplay_rooms_count(void);
const net_room *netplay_room(int i);
void netplay_rooms_close(void);
/* This player's name, up to 16 printable characters. Call netplay_set_name before netplay_start. */
void netplay_set_name(const char *name);
const char *netplay_name(void);
/* 1 once netplay_set_name was called (the --name option, or the start screen). */
int netplay_name_chosen(void);
/* The players of the session (netplay_players gives how many): this machine's number, each one's name ("" when not known: before the start
 * only the host knows the names), and on the host 1 for a player who is gone. netplay_kick removes player p (the
 * host only). */
int netplay_me(void);
const char *netplay_player_name(int p);
/* Player p's name as the program shows it: the name they typed, or "Player N" with their number (N from 1). */
const char *netplay_display_name(int p);
/* The other players of the last online game, by the names they had at its end (netplay_end): how many, and each one's
   name. Empty before the first game. */
int netplay_last_count(void);
const char *netplay_last_name(int i);
/* While a game waits for its players: the names of those who are in. A host knows every name, a joiner only its own.
   Returns how many it put in names. */
int netplay_wait_roster(const char **names, int max);
/* 1 when player p is in the game now. Places of the game that nobody has taken, and players who left, are not. */
int netplay_player_present(int p);
/* The host starts the game now, with the players who are in; others join the running game while it has places.
 * netplay_set_start_alone(1) does it as soon as the host's room is ready. */
void netplay_start_now(void);
void netplay_set_start_alone(int on);
/* The level editor (docs/playing-online.md, "Level editor"): a game on this machine with no network port and no
 * input delay, started at once with this player alone, with edit mode on (the host's flag G64_FLAG_EDIT). canvas 1
 * plays the canvas (canvas.h) and ignores level. With packDir, the game plays that pack in its level, and the
 * player's own pack comes back after the game. relay is where netplay_invite opens a room later. Then netplay_poll
 * as after netplay_start. Returns 0, or -1 with a message in err. */
int netplay_start_editor(int level, int canvas, const char *packDir, const char *relay, const unsigned char *rom,
                         size_t romSize, char *err, size_t errSize);
/* Singleplayer's tools: a game on this machine alone, as the level editor's (no network port, no input delay, nobody
 * else), without edit mode. A death takes no life and an exit has no end screen, as online.
 *   NETPLAY_SINGLE_LEVELS  LEVEL SELECT: save file slot's progress, at level. No cheats: the host refuses them.
 *   NETPLAY_SINGLE_CHEATS  CHEATS: the same, and the Cheats window may be used.
 *   NETPLAY_SINGLE_PACK    LOAD PACK: the pack in packDir, at its level. slot is not used, and no save file is read
 *                          or written.
 * In the first two the session starts with the file's progress, and its progress goes back into the file after each
 * exit and at the game's end (soloslots.h). Then netplay_poll as after netplay_start. Returns 0, or -1 with a message
 * in err. */
enum { NETPLAY_SINGLE_LEVELS = 1, NETPLAY_SINGLE_CHEATS, NETPLAY_SINGLE_PACK };
int netplay_start_single(int mode, int slot, int level, const char *packDir, const unsigned char *rom, size_t romSize,
                         char *err, size_t errSize);
/* The mode of the game that runs or starts now, or 0. */
int netplay_single(void);
/* 0 when nobody may use cheats in this game (LEVEL SELECT). */
int netplay_cheats_offered(void);
/* Solo's six save files, as Singleplayer's LEVEL SELECT lists them: whether each has a game, its name, and its
 * number of levels done (0 to 30). File 2 is CHOSIS, always. */
#define NETPLAY_SAVE_FILES 6
typedef struct {
    int used;
    char name[8];
    int levels;
} netplay_save_file;
int netplay_save_files(netplay_save_file out[NETPLAY_SAVE_FILES]);
/* After the start: 1 in the level editor's game (edit mode may be used), and 1 on its canvas. */
int netplay_editor(void);
int netplay_canvas(void);
/* The level editor's invite: opens the game to friends through a room on the relay. netplay_can_invite says whether
 * it may (the host, alone so far, with a relay, and a pack that may travel). netplay_inviting: 0 not asked, 1 waiting
 * for the relay, 2 open (netplay_room_code has the code), -1 failed. */
int netplay_can_invite(void);
void netplay_invite(void);
int netplay_inviting(void);
int netplay_player_gone(int p);
void netplay_kick(int p);
/* Chat. netplay_chat_send sends a line (up to 80 characters) to every other player. The latest lines, oldest first,
 * each with its sender's name, and the milliseconds since it came. Notices (a player left) are lines too. */
void netplay_chat_send(const char *text);
/* The line of text that a level pack's script shows to this player now, or an empty text (docs/scripts.md). */
const char *netplay_script_line(void);
int netplay_chat_count(void);
const char *netplay_chat_line(int i);
unsigned netplay_chat_age(int i);
/* This program's build id: the commit it was built from, or "dev". Only players with the same build can play
 * together. */
const char *netplay_build(void);
/* A line for the window's title: the player number, the level, the frames ahead of the confirmed ones, desyncs. */
const char *netplay_status(void);
/* 1 when the session has failed (the player was removed, or the host is gone); netplay_status says why. The
 * picture then stays on the last frame, with the reason in it. */
int netplay_failed(void);
/* The level player p is in (0 to 47), for the list of players, or -1 when it isn't known. */
int netplay_player_level(int p);
/* A level's name, as g64pack levels lists it ("" for another number). */
const char *netplay_level_name(int level);
/* Cheats (cheats.h). The host may use them. Others may when the host lets everyone. netplay_cheats gives what the
 * window shows, from the local game's newest frame: 1 for the host, 1 when this player may use cheats, 1 when the
 * host lets everyone, the cheats of the game's list that are on for this player (a bit for each), and the ones held
 * for the whole session. A spell is each player's own: player_on has each player's. netplay_cheat_name gives a cheat's name in the game's list (0 to NETPLAY_CHEATS - 1).
 * Each of the other functions asks the host. target is a player, or -1 for everyone. netplay_cheat_send takes a
 * level from 0 to 41, or -1 for the hub. */
#define NETPLAY_CHEATS 26
typedef struct {
    int host, allowed, open;
    unsigned on, held;
    /* The players in this player's game (a bit for each), the cheats that are on for each of them, and the cheats
     * that can go on for each of them now: the game refuses some in some levels, and a spell waits for the level's
     * opening. */
    unsigned here, player_on[16], player_usable[16];
} netplay_cheat_view;
const netplay_cheat_view *netplay_cheats(void);
const char *netplay_cheat_name(int num);
void netplay_cheat_set(int num, int on, int target);
void netplay_cheat_send(int target, int level);
void netplay_cheat_health(int target);
void netplay_cheat_checkpoint(int target);
void netplay_cheat_open(int on);
/* The player's choice: draw each other player's name over their glove (1, the default) or not. It changes only the
 * picture. */
void netplay_set_name_tags(int on);
int netplay_name_tags(void);
/* Where to draw player p's name over the picture, as of the last netplay_frame: 1 and the place over their glove,
 * in the game's world, when p is another player in this player's level. Only the picture uses it. */
int netplay_tag(int p, float *x, float *y, float *z);
/* The level the host starts one game in, before netplay_start (a pack's test, --try-pack). -1 takes it back: the
 * game then starts in the host's level. */
void netplay_set_start_level(int level);
/* The host's choice of the level the game starts in (HOST GAME's LEVEL bar, --start-level): one of the playable
 * levels, 0 to NETPLAY_HOST_LEVELS - 1. The default is 0, the hub's first stage. Every player starts there, and a
 * player who joins later comes into it. Call it before netplay_start. */
#define NETPLAY_HOST_LEVELS 42
void netplay_set_host_level(int level);
int netplay_host_level(void);

/* ---- The Forge's edit mode (forge.h, editcam.h, docs/playing-online.md, "Forge").
 *
 * netplay_forge_toggle switches this player between playing and editing. The window gives the edit mode's controls
 * with netplay_forge_input, as often as it likes: pressed buttons and the mouse's motion add up until the next
 * netplay_frame uses them. The panel reads netplay_forge_panel and acts through the netplay_forge_set functions. */
enum {
    NETPLAY_FORGE_PICK = 1 << 0,    /* pick the aimed object, or drop the picked one when none is aimed at */
    NETPLAY_FORGE_DROP = 1 << 1,
    NETPLAY_FORGE_SNAP = 1 << 2,    /* the picked object's next snap */
    NETPLAY_FORGE_RESET = 1 << 3,   /* the picked object's turn back to none */
    NETPLAY_FORGE_UNDO = 1 << 4,
    NETPLAY_FORGE_REDO = 1 << 5,
    NETPLAY_FORGE_SPEED = 1 << 6,   /* the next speed step */
    NETPLAY_FORGE_SLOWER = 1 << 7,
    NETPLAY_FORGE_LEFT = 1 << 8,    /* turn the picked object left, right: a step for each press with a snap */
    NETPLAY_FORGE_RIGHT = 1 << 9,
    NETPLAY_FORGE_PALETTE = 1 << 10, /* open or close the palette */
    NETPLAY_FORGE_ADD = 1 << 11,     /* add the palette's chosen thing: beside the picked object, or ahead */
    NETPLAY_FORGE_COPY = 1 << 12,    /* add a copy of the picked object beside it */
    NETPLAY_FORGE_DELETE = 1 << 13,  /* delete the picked object */
    NETPLAY_FORGE_LOCK = 1 << 14,    /* lock the picked object, or unlock it */
    NETPLAY_FORGE_SAVE = 1 << 15,    /* save the level as a pack */
    NETPLAY_FORGE_NEXT = 1 << 16,    /* the palette's next choice, and the one before */
    NETPLAY_FORGE_PREV = 1 << 17,
    NETPLAY_FORGE_KIND_NEXT = 1 << 18, /* the palette's next kind, and the one before */
    NETPLAY_FORGE_KIND_PREV = 1 << 19,
    NETPLAY_FORGE_CLOSE = 1 << 20      /* close the palette */
};
typedef struct {
    float moveX, moveY;   /* the left stick or the keys: right and ahead, -1 to 1 */
    float lookX, lookY;   /* the right stick: right and up, -1 to 1 */
    float rise;           /* the fly camera up (1) or down (-1) */
    float lift;           /* the picked object up (1) or down (-1) */
    float zoom;           /* the orbit farther (1) or nearer (-1); the wheel adds whole steps */
    int mouseX, mouseY;   /* the mouse's motion while it turns the camera */
    unsigned pressed;     /* NETPLAY_FORGE_ buttons that went down */
    unsigned held;        /* NETPLAY_FORGE_LEFT and NETPLAY_FORGE_RIGHT while they are down */
    int aimMouse;         /* the pick aims at aimX, aimY (the mouse) and not at the picture's middle */
    float aimX, aimY;     /* as fractions of the window */
    float aspect;         /* the window's width over its height */
    int dragX, dragY;     /* the mouse's motion while the left button is held, in thousandths of the window's height */
    int sensitivity, invertY;
    float saveHold;       /* how far the pad's hold for Save has come, 0 to 1 */
} netplay_forge_controls;
/* A mark over each object that can be picked, near enough to the edit camera. */
#define NETPLAY_FORGE_MARKS 192
typedef struct {
    float at[3];
    float radius;
    unsigned char kind, locked;
    unsigned char padlock; /* a player locked it */
} netplay_forge_mark;
/* One thing the palette offers. */
#define NETPLAY_FORGE_CHOICES 512
typedef struct {
    char name[24];
    unsigned char fits; /* the game would add it now */
    unsigned char size; /* a platform's size class, 0 to 3 */
    unsigned char level; /* one of the level's own platforms uses the model */
} netplay_forge_choice;
/* The button that a refusal belongs to. */
enum { NETPLAY_FORGE_NO_BUTTON, NETPLAY_FORGE_AT_ADD, NETPLAY_FORGE_AT_COPY, NETPLAY_FORGE_AT_DELETE, NETPLAY_FORGE_AT_LOCK };
typedef struct {
    int active;         /* this player edits */
    int waiting;        /* this player wants to edit, and the game doesn't let them yet */
    int picked;         /* an object is picked */
    int locked;         /* it can't be moved */
    int turnable;
    int kind;           /* 0 platform, 1 enemy, 2 garib, 3 pick-up */
    char name[24];
    float pos[3];       /* its anchor, as the edits set it */
    float yaw;          /* in degrees, 0 to 360 */
    int snap;           /* in degrees; 0 is off */
    float speed;        /* the speed step's factor */
    int undo, redo;     /* steps that can be undone, and done again */
    int refused;        /* 1 for two seconds after an undo or redo that the host refused */
    int busy;           /* an edit waits for the host */
    int aimMouse;       /* the pick aims at the mouse, not at the picture's middle */
    int haveAim, havePicked; /* the rings: the aimed object's place and size, and the picked one's */
    float aim[3], aimRadius, pickedAt[3], pickedRadius;
    float pickedFront[3]; /* a point ahead of the picked object, in the way it faces, when it can turn */
    int haveFront;
    int haveRefused;     /* for two seconds after a refused undo or redo: the object's place and size */
    float refusedAt[3], refusedRadius;
    int missedPick;      /* for half a second after a pick that found nothing: where in the window, as fractions */
    float missX, missY;
    float right[3];      /* the edit camera's right, for the size of a ring in the picture */
    int padlock;         /* a player locked the picked object: nobody changes it until it is unlocked */
    int deletable;       /* the picked object can be deleted */
    int copyable;        /* a copy of it can be added now */
    int editRefused;     /* for two seconds after an add, a copy, a delete or a lock that wasn't carried out: its
                            button (NETPLAY_FORGE_AT_ADD and the others), else 0 */
    int palette;         /* the palette is open */
    int paletteKind;     /* the kind it shows: 0 platform, 1 enemy, 2 garib, 3 pick-up */
    int paletteChoice;   /* the chosen row */
    int paletteCount;
    const netplay_forge_choice *choices;
    int saved;           /* for two seconds after a save: 1 the pack was written, -1 it wasn't */
    char saveName[33];   /* the pack's name for the next save */
    int saveExists;      /* a saved pack has this name: a save writes over it */
    float saveHold;      /* how far the pad's hold for Save has come, 0 to 1 */
    int marks;
    netplay_forge_mark mark[NETPLAY_FORGE_MARKS];
} netplay_forge_view;
void netplay_forge_toggle(void);
int netplay_forge_active(void);
/* 1 while this player wants to edit and the game doesn't let them yet (the level's opening, a death). */
int netplay_forge_waiting(void);
void netplay_forge_input(const netplay_forge_controls *in);
const netplay_forge_view *netplay_forge_panel(void);
/* From the panel: the picked object to a place, to a turn in degrees, its snap in degrees. */
void netplay_forge_set_place(float x, float y, float z);
void netplay_forge_set_yaw(float degrees);
void netplay_forge_set_snap(int degrees);
/* A press of NETPLAY_FORGE_ buttons from the panel. */
void netplay_forge_press(unsigned buttons);
/* From the panel: the palette's kind and row, and the name of the pack that a save writes (1 to 32 printable ASCII
   characters; another name is not taken). */
void netplay_forge_palette_choose(int kind, int row);
/* The Forge's back sides: the panel's choice (on at first, kept while the program runs), and whether the frame drawn
   last is an edit view with it on. Only the picture changes: faces that the game culls from behind show see-through
   (weemitt's gfx_set_back_faces). Play mode never has them. */
void netplay_forge_set_back_sides(int on);
int netplay_forge_back_sides(void);
int netplay_forge_back_faces(void);
void netplay_forge_set_save_name(const char *name);

#ifdef __cplusplus
}
#endif

#endif
