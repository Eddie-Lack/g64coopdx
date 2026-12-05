/* The Forge's edits on the network (forge.h). */
#include "forge.h"

#include <stdlib.h>
#include <string.h>

static void put16(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static uint32_t get16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }

/* A float travels as its 32 bits (IEEE 754), low byte first. */
static void putf(uint8_t *p, float f) {
    uint32_t v;
    memcpy(&v, &f, 4);
    put16(p, v);
    put16(p + 2, v >> 16);
}

static float getf(const uint8_t *p) {
    uint32_t v = get16(p) | get16(p + 2) << 16;
    float f;
    memcpy(&f, &v, 4);
    return f;
}

/* 1 for a number between -limit and limit. NaN and the infinities fail. */
static int within(float v, float limit) { return v >= -limit && v <= limit; }

int g64_forge_edit_valid(const g64_forge_edit *e) {
    if (e->player >= 16)
        return 0;
    switch (e->op) {
    case G64_FORGE_ENTER:
        return e->ref == 0 && e->v[0] == 0 && e->v[1] == 0 && e->v[2] == 0;
    case G64_FORGE_LEAVE:
        return e->ref == 0 && within(e->v[0], G64_FORGE_COORD) && within(e->v[1], G64_FORGE_COORD) &&
               within(e->v[2], G64_FORGE_COORD);
    case G64_FORGE_MOVE:
        return (e->ref >> 12) < G64_FORGE_KINDS && within(e->v[0], G64_FORGE_COORD) &&
               within(e->v[1], G64_FORGE_COORD) && within(e->v[2], G64_FORGE_COORD);
    case G64_FORGE_TURN: {
        float len;
        /* A unit quaternion's parts can come out a float step over 1. */
        if ((e->ref >> 12) >= G64_FORGE_KINDS || !within(e->v[0], 1.0001f) || !within(e->v[1], 1.0001f) ||
            !within(e->v[2], 6.2832f))
            return 0;
        len = e->v[0] * e->v[0] + e->v[1] * e->v[1];
        return len > 0.999f && len < 1.001f;
    }
    case G64_FORGE_ADD:
        return (e->ref >> 12) < G64_FORGE_KINDS && within(e->v[0], G64_FORGE_COORD) &&
               within(e->v[1], G64_FORGE_COORD) && within(e->v[2], G64_FORGE_COORD);
    case G64_FORGE_DELETE:
    case G64_FORGE_RESTORE:
    case G64_FORGE_LOCK:
    case G64_FORGE_UNLOCK:
        return (e->ref >> 12) < G64_FORGE_KINDS && e->v[0] == 0 && e->v[1] == 0 && e->v[2] == 0;
    default:
        return 0;
    }
}

/* 1 for an op with only a ref. */
static int ref_only(int op) { return op >= G64_FORGE_DELETE && op <= G64_FORGE_UNLOCK; }
/* 1 for an op that changes an object's version: one that an undo or a redo can be. */
static int versioned(int op) {
    return op == G64_FORGE_MOVE || op == G64_FORGE_TURN || op == G64_FORGE_DELETE || op == G64_FORGE_RESTORE;
}

/* The bytes of an op's fields. */
static size_t op_size(int op) {
    switch (op) {
    case G64_FORGE_ENTER: return 0;
    case G64_FORGE_LEAVE: return 12;
    case G64_FORGE_MOVE:
    case G64_FORGE_TURN:
    case G64_FORGE_ADD: return 14;
    case G64_FORGE_DELETE:
    case G64_FORGE_RESTORE:
    case G64_FORGE_LOCK:
    case G64_FORGE_UNLOCK: return 2;
    default: return (size_t)-1;
    }
}

static void write_fields(uint8_t *d, const g64_forge_edit *e) {
    if (e->op == G64_FORGE_LEAVE) {
        putf(d, e->v[0]);
        putf(d + 4, e->v[1]);
        putf(d + 8, e->v[2]);
    } else if (e->op == G64_FORGE_MOVE || e->op == G64_FORGE_TURN || e->op == G64_FORGE_ADD) {
        put16(d, e->ref);
        putf(d + 2, e->v[0]);
        putf(d + 6, e->v[1]);
        putf(d + 10, e->v[2]);
    } else if (ref_only(e->op)) {
        put16(d, e->ref);
    }
}

