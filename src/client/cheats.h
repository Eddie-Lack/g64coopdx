/* Cheats in the online game (docs/playing-online.md, "Cheats"): the messages and the session events. Pure functions:
 * no game, no network. The fuzz target (tests/fuzz/cheats_fuzz.c) feeds them random bytes.
 *
 * A player asks the host for a cheat with a request. The host decides by the sender's player number, which the
 * session gives (never by a field of the message): the host itself may always, the others while the host lets
 * everyone. The host then puts the change into each game it concerns as a session event on a confirmed frame
 * (instances.c). Every machine makes it in the same frame, and a player who joins later runs it from the log.
 *
 * Messages (the payload of a session game message), all numbers little-endian:
 *   cheat     0x08, number (u8, 1 to 255), op (u8), target (u8: a player, or 0xFF for everyone), a (u8), b (u8)
 *                                                                                      player to host
 *   cheatack  0x09, number (u8): the host has the request with that number             host to player
 * A player sends a request again until its acknowledgment comes, and then the next one. The host takes a request
 * once: one whose number is the player's last is only acknowledged again.
 *
 * A request's op, and its a and b:
 *   G64_CHEAT_SET         a cheat of the game's list (a, 0 to 25) on or off (b, 0 or 1). INFINITE LIVES, INFINITE
 *                         ENERGY, OPEN PORTALS and OPEN LEVELS hold for the whole session. ALL CHEATS OFF! also ends
 *                         those. The others are for the game the target is in: the sender's own game for everyone.
 *   G64_CHEAT_SEND        the target goes to a level (a, 0 to 41, or G64_CHEAT_HUB for the hub's newest stage).
 *                         Everyone means every player of the session.
 *   G64_CHEAT_HEALTH      full health for the target. Everyone means everyone in the sender's game.
 *   G64_CHEAT_CHECKPOINT  the target goes back to their last checkpoint. Everyone as for the health.
 *   G64_CHEAT_OPEN        every player may use the cheats (a, 0 or 1). Only the host may send it.
 *
 * The session event (rb_event): 0x06, op (u8), players (u16: a bit for each player it is for), a (u8), b (u8),
 * mask (u32).
 *   G64_CHEAT_STATE       the session's state: the held cheats (mask) and whether everyone may use the cheats (a)
 *   G64_CHEAT_SET         cheat a to b, for the players
 *   G64_CHEAT_SEND        the players leave for level a of world b
 *   G64_CHEAT_HEALTH, G64_CHEAT_CHECKPOINT   for the players
 * Every field is checked before use. */
#ifndef G64_CHEATS_H
#define G64_CHEATS_H

#include <stddef.h>
#include <stdint.h>

#define G64_IMSG_CHEAT 0x08
#define G64_IMSG_CHEATACK 0x09
#define G64_EVENT_CHEAT 0x06

#define G64_CHEAT_STATE 1
#define G64_CHEAT_SET 2
#define G64_CHEAT_SEND 3
#define G64_CHEAT_HEALTH 4
#define G64_CHEAT_CHECKPOINT 5
#define G64_CHEAT_OPEN 6

/* The cheats of the game's list, and the ones that hold for the session (weemitt's g64cheats.h). */
#define G64_CHEAT_COUNT 26
#define G64_CHEAT_HELD ((1u << 3) | (1u << 6) | (1u << 24) | (1u << 25))
#define G64_CHEAT_ALL_OFF 22
/* The levels a player may be sent to: 0 to 41. */
#define G64_CHEAT_LEVELS 42
#define G64_CHEAT_HUB 0xFE
#define G64_CHEAT_EVERYONE 0xFF

#define G64_CHEAT_MSG_SIZE 6
#define G64_CHEAT_ACK_SIZE 2
#define G64_CHEAT_EVENT_SIZE 10

typedef struct {
    uint8_t number, op, target, a, b;
} g64_cheat_msg;

typedef struct {
    uint8_t op, a, b;
    uint16_t players;
    uint32_t mask;
} g64_cheat_event;

/* Each parser returns 0, or -1 for a malformed message. A writer returns the bytes written. */
int g64_parse_cheat(const uint8_t *d, size_t len, g64_cheat_msg *out);
size_t g64_write_cheat(uint8_t *d, const g64_cheat_msg *m);
int g64_parse_cheat_ack(const uint8_t *d, size_t len, uint8_t *number);
size_t g64_write_cheat_ack(uint8_t *d, uint8_t number);
int g64_parse_cheat_event(const uint8_t *d, size_t len, g64_cheat_event *out);
size_t g64_write_cheat_event(uint8_t *d, const g64_cheat_event *e);
/* 1 when player from may make the request: the host (player 0) always; another player while open is 1, except for
   G64_CHEAT_OPEN. */
int g64_cheat_allowed(int from, int open, const g64_cheat_msg *m);

/* The cheat events that wait for a frame of one game, oldest first, each with the player who asked for it. A player
   has at most G64_CHEAT_PER_PLAYER events in it at a time: one player's requests leave room for everyone else's.
   The host doesn't acknowledge a request that finds no room, and the player's program sends it again. */
#define G64_CHEAT_QUEUE 32
#define G64_CHEAT_PER_PLAYER 2
typedef struct {
    g64_cheat_event e[G64_CHEAT_QUEUE];
    uint8_t from[G64_CHEAT_QUEUE];
    int count;
} g64_cheat_queue;
/* 1 when player from (0 to 15) may add an event now. */
int g64_cheat_queue_room(const g64_cheat_queue *q, int from);
/* Adds an event of player from. Returns 0, or -1 when there is no room for it. */
int g64_cheat_queue_push(g64_cheat_queue *q, int from, const g64_cheat_event *e);
/* Takes the oldest event out. Returns 0, or -1 when the queue is empty. */
int g64_cheat_queue_pop(g64_cheat_queue *q, g64_cheat_event *out);

#endif
