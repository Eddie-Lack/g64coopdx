/* A libFuzzer target for the Forge's messages (src/client/forge.c): the forge message, its acknowledgment and the
 * session event, and the host's and the player's sides behind them. What a parser accepts must be in range and give
 * the same bytes when written again. Then the input is cut into messages of the lengths its bytes give, and each goes
 * to a host and to a player: an accepted edit is queued and put on a frame, as the host does.
 *
 * Build and run: make fuzz (clang with -fsanitize=fuzzer). */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/client/forge.h"

static void in_range(const g64_forge_edit *e) {
    int k;
    if (!g64_forge_edit_valid(e) || e->op < G64_FORGE_ENTER || e->op > G64_FORGE_UNLOCK || e->player >= 16)
        abort();
    for (k = 0; k < 3; k++)
        if (!(e->v[k] >= -G64_FORGE_COORD && e->v[k] <= G64_FORGE_COORD))
            abort();
    if (e->op >= G64_FORGE_MOVE && (e->ref >> 12) >= G64_FORGE_KINDS)
        abort();
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    g64_forge_msg m;
    g64_forge_ack a;
    g64_forge_edit e;
    uint8_t again[64];
    memset(&m, 0, sizeof m);
    if (g64_parse_forge(data, size, &m) == 0) {
        in_range(&m.edit);
        if (g64_write_forge(again, &m) != size || memcmp(again, data, size) != 0)
            abort();
    }
    if (g64_parse_forge_ack(data, size, &a) == 0) {
        if (a.result > G64_FORGE_NOTHING || g64_write_forge_ack(again, &a) != size || memcmp(again, data, size) != 0)
            abort();
    }
    if (g64_parse_forge_event(data, size, &e) == 0) {
        in_range(&e);
        if (size > G64_FORGE_EVENT_MAX || g64_write_forge_event(again, &e) != size || memcmp(again, data, size) != 0)
            abort();
    }
    {
        /* A session: each message is a length byte, a sender byte and that many bytes. */
        g64_forge_host *h = g64_forge_host_new(size ? data[0] : 0);
        g64_forge_client c;
        size_t at = 1;
        uint32_t frame = 0;
        if (!h)
            return 0;
        g64_forge_client_reset(&c);
        while (at + 2 <= size) {
            size_t len = data[at] % 32;
            int from = data[at + 1] % 20 - 2;
            g64_forge_reply r;
            at += 2;
            if (len > size - at)
                len = size - at;
            if (g64_parse_forge(data + at, len, &m) == 0) {
                if (g64_forge_host_receive(h, from, &m, &r) && (r.to != from || r.ack.result > G64_FORGE_NOTHING))
                    abort();
                if (g64_forge_host_next(h, &e)) {
                    in_range(&e);
                    if (g64_write_forge_event(again, &e) > G64_FORGE_EVENT_MAX)
                        abort();
                    g64_forge_host_placed(h, frame);
                    if (!g64_forge_host_final(h, frame, !(m.seq & 1), (uint16_t)(m.seq * 7u), &r) || r.to != e.player)
                        abort();
                    frame++;
                }
                /* The player's side takes the same edit as its own, and an answer made from the next bytes. */
                if (m.edit.op == G64_FORGE_ENTER)
                    g64_forge_client_enter(&c);
                else if (m.edit.op == G64_FORGE_LEAVE)
                    g64_forge_client_leave(&c, m.edit.v);
                else if (m.flags & G64_FORGE_UNDO)
                    (len & 2) ? g64_forge_client_undo(&c) : g64_forge_client_redo(&c);
                else if (m.edit.op == G64_FORGE_ADD)
                    g64_forge_client_add(&c, m.edit.ref, m.edit.v);
                else if (m.edit.op == G64_FORGE_DELETE || m.edit.op == G64_FORGE_RESTORE)
                    g64_forge_client_delete(&c, m.edit.ref);
                else if (m.edit.op == G64_FORGE_LOCK || m.edit.op == G64_FORGE_UNLOCK)
                    g64_forge_client_lock(&c, m.edit.ref, m.edit.op == G64_FORGE_LOCK);
                else
                    g64_forge_client_edit(&c, m.edit.op, m.edit.ref, m.edit.v, m.edit.v);
                if (len & 4)
                    g64_forge_client_close(&c);
            }
            if (g64_parse_forge_ack(data + at, len, &a) == 0)
                g64_forge_client_ack(&c, &a);
            {
                size_t n = g64_forge_client_tick(&c, m.instance, again);
                g64_forge_msg out;
                if (n && g64_parse_forge(again, n, &out) != 0)
                    abort();
                /* Now and then the host's own answer comes back. */
                if (n && (len & 8)) {
                    a.instance = out.instance;
                    a.seq = out.seq;
                    a.result = (uint8_t)(len % 4);
                    a.version = (uint16_t)frame;
                    a.ref = (uint16_t)(frame * 2654435761u >> 16);
                    if (!g64_forge_client_ack(&c, &a))
                        abort();
                }
            }
            if (c.undoCount < 0 || c.undoCount > G64_FORGE_HISTORY || c.redoCount < 0 ||
                c.redoCount > G64_FORGE_HISTORY || c.waitingCount < 0 || c.waitingCount > G64_FORGE_WAITING)
                abort();
            at += len;
        }
        g64_forge_host_free(h);
    }
    return 0;
}