static void read_fields(const uint8_t *d, g64_forge_edit *e) {
    e->ref = 0;
    e->v[0] = e->v[1] = e->v[2] = 0;
    if (e->op == G64_FORGE_LEAVE) {
        e->v[0] = getf(d);
        e->v[1] = getf(d + 4);
        e->v[2] = getf(d + 8);
    } else if (e->op == G64_FORGE_MOVE || e->op == G64_FORGE_TURN || e->op == G64_FORGE_ADD) {
        e->ref = (uint16_t)get16(d);
        e->v[0] = getf(d + 2);
        e->v[1] = getf(d + 6);
        e->v[2] = getf(d + 10);
    } else if (ref_only(e->op)) {
        e->ref = (uint16_t)get16(d);
    }
}

size_t g64_write_forge(uint8_t *d, const g64_forge_msg *m) {
    d[0] = G64_IMSG_FORGE;
    d[1] = m->instance;
    put16(d + 2, m->seq);
    d[4] = m->edit.op;
    d[5] = m->flags;
    put16(d + 6, m->expect);
    write_fields(d + 8, &m->edit);
    return 8 + op_size(m->edit.op);
}

int g64_parse_forge(const uint8_t *d, size_t len, g64_forge_msg *out) {
    g64_forge_msg m;
    if (!d || len < 8 || len > G64_FORGE_MSG_MAX || d[0] != G64_IMSG_FORGE)
        return -1;
    memset(&m, 0, sizeof m);
    m.instance = d[1];
    m.seq = (uint16_t)get16(d + 2);
    m.edit.op = d[4];
    m.flags = d[5];
    m.expect = (uint16_t)get16(d + 6);
    if (op_size(m.edit.op) == (size_t)-1 || len != 8 + op_size(m.edit.op) || (m.flags & ~G64_FORGE_UNDO) != 0)
        return -1;
    /* Only a move, a turn, a delete or a restore can be an undo, and only an undo names a version. */
    if ((m.flags & G64_FORGE_UNDO) ? !versioned(m.edit.op) : m.expect != 0)
        return -1;
    read_fields(d + 8, &m.edit);
    if (!g64_forge_edit_valid(&m.edit))
        return -1;
    *out = m;
    return 0;
}

size_t g64_write_forge_ack(uint8_t *d, const g64_forge_ack *a) {
    d[0] = G64_IMSG_FORGEACK;
    d[1] = a->instance;
    put16(d + 2, a->seq);
    d[4] = a->result;
    put16(d + 5, a->version);
    put16(d + 7, a->ref);
    return G64_FORGE_ACK_SIZE;
}

int g64_parse_forge_ack(const uint8_t *d, size_t len, g64_forge_ack *out) {
    if (!d || len != G64_FORGE_ACK_SIZE || d[0] != G64_IMSG_FORGEACK || d[4] > G64_FORGE_NOTHING)
        return -1;
    out->instance = d[1];
    out->seq = (uint16_t)get16(d + 2);
    out->result = d[4];
    out->version = (uint16_t)get16(d + 5);
    out->ref = (uint16_t)get16(d + 7);
    return 0;
}

size_t g64_write_forge_event(uint8_t *d, const g64_forge_edit *e) {
    d[0] = G64_EVENT_FORGE;
    d[1] = (uint8_t)(e->op << 4 | (e->player & 15));
    write_fields(d + 2, e);
    return 2 + op_size(e->op);
}

int g64_parse_forge_event(const uint8_t *d, size_t len, g64_forge_edit *out) {
    g64_forge_edit e;
    if (!d || len < 2 || len > G64_FORGE_EVENT_MAX || d[0] != G64_EVENT_FORGE)
        return -1;
    memset(&e, 0, sizeof e);
    e.op = d[1] >> 4;
    e.player = d[1] & 15;
    if (op_size(e.op) == (size_t)-1 || len != 2 + op_size(e.op))
        return -1;
    read_fields(d + 2, &e);
    if (!g64_forge_edit_valid(&e))
        return -1;
    *out = e;
    return 0;
}

/* ---- The host's side */

