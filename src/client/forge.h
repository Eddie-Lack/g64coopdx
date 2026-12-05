/* The Forge's edits on the network (docs/forge-stage1.md of the Forge's repository). Pure functions and plain
 * state: no game, no network, no clock. tests/net/forge_test.c tests them, and tests/fuzz/forge_fuzz.c feeds them
 * random bytes.
 *
 * A player in edit mode changes the level through edits. The player's machine sends each edit to the host (forge).
 * The host checks it and puts it on a confirmed frame of the player's instance as a session event. Every machine
 * applies the event at that frame (weemitt's g64forge.h). The host then tells the player what the game did
 * (forgeack). A player has one edit on its way at a time: the next one goes out when the acknowledgment is in.
 *
 * Messages (the payload of a session game message, beside those of instances.h), all numbers little-endian:
 *   forge     0x06, instance (u8), seq (u16), op (u8), flags (u8: bit 0 undo or redo), expect (u16: the object's
 *             version an undo or redo was made against, else 0), then by op:
 *               1 enter  nothing                          8 bytes in all
 *               2 leave  x, y, z (f32)                    20
 *               3 move   ref (u16), x, y, z (f32)         22
 *               4 turn   ref (u16), qy, qw, yaw (f32)     22
 *               5 add    what (u16), x, y, z (f32)        22
 *               6 delete, 7 restore, 8 lock, 9 unlock: ref (u16)   10   player to host
 *   forgeack  0x07, instance (u8), seq (u16), result (u8), version (u16), ref (u16: the object an add made)
 *                                                                              host to player
 * The session event on a confirmed frame (beside those of imsg.h):
 *   forge     0x05, op in the high 4 bits and the player in the low 4 (u8), then the op's fields as above
 * Every float must be a finite number. Places are within G64_FORGE_COORD on each axis. A turn's qy and qw are a
 * quaternion's y and w of length 1, and yaw is within a full turn. An add's what names the kind in its top 4 bits
 * and, in the low 12, the place in the level's object banks (a platform) or the type (the other kinds); the game
 * checks it again (weemitt's g64forge.h). A deleted object keeps its ref: restore brings the same object back.
 * An undo or redo is a move, a turn, a delete or a restore with the undo flag. */
#ifndef G64_FORGE_H
#define G64_FORGE_H

#include <stddef.h>
#include <stdint.h>

#define G64_IMSG_FORGE 0x06
#define G64_IMSG_FORGEACK 0x07
#define G64_EVENT_FORGE 0x05

#define G64_FORGE_ENTER 1
#define G64_FORGE_LEAVE 2
#define G64_FORGE_MOVE 3
#define G64_FORGE_TURN 4
#define G64_FORGE_ADD 5
#define G64_FORGE_DELETE 6
#define G64_FORGE_RESTORE 7
#define G64_FORGE_LOCK 8
#define G64_FORGE_UNLOCK 9

#define G64_FORGE_UNDO 0x01
#define G64_FORGE_COORD 100000.0f
#define G64_FORGE_KINDS 4
#define G64_FORGE_INDEXES 4096
/* A ref that names no object: its kind is none of the four. */
#define G64_FORGE_NO_REF 0xFFFF
#define G64_FORGE_MSG_MAX 22
#define G64_FORGE_ACK_SIZE 9
#define G64_FORGE_EVENT_MAX 16

/* The acknowledgment's results. */
#define G64_FORGE_DONE 0
#define G64_FORGE_CHANGED 1 /* an undo or redo of an object that was changed since */
#define G64_FORGE_REFUSED 2 /* the host does not take the edit */
#define G64_FORGE_NOTHING 3 /* the game did nothing: the object or the player wasn't in a state for it */

/* One edit. v holds the op's three numbers: a place, or qy, qw and yaw. */
typedef struct {
    uint8_t op;
    uint8_t player;
    uint16_t ref;
    float v[3];
} g64_forge_edit;

