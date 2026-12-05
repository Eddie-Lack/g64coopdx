/* A libFuzzer target for the cheats' messages (src/client/cheats.c): a request, its acknowledgment, and the session
 * event. Each input goes to the three parsers. What a parser accepts must be within the limits that the host and the
 * game rely on, and must give the same bytes when written again. The input's first byte also plays a sender: only
 * the host may make a request while the host doesn't let everyone, and only the host may change that. The input also
 * drives the queue of a game's waiting cheat events against a model: at most two events of a player, oldest first.
 *
 * Build and run: make fuzz-cheats (clang with -fsanitize=fuzzer). */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/client/cheats.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    g64_cheat_msg m;
    g64_cheat_event e;
    uint8_t number;
    if (g64_parse_cheat(data, size, &m) == 0) {
        uint8_t again[G64_CHEAT_MSG_SIZE];
        int from;
        if (m.number == 0 || (m.target >= 16 && m.target != G64_CHEAT_EVERYONE) || g64_write_cheat(again, &m) != size ||
            memcmp(again, data, size) != 0)
            abort();
        switch (m.op) {
        case G64_CHEAT_SET:
            if (m.a >= G64_CHEAT_COUNT || m.b > 1)
                abort();
            break;
        case G64_CHEAT_SEND:
            if (m.a >= G64_CHEAT_LEVELS && m.a != G64_CHEAT_HUB)
                abort();
            break;
        case G64_CHEAT_HEALTH:
        case G64_CHEAT_CHECKPOINT:
            break;
        case G64_CHEAT_OPEN:
            if (m.a > 1)
                abort();
            break;
        default:
            abort();
        }
        for (from = 0; from < 16; from++) {
            if (g64_cheat_allowed(from, 0, &m) != (from == 0))
                abort();
            if (g64_cheat_allowed(from, 1, &m) != (from == 0 || m.op != G64_CHEAT_OPEN))
                abort();
        }
    }
    if (g64_parse_cheat_ack(data, size, &number) == 0) {
        uint8_t again[G64_CHEAT_ACK_SIZE];
        if (number == 0 || g64_write_cheat_ack(again, number) != size || memcmp(again, data, size) != 0)
            abort();
    }
    if (g64_parse_cheat_event(data, size, &e) == 0) {
        uint8_t again[G64_CHEAT_EVENT_SIZE];
        if (g64_write_cheat_event(again, &e) != size || memcmp(again, data, size) != 0)
            abort();
        switch (e.op) {
        case G64_CHEAT_STATE:
            if ((e.mask & ~G64_CHEAT_HELD) != 0 || e.a > 1)
                abort();
            break;
        case G64_CHEAT_SET:
            if (e.a >= G64_CHEAT_COUNT || e.b > 1 || e.players == 0)
                abort();
            break;
        case G64_CHEAT_SEND:
            if (e.a >= 48 || e.b >= 7 || e.players == 0)
                abort();
            break;
        case G64_CHEAT_HEALTH:
        case G64_CHEAT_CHECKPOINT:
            if (e.players == 0)
                abort();
            break;
        default:
            abort();
        }
    }
    /* The queue of a game's waiting cheat events. Each input byte is a step: a player adds an event, or the oldest
       is taken out. A model holds what the queue must hold. */
    {
        g64_cheat_queue q;
        uint8_t model_from[G64_CHEAT_QUEUE];
        uint8_t model_a[G64_CHEAT_QUEUE];
        int count = 0, per[16];
        size_t i;
        memset(&q, 0, sizeof q);
        memset(per, 0, sizeof per);
        for (i = 0; i < size; i++) {
            int from = data[i] & 15;
            if (data[i] & 0x80) {
                g64_cheat_event out;
                int r = g64_cheat_queue_pop(&q, &out);
                if ((r == 0) != (count > 0))
                    abort();
                if (r == 0) {
                    if (out.a != model_a[0])
                        abort();
                    per[model_from[0]]--;
                    count--;
                    memmove(model_from, model_from + 1, (size_t)count);
                    memmove(model_a, model_a + 1, (size_t)count);
                }
            } else {
                g64_cheat_event in;
                int room = count < G64_CHEAT_QUEUE && per[from] < G64_CHEAT_PER_PLAYER;
                memset(&in, 0, sizeof in);
                in.op = G64_CHEAT_HEALTH;
                in.players = 1;
                in.a = (uint8_t)i;
                if (g64_cheat_queue_room(&q, from) != room || (g64_cheat_queue_push(&q, from, &in) == 0) != room)
                    abort();
                if (room) {
                    model_from[count] = (uint8_t)from;
                    model_a[count++] = in.a;
                    per[from]++;
                }
            }
            if (q.count != count || count > G64_CHEAT_QUEUE)
                abort();
        }
        if (g64_cheat_queue_room(&q, -1) || g64_cheat_queue_room(&q, 16))
            abort();
    }
    return 0;
}