typedef struct {
    int used;
    g64_forge_msg msg;
    uint32_t order;   /* the edits go on frames in the order they came */
    uint32_t frame;   /* the frame the edit is on, plus 1, or 0 while it waits for one */
    uint16_t version; /* the object's version after this edit */
} host_edit;

typedef struct {
    int have;          /* last is set */
    int editing;       /* the game carried out this player's last enter, and no leave since */
    g64_forge_ack last; /* the newest acknowledgment: a repeated message gets it again */
    host_edit edit;    /* the player's one waiting edit */
} host_player;

struct g64_forge_host {
    uint8_t instance;
    uint32_t order;
    host_player player[16];
    uint16_t version[G64_FORGE_KINDS * G64_FORGE_INDEXES];
};

g64_forge_host *g64_forge_host_new(uint8_t instance) {
    g64_forge_host *h = calloc(1, sizeof *h);
    if (h)
        h->instance = instance;
    return h;
}

void g64_forge_host_free(g64_forge_host *h) { free(h); }

uint16_t g64_forge_host_version(const g64_forge_host *h, uint16_t ref) {
    return (ref >> 12) < G64_FORGE_KINDS ? h->version[ref] : 0;
}

static int answer_made(g64_forge_host *h, int to, uint16_t seq, int result, uint16_t version, uint16_t ref,
                       g64_forge_reply *reply) {
    host_player *p = &h->player[to];
    p->have = 1;
    p->last.instance = h->instance;
    p->last.seq = seq;
    p->last.result = (uint8_t)result;
    p->last.version = version;
    p->last.ref = ref;
    reply->to = to;
    reply->ack = p->last;
    return 1;
}

static int answer(g64_forge_host *h, int to, uint16_t seq, int result, uint16_t version, g64_forge_reply *reply) {
    return answer_made(h, to, seq, result, version, 0, reply);
}

int g64_forge_host_receive(g64_forge_host *h, int from, const g64_forge_msg *m, g64_forge_reply *reply) {
    host_player *p;
    int changes;
    if (!h || !m || !reply || from < 0 || from >= 16 || m->instance != h->instance)
        return 0;
    p = &h->player[from];
    /* The edit that waits, sent again: its answer comes when its frame is final. */
    if (p->edit.used)
        return 0;
    if (p->have) {
        uint16_t ahead = (uint16_t)(m->seq - p->last.seq);
        if (ahead == 0) {
            /* The player didn't get the acknowledgment. */
            reply->to = from;
            reply->ack = p->last;
            return 1;
        }
        if (ahead >= 0x8000)
            return 0; /* an old message */
    }
    if (!g64_forge_edit_valid(&m->edit) || (m->flags & ~G64_FORGE_UNDO) != 0)
        return answer(h, from, m->seq, G64_FORGE_REFUSED, 0, reply);
    changes = m->edit.op != G64_FORGE_ENTER && m->edit.op != G64_FORGE_LEAVE;
    /* Only a player in edit mode changes objects. Enter and leave always go to the game, which decides. */
    if (changes && !p->editing)
        return answer(h, from, m->seq, G64_FORGE_REFUSED, 0, reply);
    if (m->flags & G64_FORGE_UNDO) {
        if (!versioned(m->edit.op))
            return answer(h, from, m->seq, G64_FORGE_REFUSED, 0, reply);
        /* Someone changed the object after the edit that this undo or redo takes back. */
        if (h->version[m->edit.ref] != m->expect)
            return answer(h, from, m->seq, G64_FORGE_CHANGED, h->version[m->edit.ref], reply);
    }
    p->edit.used = 1;
    p->edit.msg = *m;
    p->edit.msg.edit.player = (uint8_t)from;
    p->edit.order = h->order++;
    p->edit.frame = 0;
    /* A lock leaves the version: the game refuses a change of a locked object. An add's object gets its version
       when the game has made it. */
    p->edit.version = versioned(m->edit.op) ? ++h->version[m->edit.ref] : 0;
    return 0;
}

static host_edit *first_waiting(const g64_forge_host *h) {
    const host_edit *best = NULL;
    int p;
    for (p = 0; p < 16; p++) {
        const host_edit *e = &h->player[p].edit;
        /* The counter wraps: the oldest is the one furthest behind the next number. */
        if (e->used && e->frame == 0 && (!best || h->order - e->order > h->order - best->order))
            best = e;
    }
    return (host_edit *)best;
}