typedef struct {
    uint8_t instance;
    uint16_t seq;
    uint8_t flags;
    uint16_t expect;
    g64_forge_edit edit; /* its player is 0 in a message: the host knows the sender */
} g64_forge_msg;

typedef struct {
    uint8_t instance;
    uint16_t seq;
    uint8_t result;
    uint16_t version;
    uint16_t ref; /* the object that an add made, else 0 */
} g64_forge_ack;

/* 1 when every field of an edit is in range. */
int g64_forge_edit_valid(const g64_forge_edit *e);
/* The parsers return 0, or -1 for a malformed message, and then change nothing. The writers return the size. */
int g64_parse_forge(const uint8_t *d, size_t len, g64_forge_msg *out);
size_t g64_write_forge(uint8_t *d, const g64_forge_msg *m);
int g64_parse_forge_ack(const uint8_t *d, size_t len, g64_forge_ack *out);
size_t g64_write_forge_ack(uint8_t *d, const g64_forge_ack *a);
int g64_parse_forge_event(const uint8_t *d, size_t len, g64_forge_edit *out);
size_t g64_write_forge_event(uint8_t *d, const g64_forge_edit *e);

/* ---- The host's side: one per instance. It keeps each player's waiting edit and each object's version. */

typedef struct g64_forge_host g64_forge_host;
/* An acknowledgment and the player it goes to. */
typedef struct {
    int to;
    g64_forge_ack ack;
} g64_forge_reply;

g64_forge_host *g64_forge_host_new(uint8_t instance);
void g64_forge_host_free(g64_forge_host *h);
/* A parsed forge message from player from (0 to 15). It is queued, answered at once (reply is set, returns 1), or
   dropped (returns 0). A queued edit is answered later, by g64_forge_host_final. */
int g64_forge_host_receive(g64_forge_host *h, int from, const g64_forge_msg *m, g64_forge_reply *reply);
/* The waiting edit that came first and has no frame yet. Returns 1 and the edit, or 0. The caller puts it on a
   frame and says so with g64_forge_host_placed. */
int g64_forge_host_next(const g64_forge_host *h, g64_forge_edit *out);
void g64_forge_host_placed(g64_forge_host *h, uint32_t frame);
/* The frame is final. ok says whether the game carried its edit out, and made is the ref of the object that an add
   made. Returns 1 and the reply for the player whose edit was on that frame, or 0. */
int g64_forge_host_final(g64_forge_host *h, uint32_t frame, int ok, uint16_t made, g64_forge_reply *reply);
/* A player left the instance: their waiting edit and their seq are forgotten. */
void g64_forge_host_drop(g64_forge_host *h, int player);
uint16_t g64_forge_host_version(const g64_forge_host *h, uint16_t ref);

/* ---- The player's side: the edits to send, and this player's own undo and redo history. */

#define G64_FORGE_HISTORY 64
#define G64_FORGE_WAITING 8
#define G64_FORGE_RESEND 10
/* Sends of one edit before it counts as refused: 600 game frames. The host answers when the edit's frame is final. */
#define G64_FORGE_TRIES 60

typedef struct {
    uint32_t id;
    uint8_t op; /* G64_FORGE_MOVE, G64_FORGE_TURN, G64_FORGE_ADD or G64_FORGE_DELETE */
    uint16_t ref; /* an add's is the object it made, once the host has answered; G64_FORGE_NO_REF before */
    float before[3], after[3];
    uint16_t version; /* the object's version after this player's last edit of the step */
    uint8_t stale;    /* another player changed the object after this step: it can't be undone or done again */
    uint8_t pending;  /* edits of the step that have no acknowledgment yet */
    uint8_t open;     /* a drag goes on: the next edit of the same object joins this step */
} g64_forge_step;

