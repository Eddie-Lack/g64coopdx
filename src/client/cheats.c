/* Cheats in the online game: the messages and the session events (cheats.h). */
#include "cheats.h"

#include <string.h>

static void put16(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v) {
    put16(p, v);
    put16(p + 2, v >> 16);
}

static uint32_t get16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static uint32_t get32(const uint8_t *p) { return get16(p) | get16(p + 2) << 16; }

static int valid_msg(const g64_cheat_msg *m) {
    if (m->number == 0 || (m->target >= 16 && m->target != G64_CHEAT_EVERYONE))
        return 0;
    switch (m->op) {
    case G64_CHEAT_SET:
        return m->a < G64_CHEAT_COUNT && m->b <= 1;
    case G64_CHEAT_SEND:
        return (m->a < G64_CHEAT_LEVELS || m->a == G64_CHEAT_HUB) && m->b == 0;
    case G64_CHEAT_HEALTH:
    case G64_CHEAT_CHECKPOINT:
        return m->a == 0 && m->b == 0;
    case G64_CHEAT_OPEN:
        return m->a <= 1 && m->b == 0 && m->target == G64_CHEAT_EVERYONE;
    default:
        return 0;
    }
}

int g64_parse_cheat(const uint8_t *d, size_t len, g64_cheat_msg *out) {
    g64_cheat_msg m;
    if (!d || len != G64_CHEAT_MSG_SIZE || d[0] != G64_IMSG_CHEAT)
        return -1;
    m.number = d[1];
    m.op = d[2];
    m.target = d[3];
    m.a = d[4];
    m.b = d[5];
    if (!valid_msg(&m))
        return -1;
    *out = m;
    return 0;
}

size_t g64_write_cheat(uint8_t *d, const g64_cheat_msg *m) {
    d[0] = G64_IMSG_CHEAT;
    d[1] = m->number;
    d[2] = m->op;
    d[3] = m->target;
    d[4] = m->a;
    d[5] = m->b;
    return G64_CHEAT_MSG_SIZE;
}

int g64_parse_cheat_ack(const uint8_t *d, size_t len, uint8_t *number) {
    if (!d || len != G64_CHEAT_ACK_SIZE || d[0] != G64_IMSG_CHEATACK || d[1] == 0)
        return -1;
    *number = d[1];
    return 0;
}

size_t g64_write_cheat_ack(uint8_t *d, uint8_t number) {
    d[0] = G64_IMSG_CHEATACK;
    d[1] = number;
    return G64_CHEAT_ACK_SIZE;
}

static int valid_event(const g64_cheat_event *e) {
    switch (e->op) {
    case G64_CHEAT_STATE:
        return e->players == 0 && e->a <= 1 && e->b == 0 && (e->mask & ~G64_CHEAT_HELD) == 0;
    case G64_CHEAT_SET:
        return e->players != 0 && e->a < G64_CHEAT_COUNT && e->b <= 1 && e->mask == 0;
    case G64_CHEAT_SEND:
        /* Levels 0 to 47 and worlds 0 to 6, as a move may name them (imsg.h). */
        return e->players != 0 && e->a < 48 && e->b < 7 && e->mask == 0;
    case G64_CHEAT_HEALTH:
    case G64_CHEAT_CHECKPOINT:
        return e->players != 0 && e->a == 0 && e->b == 0 && e->mask == 0;
    default:
        return 0;
    }
}

int g64_parse_cheat_event(const uint8_t *d, size_t len, g64_cheat_event *out) {
    g64_cheat_event e;
    if (!d || len != G64_CHEAT_EVENT_SIZE || d[0] != G64_EVENT_CHEAT)
        return -1;
    e.op = d[1];
    e.players = (uint16_t)get16(d + 2);
    e.a = d[4];
    e.b = d[5];
    e.mask = get32(d + 6);
    if (!valid_event(&e))
        return -1;
    *out = e;
    return 0;
}

size_t g64_write_cheat_event(uint8_t *d, const g64_cheat_event *e) {
    d[0] = G64_EVENT_CHEAT;
    d[1] = e->op;
    put16(d + 2, e->players);
    d[4] = e->a;
    d[5] = e->b;
    put32(d + 6, e->mask);
    return G64_CHEAT_EVENT_SIZE;
}

int g64_cheat_allowed(int from, int open, const g64_cheat_msg *m) {
    if (from == 0)
        return 1;
    return open && m->op != G64_CHEAT_OPEN;
}

int g64_cheat_queue_room(const g64_cheat_queue *q, int from) {
    int i, mine = 0;
    if (from < 0 || from >= 16 || q->count < 0 || q->count >= G64_CHEAT_QUEUE)
        return 0;
    for (i = 0; i < q->count; i++)
        mine += q->from[i] == from;
    return mine < G64_CHEAT_PER_PLAYER;
}

int g64_cheat_queue_push(g64_cheat_queue *q, int from, const g64_cheat_event *e) {
    if (!g64_cheat_queue_room(q, from))
        return -1;
    q->e[q->count] = *e;
    q->from[q->count++] = (uint8_t)from;
    return 0;
}

int g64_cheat_queue_pop(g64_cheat_queue *q, g64_cheat_event *out) {
    if (q->count <= 0)
        return -1;
    *out = q->e[0];
    q->count--;
    memmove(q->e, q->e + 1, sizeof q->e[0] * (size_t)q->count);
    memmove(q->from, q->from + 1, sizeof q->from[0] * (size_t)q->count);
    return 0;
}