int g64_forge_host_next(const g64_forge_host *h, g64_forge_edit *out) {
    const host_edit *e = h ? first_waiting(h) : NULL;
    if (!e)
        return 0;
    *out = e->msg.edit;
    return 1;
}

void g64_forge_host_placed(g64_forge_host *h, uint32_t frame) {
    host_edit *e = h ? first_waiting(h) : NULL;
    if (e)
        e->frame = frame + 1;
}

int g64_forge_host_final(g64_forge_host *h, uint32_t frame, int ok, uint16_t made, g64_forge_reply *reply) {
    int p;
    if (!h)
        return 0;
    for (p = 0; p < 16; p++) {
        host_edit *e = &h->player[p].edit;
        if (e->used && e->frame == frame + 1) {
            uint8_t op = e->msg.edit.op;
            uint16_t version = e->version;
            e->used = 0;
            if (ok && op == G64_FORGE_ENTER)
                h->player[p].editing = 1;
            else if (ok && op == G64_FORGE_LEAVE)
                h->player[p].editing = 0;
            if (op == G64_FORGE_ADD) {
                /* The new object starts at version 1. The game gives no ref twice in a level. */
                if (ok && (made >> 12) < G64_FORGE_KINDS) {
                    h->version[made] = 1;
                    return answer_made(h, p, e->msg.seq, G64_FORGE_DONE, 1, made, reply);
                }
                return answer(h, p, e->msg.seq, G64_FORGE_NOTHING, 0, reply);
            }
            if (!ok && versioned(op)) {
                /* An object's version counts only the edits the game carried out. It goes back when no later
                   edit has counted on it. */
                uint16_t ref = e->msg.edit.ref;
                if (h->version[ref] == e->version)
                    h->version[ref]--;
                version = h->version[ref];
            }
            return answer(h, p, e->msg.seq, ok ? G64_FORGE_DONE : G64_FORGE_NOTHING, version, reply);
        }
    }
    return 0;
}

void g64_forge_host_drop(g64_forge_host *h, int player) {
    if (h && player >= 0 && player < 16)
        memset(&h->player[player], 0, sizeof h->player[player]);
}

/* ---- The player's side */

void g64_forge_client_reset(g64_forge_client *c) {
    memset(c, 0, sizeof *c);
    c->nextId = 1;
    c->enterResult = c->leaveResult = c->undoResult = c->editResult = -1;
}

int g64_forge_client_busy(const g64_forge_client *c) { return c->flying || c->waitingCount > 0; }

static g64_forge_out *append(g64_forge_client *c) {
    g64_forge_out *o;
    if (c->waitingCount >= G64_FORGE_WAITING)
        return NULL;
    o = &c->waiting[c->waitingCount++];
    memset(o, 0, sizeof *o);
    return o;
}

int g64_forge_client_enter(g64_forge_client *c) {
    g64_forge_out *o = append(c);
    if (!o)
        return 0;
    o->msg.edit.op = G64_FORGE_ENTER;
    return 1;
}

int g64_forge_client_leave(g64_forge_client *c, const float at[3]) {
    g64_forge_out *o;
    g64_forge_client_close(c);
    {
        g64_forge_edit e;
        memset(&e, 0, sizeof e);
        e.op = G64_FORGE_LEAVE;
        memcpy(e.v, at, sizeof e.v);
        if (!g64_forge_edit_valid(&e))
            return 0;
    }
    o = append(c);
    if (!o)
        return 0;
    o->msg.edit.op = G64_FORGE_LEAVE;
    memcpy(o->msg.edit.v, at, sizeof o->msg.edit.v);
    return 1;
}

static g64_forge_step *push_step(g64_forge_step *list, int *count);