typedef struct {
    g64_forge_msg msg;
    uint32_t step; /* the step the edit belongs to, or 0 */
    uint8_t kind;  /* 0 an edit, 1 an undo, 2 a redo */
} g64_forge_out;

typedef struct {
    uint16_t seq;
    int flying, since, tries;
    g64_forge_out flight;
    g64_forge_out waiting[G64_FORGE_WAITING];
    int waitingCount;
    g64_forge_step undo[G64_FORGE_HISTORY], redo[G64_FORGE_HISTORY];
    int undoCount, redoCount;
    uint32_t nextId;
    /* What the last acknowledgments said, for the caller to read and set back to -1: the result of the last enter,
       leave, undo or redo. */
    int enterResult, leaveResult, undoResult;
    uint16_t undoRef; /* the object of the undo or redo that undoResult answers */
    uint8_t undoKind; /* 1 when undoResult answers an undo, 2 a redo */
    /* The same for the last add, delete, lock or unlock: its result, its op and its object (an add's new one). */
    int editResult;
    uint8_t editOp;
    uint16_t editRef;
    /* Each object's version after this player's last edit of it, and whether there was one. An undo or redo names
       it: the host refuses when another player's edit came after. */
    uint16_t last[G64_FORGE_KINDS * G64_FORGE_INDEXES];
    uint8_t have[G64_FORGE_KINDS * G64_FORGE_INDEXES];
} g64_forge_client;

void g64_forge_client_reset(g64_forge_client *c);
/* Queues entering or leaving edit mode. Return 1, or 0 when there is no room. */
int g64_forge_client_enter(g64_forge_client *c);
int g64_forge_client_leave(g64_forge_client *c, const float at[3]);
/* Queues a move or a turn of an object from before to after. While the step of the same op and object is open, the
   edit joins it, and a waiting edit of the step that has not gone out is replaced. Returns 1, or 0 when there is
   no room. */
int g64_forge_client_edit(g64_forge_client *c, int op, uint16_t ref, const float before[3], const float after[3]);
/* Queues an add of what at a place, a delete of an object, or a lock or unlock. An add and a delete are steps of
   the history: the undo of an add deletes the object, and its redo restores it. Return 1, or 0 when there is no
   room. */
int g64_forge_client_add(g64_forge_client *c, uint16_t what, const float at[3]);
int g64_forge_client_delete(g64_forge_client *c, uint16_t ref);
int g64_forge_client_lock(g64_forge_client *c, uint16_t ref, int on);
/* Ends the open step (the stick is let go, or another object is picked). */
void g64_forge_client_close(g64_forge_client *c);
/* Queues the undo of the newest step, or the redo of the step undone last. Return 1, or 0 when there is none, or
   while an edit of that step or another undo is still on its way. */
int g64_forge_client_undo(g64_forge_client *c);
int g64_forge_client_redo(g64_forge_client *c);
/* Takes the newest step out of the undo history (kind 1) or the redo history (kind 2). An undo or a redo that the
 * game didn't carry out (G64_FORGE_NOTHING) leaves its step there: a lock on the object is one cause, and the step
 * can be tried again once the object is unlocked. The caller, who can read the game, ends a step that no later try
 * would carry out. */
void g64_forge_client_forget(g64_forge_client *c, int kind);
/* 1 while an edit is on its way or waits. */
int g64_forge_client_busy(const g64_forge_client *c);
/* Once per game frame: writes the message to send now into out (G64_FORGE_MSG_MAX bytes) and returns its size, or
   0 for none. instance is the player's instance now. */
size_t g64_forge_client_tick(g64_forge_client *c, uint8_t instance, uint8_t *out);
/* The edit on its way counts as refused: it could not be sent, or the host never answered. */
void g64_forge_client_fail(g64_forge_client *c);
/* An acknowledgment from the host. Returns 1 when it answered the edit on its way. */
int g64_forge_client_ack(g64_forge_client *c, const g64_forge_ack *a);

#endif