/* A step of one edit, which is closed at once. */
static g64_forge_out *one_step(g64_forge_client *c, int op, uint16_t ref, const float at[3]) {
    g64_forge_out *o;
    g64_forge_step *s;
    g64_forge_edit check;
    memset(&check, 0, sizeof check);
    check.op = (uint8_t)op;
    check.ref = ref;
    if (at)
        memcpy(check.v, at, sizeof check.v);
    if (!g64_forge_edit_valid(&check))
        return NULL;
    g64_forge_client_close(c);
    o = append(c);
    if (!o)
        return NULL;
    o->msg.edit = check;
    if (op == G64_FORGE_ADD || op == G64_FORGE_DELETE) {
        s = push_step(c->undo, &c->undoCount);
        s->id = c->nextId++;
        s->op = (uint8_t)op;
        /* An add's ref in the message is what to make, not an object. Its step names no object until the host
           says which one the game made: another object's answer must not mark it. */
        s->ref = op == G64_FORGE_ADD ? G64_FORGE_NO_REF : ref;
        s->pending = 1;
        if (at)
            memcpy(s->after, at, sizeof s->after);
        o->step = s->id;
        c->redoCount = 0;
    }
    return o;
}

int g64_forge_client_add(g64_forge_client *c, uint16_t what, const float at[3]) {
    return one_step(c, G64_FORGE_ADD, what, at) != NULL;
}

int g64_forge_client_delete(g64_forge_client *c, uint16_t ref) {
    return one_step(c, G64_FORGE_DELETE, ref, NULL) != NULL;
}

int g64_forge_client_lock(g64_forge_client *c, uint16_t ref, int on) {
    return one_step(c, on ? G64_FORGE_LOCK : G64_FORGE_UNLOCK, ref, NULL) != NULL;
}

void g64_forge_client_close(g64_forge_client *c) {
    if (c->undoCount > 0)
        c->undo[c->undoCount - 1].open = 0;
}

static g64_forge_step *find_step(g64_forge_step *list, int count, uint32_t id) {
    int i;
    for (i = 0; i < count; i++)
        if (list[i].id == id)
            return &list[i];
    return NULL;
}

static void remove_step(g64_forge_step *list, int *count, g64_forge_step *s) {
    int i = (int)(s - list);
    memmove(&list[i], &list[i + 1], sizeof *s * (size_t)(*count - i - 1));
    (*count)--;
}

static g64_forge_step *push_step(g64_forge_step *list, int *count) {
    if (*count == G64_FORGE_HISTORY) {
        /* The oldest step goes. */
        memmove(&list[0], &list[1], sizeof list[0] * (G64_FORGE_HISTORY - 1));
        (*count)--;
    }
    memset(&list[*count], 0, sizeof list[0]);
    return &list[(*count)++];
}

int g64_forge_client_edit(g64_forge_client *c, int op, uint16_t ref, const float before[3], const float after[3]) {
    g64_forge_step *s = c->undoCount > 0 ? &c->undo[c->undoCount - 1] : NULL;
    g64_forge_out *o;
    g64_forge_edit check;
    if (op != G64_FORGE_MOVE && op != G64_FORGE_TURN)
        return 0;
    /* An edit the host would refuse never enters the history: before and after are both what an undo or a redo
       sends. */
    memset(&check, 0, sizeof check);
    check.op = (uint8_t)op;
    check.ref = ref;
    memcpy(check.v, after, sizeof check.v);
    if (!g64_forge_edit_valid(&check))
        return 0;
    memcpy(check.v, before, sizeof check.v);
    if (!g64_forge_edit_valid(&check))
        return 0;
    if (s && s->open && s->op == op && s->ref == ref) {
        /* The drag goes on. Its edit that has not gone out takes the new value. */
        o = c->waitingCount > 0 ? &c->waiting[c->waitingCount - 1] : NULL;
        if (!o || o->kind != 0 || o->step != s->id) {
            o = append(c);
            if (!o)
                return 0;
            s->pending++;
        }
    } else {
        o = append(c);
        if (!o)
            return 0;
        g64_forge_client_close(c);
        s = push_step(c->undo, &c->undoCount);
        s->id = c->nextId++;
        s->op = (uint8_t)op;
        s->ref = ref;
        memcpy(s->before, before, sizeof s->before);
        s->open = 1;
        s->pending = 1;
        /* A new edit ends what could be done again. */
        c->redoCount = 0;
    }
    memcpy(s->after, after, sizeof s->after);
    o->kind = 0;
    o->step = s->id;
    o->msg.flags = 0;
    o->msg.expect = 0;
    o->msg.edit.op = (uint8_t)op;
    o->msg.edit.ref = ref;
    memcpy(o->msg.edit.v, after, sizeof o->msg.edit.v);
    return 1;
}

/* 1 while an undo or a redo is on its way or waits. */
static int undoing(const g64_forge_client *c) {
    int i;
    if (c->flying && c->flight.kind != 0)
        return 1;
    for (i = 0; i < c->waitingCount; i++)
        if (c->waiting[i].kind != 0)
            return 1;
    return 0;
}

static int queue_undo(g64_forge_client *c, g64_forge_step *s, int kind) {
    g64_forge_out *o;
    if (s->pending || undoing(c) || (s->ref >> 12) >= G64_FORGE_KINDS)
        return 0;
    if (s->stale) {
        /* Another player changed the object between this step and a later edit of this player's: the step leaves
           the history, as after the host's refusal. */
        c->undoRef = s->ref;
        c->undoKind = (uint8_t)kind;
        if (kind == 1)
            remove_step(c->undo, &c->undoCount, s);
        else
            remove_step(c->redo, &c->redoCount, s);
        c->undoResult = G64_FORGE_CHANGED;
        return 1;
    }
    o = append(c);
    if (!o)
        return 0;
    o->kind = (uint8_t)kind;
    o->step = s->id;
    o->msg.flags = G64_FORGE_UNDO;
    o->msg.expect = c->last[s->ref];
    o->msg.edit.ref = s->ref;
    if (s->op == G64_FORGE_ADD) {
        /* The undo of an add takes the object out. Its redo brings the same object back. */
        o->msg.edit.op = kind == 1 ? G64_FORGE_DELETE : G64_FORGE_RESTORE;
    } else if (s->op == G64_FORGE_DELETE) {
        o->msg.edit.op = kind == 1 ? G64_FORGE_RESTORE : G64_FORGE_DELETE;
    } else {
        o->msg.edit.op = s->op;
        memcpy(o->msg.edit.v, kind == 1 ? s->before : s->after, sizeof o->msg.edit.v);
    }
    return 1;
}

int g64_forge_client_undo(g64_forge_client *c) {
    if (c->undoCount == 0)
        return 0;
    g64_forge_client_close(c);
    return queue_undo(c, &c->undo[c->undoCount - 1], 1);
}

int g64_forge_client_redo(g64_forge_client *c) {
    if (c->redoCount == 0)
        return 0;
    return queue_undo(c, &c->redo[c->redoCount - 1], 2);
}

void g64_forge_client_forget(g64_forge_client *c, int kind) {
    if (kind == 1 && c->undoCount > 0 && !c->undo[c->undoCount - 1].pending)
        c->undoCount--;
    else if (kind == 2 && c->redoCount > 0)
        c->redoCount--;
}

size_t g64_forge_client_tick(g64_forge_client *c, uint8_t instance, uint8_t *out) {
    if (!c->flying) {
        if (c->waitingCount == 0)
            return 0;
        c->flight = c->waiting[0];
        memmove(&c->waiting[0], &c->waiting[1], sizeof c->waiting[0] * (size_t)(c->waitingCount - 1));
        c->waitingCount--;
        c->flying = 1;
        c->since = 0;
        c->tries = 0;
        c->seq++;
        c->flight.msg.seq = c->seq;
        c->flight.msg.instance = instance;
        return g64_write_forge(out, &c->flight.msg);
    }
    if (++c->since >= G64_FORGE_RESEND) {
        c->since = 0;
        if (++c->tries >= G64_FORGE_TRIES) {
            /* The host never answered: the edit counts as refused, and the next one can go. */
            g64_forge_client_fail(c);
            return 0;
        }
        return g64_write_forge(out, &c->flight.msg);
    }
    return 0;
}

void g64_forge_client_fail(g64_forge_client *c) {
    g64_forge_ack a;
    if (!c->flying)
        return;
    a.instance = c->flight.msg.instance;
    a.seq = c->flight.msg.seq;
    a.result = G64_FORGE_REFUSED;
    a.version = 0;
    a.ref = 0;
    g64_forge_client_ack(c, &a);
}

/* Every step of an object but one is stale. */
static void mark_stale(g64_forge_client *c, uint16_t ref, uint32_t but) {
    int i;
    for (i = 0; i < c->undoCount; i++)
        if (c->undo[i].ref == ref && c->undo[i].id != but)
            c->undo[i].stale = 1;
    for (i = 0; i < c->redoCount; i++)
        if (c->redo[i].ref == ref && c->redo[i].id != but)
            c->redo[i].stale = 1;
}

int g64_forge_client_ack(g64_forge_client *c, const g64_forge_ack *a) {
    g64_forge_out *f = &c->flight;
    g64_forge_step *s;
    uint8_t op = f->msg.edit.op;
    /* The object the answer is about: an add's is the one the game made. */
    uint16_t about = op == G64_FORGE_ADD ? a->ref : f->msg.edit.ref;
    if (!c->flying || a->seq != f->msg.seq || a->instance != f->msg.instance)
        return 0;
    c->flying = 0;
    if (op == G64_FORGE_ADD && a->result == G64_FORGE_DONE && (about >> 12) >= G64_FORGE_KINDS)
        return 1; /* an answer no host gives */
    if (f->kind == 0 && op >= G64_FORGE_ADD) {
        c->editResult = a->result;
        c->editOp = op;
        c->editRef = about;
    }
    if (op == G64_FORGE_ADD && a->result == G64_FORGE_DONE) {
        c->last[about] = a->version;
        c->have[about] = 1;
        s = find_step(c->undo, c->undoCount, f->step);
        if (s)
            s->ref = about;
    }
    /* An edit that was refused or that the game didn't carry out left the object's version as it was. */
    if (versioned(op) && a->result != G64_FORGE_REFUSED &&
        a->result != G64_FORGE_NOTHING && (f->msg.edit.ref >> 12) < G64_FORGE_KINDS) {
        uint16_t ref = f->msg.edit.ref;
        /* The host counted this edit, or says where the object's version is now. A version that isn't one after
           this player's last means another player's edit came between: the older steps of the object can't be
           undone any more. */
        if (a->result == G64_FORGE_CHANGED || (c->have[ref] && a->version != (uint16_t)(c->last[ref] + 1)))
            mark_stale(c, ref, a->result == G64_FORGE_CHANGED ? 0 : f->step);
        c->last[ref] = a->version;
        c->have[ref] = 1;
    }
    if (f->msg.edit.op == G64_FORGE_ENTER)
        c->enterResult = a->result;
    else if (f->msg.edit.op == G64_FORGE_LEAVE)
        c->leaveResult = a->result;
    if (f->kind == 0 && f->step) {
        s = find_step(c->undo, c->undoCount, f->step);
        if (s) {
            if (s->pending)
                s->pending--;
            if (a->result == G64_FORGE_DONE)
                s->version = a->version;
            else if (!s->pending && !s->open)
                remove_step(c->undo, &c->undoCount, s); /* the edit didn't happen: there is nothing to undo */
            else
                s->version = a->version;
        }
    } else if (f->kind == 1) {
        c->undoResult = a->result;
        c->undoRef = f->msg.edit.ref;
        c->undoKind = 1;
        s = find_step(c->undo, c->undoCount, f->step);
        if (s && a->result == G64_FORGE_DONE) {
            g64_forge_step moved = *s;
            moved.version = a->version;
            remove_step(c->undo, &c->undoCount, s);
            *push_step(c->redo, &c->redoCount) = moved;
        } else if (s && a->result != G64_FORGE_NOTHING) {
            /* Another player changed the object, or the host refused: the step can't be undone and leaves the
               history. The steps before it can still be undone. A step that the game did nothing for stays: the
               object may be locked (g64_forge_client_forget). */
            remove_step(c->undo, &c->undoCount, s);
        }
    } else if (f->kind == 2) {
        c->undoResult = a->result;
        c->undoRef = f->msg.edit.ref;
        c->undoKind = 2;
        s = find_step(c->redo, c->redoCount, f->step);
        if (s && a->result == G64_FORGE_DONE) {
            g64_forge_step moved = *s;
            moved.version = a->version;
            remove_step(c->redo, &c->redoCount, s);
            *push_step(c->undo, &c->undoCount) = moved;
        } else if (s && a->result != G64_FORGE_NOTHING) {
            remove_step(c->redo, &c->redoCount, s);
        }
    }
    return 1;
}
