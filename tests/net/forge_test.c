/* Tests of the Forge's messages, the host's side and the player's side (src/client/forge.c), without the game.
 *
 * Usage: forge_test. Exits with 1 if a test fails. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/client/forge.h"

static int failures;

static void check(int ok, const char *what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        failures++;
}

/* The ref that the game gives the next add in these tests. */
static uint16_t hostMade;

static g64_forge_msg message(int op, uint16_t ref, float a, float b, float c) {
    g64_forge_msg m;
    memset(&m, 0, sizeof m);
    m.instance = 3;
    m.seq = 7;
    m.edit.op = (uint8_t)op;
    m.edit.ref = ref;
    m.edit.v[0] = a;
    m.edit.v[1] = b;
    m.edit.v[2] = c;
    return m;
}

static int same_edit(const g64_forge_edit *a, const g64_forge_edit *b) {
    return a->op == b->op && a->player == b->player && a->ref == b->ref && memcmp(a->v, b->v, sizeof a->v) == 0;
}

/* 1 when the message with these values is refused by the parser. */
static int refused(int op, uint16_t ref, float a, float b, float c) {
    g64_forge_msg m = message(op, ref, a, b, c), out;
    uint8_t d[G64_FORGE_MSG_MAX];
    size_t n = g64_write_forge(d, &m);
    return g64_parse_forge(d, n, &out) != 0;
}

static void messages(void) {
    static const int sizes[10] = {0, 8, 20, 22, 22, 22, 10, 10, 10, 10};
    uint8_t d[64];
    g64_forge_msg m, out;
    g64_forge_ack a = {3, 0xBEEF, G64_FORGE_CHANGED, 0x1234, 0x2ABC}, a2;
    g64_forge_edit e, e2;
    size_t n, len;
    int op, ok;
    float inf = (float)HUGE_VAL, nan = inf - inf;
    for (op = 1; op <= 9; op++) {
        char what[160];
        m = op == G64_FORGE_ENTER  ? message(op, 0, 0, 0, 0)
            : op == G64_FORGE_LEAVE ? message(op, 0, 1.5f, -2.5f, 99999.0f)
            : op == G64_FORGE_MOVE  ? message(op, 0x3FFF, -100000.0f, 0.25f, 7.0f)
            : op == G64_FORGE_TURN  ? message(op, 0x1005, 0.6f, 0.8f, -3.0f)
            : op == G64_FORGE_ADD   ? message(op, 0x0123, 5.0f, -6.0f, 100000.0f)
                                    : message(op, 0x2ABC, 0, 0, 0);
        n = g64_write_forge(d, &m);
        ok = n == (size_t)sizes[op] && g64_parse_forge(d, n, &out) == 0 && out.instance == 3 && out.seq == 7 &&
             out.flags == 0 && same_edit(&out.edit, &m.edit);
        /* Every other length is malformed. */
        for (len = 0; len <= 40; len++)
            if (len != n)
                ok &= g64_parse_forge(d, len, &out) != 0;
        snprintf(what, sizeof what, "forge op %d is %d bytes and reads back the same; other lengths are refused", op,
                 sizes[op]);
        check(ok, what);
        /* The event of the same edit, for player 9. */
        e = m.edit;
        e.player = 9;
        n = g64_write_forge_event(d, &e);
        ok = n == (size_t)sizes[op] - 6 && n <= G64_FORGE_EVENT_MAX && g64_parse_forge_event(d, n, &e2) == 0 &&
             same_edit(&e, &e2);
        for (len = 0; len <= 20; len++)
            if (len != n)
                ok &= g64_parse_forge_event(d, len, &e2) != 0;
        snprintf(what, sizeof what, "its event is %d bytes and reads back the same", sizes[op] - 6);
        check(ok, what);
    }
    check(refused(0, 0, 0, 0, 0) && refused(10, 0, 0, 0, 0) && refused(15, 0, 0, 0, 0), "an unknown op is refused");
    check(refused(G64_FORGE_ADD, 0x4000, 0, 0, 0) && refused(G64_FORGE_ADD, 1, nan, 0, 0) &&
              refused(G64_FORGE_ADD, 1, 0, 100001.0f, 0) && refused(G64_FORGE_DELETE, 0x5000, 0, 0, 0) &&
              refused(G64_FORGE_LOCK, 0xF001, 0, 0, 0) && !refused(G64_FORGE_ADD, 0x3FFF, 1, 2, 3) &&
              !refused(G64_FORGE_UNLOCK, 0x3FFF, 0, 0, 0),
          "an add of a kind of 4 or more, at a place that is no number or too far, and a delete or lock of such a kind are refused");
    check(refused(G64_FORGE_MOVE, 0x4000, 0, 0, 0) && refused(G64_FORGE_TURN, 0xF000, 0, 1, 0) &&
              !refused(G64_FORGE_MOVE, 0x3FFF, 0, 0, 0),
          "a kind of 4 or more is refused; index 4095 of kind 3 is taken");
    check(refused(G64_FORGE_MOVE, 1, nan, 0, 0) && refused(G64_FORGE_MOVE, 1, 0, inf, 0) &&
              refused(G64_FORGE_MOVE, 1, 0, 0, -inf) && refused(G64_FORGE_LEAVE, 0, nan, 0, 0) &&
              refused(G64_FORGE_TURN, 1, nan, 1, 0) && refused(G64_FORGE_TURN, 1, 0, 1, nan),
          "NaN and the infinities are refused");
    check(refused(G64_FORGE_MOVE, 1, 100000.5f, 0, 0) && refused(G64_FORGE_LEAVE, 0, 0, -100001.0f, 0) &&
              !refused(G64_FORGE_MOVE, 1, 100000.0f, -100000.0f, 0),
          "a place beyond 100,000 is refused");
    check(refused(G64_FORGE_TURN, 1, 0.5f, 0.5f, 0) && refused(G64_FORGE_TURN, 1, 1.0f, 1.0f, 0) &&
              refused(G64_FORGE_TURN, 1, 0, 0, 0) && refused(G64_FORGE_TURN, 1, 0, 1, 7.0f) &&
              !refused(G64_FORGE_TURN, 1, 0.70710678f, 0.70710678f, 1.5707963f),
          "a turn's quaternion must have length 1, and its yaw must be within a full turn");
    m = message(G64_FORGE_MOVE, 5, 1, 2, 3);
    m.flags = G64_FORGE_UNDO;
    m.expect = 77;
    n = g64_write_forge(d, &m);
    ok = g64_parse_forge(d, n, &out) == 0 && out.flags == G64_FORGE_UNDO && out.expect == 77;
    d[5] = 2;
    ok &= g64_parse_forge(d, n, &out) != 0;
    d[5] = 0; /* a version without the undo flag */
    ok &= g64_parse_forge(d, n, &out) != 0;
    m = message(G64_FORGE_ENTER, 0, 0, 0, 0);
    m.flags = G64_FORGE_UNDO;
    n = g64_write_forge(d, &m);
    ok &= g64_parse_forge(d, n, &out) != 0;
    check(ok, "an undo carries its version; other flags, a version without the flag and an undo of enter are refused");
    ok = 1;
    for (op = G64_FORGE_ADD; op <= G64_FORGE_UNLOCK; op++) {
        m = op == G64_FORGE_ADD ? message(op, 5, 1, 2, 3) : message(op, 5, 0, 0, 0);
        m.flags = G64_FORGE_UNDO;
        m.expect = 4;
        n = g64_write_forge(d, &m);
        ok &= (g64_parse_forge(d, n, &out) == 0) == (op == G64_FORGE_DELETE || op == G64_FORGE_RESTORE);
    }
    check(ok, "a delete and a restore can be an undo; an add, a lock and an unlock can't");
    n = g64_write_forge_ack(d, &a);
    ok = n == G64_FORGE_ACK_SIZE && g64_parse_forge_ack(d, n, &a2) == 0 && a2.instance == 3 && a2.seq == 0xBEEF &&
         a2.result == G64_FORGE_CHANGED && a2.version == 0x1234 && a2.ref == 0x2ABC &&
         g64_parse_forge_ack(d, n - 1, &a2) != 0 &&
         g64_parse_forge_ack(d, n + 1, &a2) != 0;
    d[4] = 4;
    ok &= g64_parse_forge_ack(d, n, &a2) != 0;
    check(ok, "forgeack is 9 bytes and reads back the same; an unknown result is refused");
}

/* Player p goes into edit mode on the host with seq: the game carries the enter out at frame. */
static int host_enter(g64_forge_host *h, int p, uint16_t seq, uint32_t frame) {
    g64_forge_msg m = message(G64_FORGE_ENTER, 0, 0, 0, 0);
    g64_forge_reply r;
    g64_forge_edit e;
    m.seq = seq;
    if (g64_forge_host_receive(h, p, &m, &r) || !g64_forge_host_next(h, &e) || e.player != p)
        return 0;
    g64_forge_host_placed(h, frame);
    return g64_forge_host_final(h, frame, 1, hostMade, &r) && r.to == p && r.ack.result == G64_FORGE_DONE;
}

/* A host whose players 1 and 2 edit; their next seq must be above 0. */
static g64_forge_host *editing_host(void) {
    g64_forge_host *h = g64_forge_host_new(3);
    if (h && (!host_enter(h, 1, 0, 1) || !host_enter(h, 2, 0, 2))) {
        g64_forge_host_free(h);
        return NULL;
    }
    return h;
}

static void host_side(void) {
    g64_forge_host *h = g64_forge_host_new(3);
    g64_forge_msg m = message(G64_FORGE_MOVE, 5, 1, 2, 3), other;
    g64_forge_reply r;
    g64_forge_edit e;
    int ok;
    check(h != NULL, "the host's side starts");
    if (!h)
        return;
    other = m;
    other.instance = 4;
    check(!g64_forge_host_receive(h, 1, &other, &r) && !g64_forge_host_next(h, &e),
          "an edit for another instance is dropped");
    check(!g64_forge_host_receive(h, 16, &m, &r) && !g64_forge_host_receive(h, -1, &m, &r),
          "an edit from a player number out of range is dropped");
    ok = g64_forge_host_receive(h, 1, &m, &r) && r.ack.result == G64_FORGE_REFUSED && !g64_forge_host_next(h, &e) &&
         g64_forge_host_version(h, 5) == 0;
    check(ok, "a move from a player who isn't in edit mode is refused and leaves the object's version");
    g64_forge_host_drop(h, 1);
    check(host_enter(h, 1, 1, 10) && host_enter(h, 2, 1, 11), "players 1 and 2 go into edit mode");
    ok = !g64_forge_host_receive(h, 1, &m, &r) && g64_forge_host_next(h, &e) && e.player == 1 && e.ref == 5 &&
         g64_forge_host_version(h, 5) == 1;
    /* The same message again, and another one while the first waits: neither is queued. */
    ok &= !g64_forge_host_receive(h, 1, &m, &r);
    other = m;
    other.seq = 8;
    ok &= !g64_forge_host_receive(h, 1, &other, &r) && g64_forge_host_version(h, 5) == 1;
    check(ok, "a move is queued once, with its sender as the player, and the object's version goes up");
    /* A second player's edit of the same object comes later and goes on a later frame. */
    other = message(G64_FORGE_MOVE, 5, 9, 9, 9);
    other.seq = 100;
    ok = !g64_forge_host_receive(h, 2, &other, &r) && g64_forge_host_version(h, 5) == 2;
    ok &= g64_forge_host_next(h, &e) && e.player == 1;
    g64_forge_host_placed(h, 40);
    ok &= g64_forge_host_next(h, &e) && e.player == 2;
    ok &= !g64_forge_host_final(h, 39, 1, hostMade, &r);
    ok &= g64_forge_host_final(h, 40, 1, hostMade, &r) && r.to == 1 && r.ack.seq == 7 && r.ack.result == G64_FORGE_DONE &&
          r.ack.version == 1 && r.ack.instance == 3;
    g64_forge_host_placed(h, 41);
    ok &= !g64_forge_host_next(h, &e);
    ok &= g64_forge_host_final(h, 41, 1, hostMade, &r) && r.to == 2 && r.ack.seq == 100 && r.ack.result == G64_FORGE_DONE &&
          r.ack.version == 2;
    check(ok, "edits go on frames in the order they came, and each is answered with what the game did");
    ok = g64_forge_host_receive(h, 1, &m, &r) && r.to == 1 && r.ack.seq == 7 && r.ack.result == G64_FORGE_DONE;
    ok &= !g64_forge_host_next(h, &e);
    m.seq = 6;
    ok &= !g64_forge_host_receive(h, 1, &m, &r) && !g64_forge_host_next(h, &e);
    check(ok, "an answered edit that comes again gets the same answer; an older one is dropped");
    /* Player 1 undoes their move: player 2 has changed the object since. */
    m = message(G64_FORGE_MOVE, 5, 0, 0, 0);
    m.seq = 8;
    m.flags = G64_FORGE_UNDO;
    m.expect = 1;
    ok = g64_forge_host_receive(h, 1, &m, &r) && r.ack.result == G64_FORGE_CHANGED && r.ack.seq == 8 &&
         !g64_forge_host_next(h, &e) && g64_forge_host_version(h, 5) == 2;
    /* Player 2's undo of their own, newest, edit is taken. */
    other.seq = 101;
    other.flags = G64_FORGE_UNDO;
    other.expect = 2;
    ok &= !g64_forge_host_receive(h, 2, &other, &r) && g64_forge_host_next(h, &e) && e.player == 2 &&
          g64_forge_host_version(h, 5) == 3;
    check(ok, "an undo of an object that someone else changed since is refused; the newest edit's undo is taken");
    /* The game doesn't carry that undo out (a locked object): the version goes back, and the answer says so. */
    g64_forge_host_placed(h, 42);
    ok = g64_forge_host_final(h, 42, 0, hostMade, &r) && r.to == 2 && r.ack.result == G64_FORGE_NOTHING && r.ack.version == 2 &&
         g64_forge_host_version(h, 5) == 2;
    check(ok, "an edit the game didn't carry out leaves the object's version as it was");
    g64_forge_host_drop(h, 2);
    m = message(G64_FORGE_ENTER, 0, 0, 0, 0);
    m.seq = 500;
    ok = !g64_forge_host_next(h, &e) && !g64_forge_host_receive(h, 2, &m, &r) && g64_forge_host_next(h, &e) &&
         e.op == G64_FORGE_ENTER;
    check(ok, "a player who left has no waiting edit, and starts afresh with any seq");
    {
        /* Sixteen players at once: one waiting edit each, in order. */
        int p, n = 0;
        g64_forge_host *big = g64_forge_host_new(3);
        for (p = 0; p < 16; p++)
            host_enter(big, p, 0, 500u + (uint32_t)p);
        for (p = 15; p >= 0; p--) {
            m = message(G64_FORGE_MOVE, (uint16_t)p, 0, 0, 0);
            g64_forge_host_receive(big, p, &m, &r);
        }
        for (p = 15; p >= 0 && g64_forge_host_next(big, &e) && e.player == p; p--) {
            g64_forge_host_placed(big, 1000u + (uint32_t)n);
            n += g64_forge_host_final(big, 1000u + (uint32_t)n, 1, hostMade, &r) && r.to == p;
        }
        check(n == 16 && !g64_forge_host_next(big, &e), "sixteen players' edits wait and go out in order");
        g64_forge_host_free(big);
    }
    g64_forge_host_free(h);
}

/* A host that answers at once, for the player's side. */
static g64_forge_host *hostFor;
static int gameSays = 1;
static uint32_t hostFrame;
/* The message that pump sent last. */
static g64_forge_msg sent;

static int pump(g64_forge_client *c, int player) {
    uint8_t d[G64_FORGE_MSG_MAX];
    g64_forge_msg m;
    g64_forge_reply r;
    g64_forge_edit e;
    size_t n = g64_forge_client_tick(c, 3, d);
    int got = 0;
    if (n && g64_parse_forge(d, n, &m) == 0) {
        sent = m;
        if (g64_forge_host_receive(hostFor, player, &m, &r))
            got = g64_forge_client_ack(c, &r.ack);
        else if (g64_forge_host_next(hostFor, &e)) {
            g64_forge_host_placed(hostFor, ++hostFrame);
            if (g64_forge_host_final(hostFor, hostFrame, gameSays, hostMade, &r))
                got = g64_forge_client_ack(c, &r.ack);
        }
    }
    return got;
}

static void player_side(void) {
    g64_forge_client a, b;
    uint8_t d[G64_FORGE_MSG_MAX];
    g64_forge_msg m;
    float p0[3] = {0, 0, 0}, p1[3] = {1, 0, 0}, p2[3] = {2, 0, 0}, p3[3] = {3, 0, 0}, q0[3] = {0, 1, 0}, q[3] = {1, 0, 0};
    size_t n;
    int i, sends = 0, ok;
    hostFor = editing_host();
    g64_forge_client_reset(&a);
    g64_forge_client_reset(&b);
    /* One edit on its way at a time, sent again every G64_FORGE_RESEND frames until its answer comes. */
    g64_forge_client_enter(&a);
    n = g64_forge_client_tick(&a, 3, d);
    ok = n == 8 && g64_parse_forge(d, n, &m) == 0 && m.seq == 1 && m.edit.op == G64_FORGE_ENTER;
    for (i = 0; i < 3 * G64_FORGE_RESEND; i++)
        sends += g64_forge_client_tick(&a, 3, d) != 0;
    check(ok && sends == 3 && g64_forge_client_busy(&a), "an edit without an answer is sent again every 10 frames");
    {
        g64_forge_ack wrong = {3, 2, 0, 0, 0}, right = {3, 1, 0, 0, 0};
        ok = !g64_forge_client_ack(&a, &wrong) && a.enterResult == -1 && g64_forge_client_ack(&a, &right) &&
             a.enterResult == G64_FORGE_DONE && !g64_forge_client_busy(&a);
        check(ok, "only the answer to the edit on its way counts");
    }
    g64_forge_client_reset(&a);
    /* A drag: three moves of one object. The first goes out; the other two become one. */
    g64_forge_client_edit(&a, G64_FORGE_MOVE, 5, p0, p1);
    pump(&a, 1);
    g64_forge_client_edit(&a, G64_FORGE_MOVE, 5, p1, p2);
    g64_forge_client_edit(&a, G64_FORGE_MOVE, 5, p2, p3);
    ok = a.undoCount == 1 && a.waitingCount == 1 && a.undo[0].pending == 1;
    g64_forge_client_close(&a);
    pump(&a, 1);
    ok &= !g64_forge_client_busy(&a) && a.undo[0].pending == 0 && a.undo[0].version == 2 &&
          memcmp(a.undo[0].before, p0, sizeof p0) == 0 && memcmp(a.undo[0].after, p3, sizeof p3) == 0;
    check(ok, "a drag is one step, from the first place to the last, with the object's newest version");
    /* Another object, then undo and redo. */
    g64_forge_client_edit(&a, G64_FORGE_TURN, 6, q0, q);
    g64_forge_client_close(&a);
    ok = !g64_forge_client_undo(&a); /* its edit has no answer yet */
    pump(&a, 1);
    ok &= a.undoCount == 2 && g64_forge_client_undo(&a) && !g64_forge_client_undo(&a);
    check(ok, "an undo waits for its step's answer, and one undo goes at a time");
    g64_forge_client_reset(&a);
    g64_forge_host_free(hostFor);
    hostFor = editing_host();
    g64_forge_client_edit(&a, G64_FORGE_MOVE, 5, p0, p1);
    g64_forge_client_close(&a);
    pump(&a, 1);
    g64_forge_client_edit(&a, G64_FORGE_MOVE, 6, p0, p2);
    g64_forge_client_close(&a);
    pump(&a, 1);
    ok = g64_forge_client_undo(&a);
    n = g64_forge_client_tick(&a, 3, d);
    ok &= g64_parse_forge(d, n, &m) == 0 && m.flags == G64_FORGE_UNDO && m.expect == 1 && m.edit.ref == 6 &&
          memcmp(m.edit.v, p0, sizeof p0) == 0;
    a.flying = 0, a.seq--; /* send it through the host instead */
    a.waiting[0] = a.flight, a.waitingCount = 1;
    pump(&a, 1);
    ok &= a.undoResult == G64_FORGE_DONE && a.undoCount == 1 && a.redoCount == 1 && a.redo[0].version == 2;
    check(ok, "an undo sends the place before the step with the step's version, and the step moves to the redo list");
    ok = g64_forge_client_redo(&a);
    pump(&a, 1);
    ok &= a.undoCount == 2 && a.redoCount == 0 && a.undo[1].version == 3 && g64_forge_host_version(hostFor, 6) == 3;
    check(ok, "a redo puts the step back");
    {
        /* Three steps of one object by one player, undone one after the other: the player's own edits don't count
           as changes by someone else. */
        g64_forge_client c;
        g64_forge_host *keep = hostFor;
        int u;
        hostFor = editing_host();
        g64_forge_client_reset(&c);
        g64_forge_client_edit(&c, G64_FORGE_MOVE, 9, p0, p1);
        g64_forge_client_close(&c);
        pump(&c, 1);
        g64_forge_client_edit(&c, G64_FORGE_TURN, 9, q0, q);
        g64_forge_client_close(&c);
        pump(&c, 1);
        g64_forge_client_edit(&c, G64_FORGE_MOVE, 9, p1, p2);
        g64_forge_client_close(&c);
        pump(&c, 1);
        for (u = 0, ok = 1; u < 3; u++) {
            c.undoResult = -1;
            ok &= g64_forge_client_undo(&c);
            pump(&c, 1);
            ok &= c.undoResult == G64_FORGE_DONE;
        }
        for (u = 0; u < 3; u++) {
            c.undoResult = -1;
            ok &= g64_forge_client_redo(&c);
            pump(&c, 1);
            ok &= c.undoResult == G64_FORGE_DONE;
        }
        check(ok && c.undoCount == 3 && c.redoCount == 0 && g64_forge_host_version(hostFor, 9) == 9,
              "a player undoes and redoes three steps of one object in a row");
        /* Another player's edit between two of this player's: the newer step can be undone, the older ones can't. */
        g64_forge_client_reset(&b);
        g64_forge_client_edit(&b, G64_FORGE_MOVE, 9, p2, p3);
        g64_forge_client_close(&b);
        pump(&b, 2);
        g64_forge_client_edit(&c, G64_FORGE_MOVE, 9, p3, p0);
        g64_forge_client_close(&c);
        pump(&c, 1);
        c.undoResult = -1;
        ok = c.undoCount == 4 && g64_forge_client_undo(&c);
        pump(&c, 1);
        ok &= c.undoResult == G64_FORGE_DONE && c.undoCount == 3;
        c.undoResult = -1;
        ok &= g64_forge_client_undo(&c) && c.undoResult == G64_FORGE_CHANGED && c.undoCount == 2 &&
              !g64_forge_client_busy(&c);
        check(ok, "after another player's edit, the steps before it are refused on this machine");
        g64_forge_host_free(hostFor);
        hostFor = keep;
        g64_forge_client_reset(&b);
    }
    /* Player b moves object 5 after a did: a's undo of it is refused and leaves a's history. */
    g64_forge_client_edit(&b, G64_FORGE_MOVE, 5, p1, p3);
    g64_forge_client_close(&b);
    pump(&b, 2);
    g64_forge_client_undo(&a); /* object 6: taken */
    pump(&a, 1);
    a.undoResult = -1;
    ok = g64_forge_client_undo(&a); /* object 5: changed since */
    pump(&a, 1);
    ok &= a.undoResult == G64_FORGE_CHANGED && a.undoCount == 0 && a.redoCount == 1;
    check(ok, "an undo of an object that another player changed since is refused");
    /* A new edit ends what could be done again. An edit the game didn't carry out leaves no step. */
    gameSays = 0;
    g64_forge_client_edit(&a, G64_FORGE_MOVE, 7, p0, p1);
    ok = a.redoCount == 0;
    g64_forge_client_close(&a);
    pump(&a, 1);
    ok &= a.undoCount == 0;
    gameSays = 1;
    check(ok, "a new edit clears the redo list; an edit the game refused leaves no step");
    /* No room: the ninth waiting edit is not taken. */
    g64_forge_client_reset(&a);
    for (i = 0, ok = 1; i < G64_FORGE_WAITING; i++)
        ok &= g64_forge_client_edit(&a, G64_FORGE_MOVE, (uint16_t)(20 + i), p0, p1);
    ok &= !g64_forge_client_edit(&a, G64_FORGE_MOVE, 99, p0, p1) && !g64_forge_client_enter(&a) &&
          a.undoCount == G64_FORGE_WAITING;
    check(ok, "eight edits wait at most");
    /* The history keeps the newest 64 steps. */
    g64_forge_client_reset(&a);
    g64_forge_host_free(hostFor);
    hostFor = editing_host();
    for (i = 0; i < 70; i++) {
        g64_forge_client_edit(&a, G64_FORGE_MOVE, (uint16_t)(100 + i), p0, p1);
        g64_forge_client_close(&a);
        pump(&a, 1);
    }
    check(a.undoCount == G64_FORGE_HISTORY && a.undo[0].ref == 106 && a.undo[63].ref == 169,
          "the history keeps the newest 64 steps");
    {
        /* Player 3 plays and sends a move of an object that player 1 moved: it changes nothing, and player 1's undo
           still goes through. */
        g64_forge_client c;
        g64_forge_host_free(hostFor);
        hostFor = editing_host();
        g64_forge_client_reset(&a);
        g64_forge_client_reset(&c);
        g64_forge_client_edit(&a, G64_FORGE_MOVE, 30, p0, p1);
        g64_forge_client_close(&a);
        pump(&a, 1);
        g64_forge_client_edit(&c, G64_FORGE_MOVE, 30, p1, p2);
        g64_forge_client_close(&c);
        pump(&c, 3);
        ok = c.undoCount == 0 && g64_forge_host_version(hostFor, 30) == 1;
        a.undoResult = -1;
        ok &= g64_forge_client_undo(&a);
        pump(&a, 1);
        check(ok && a.undoResult == G64_FORGE_DONE, "a player who isn't editing can't block another player's undo");
        /* The game refuses player 1's move (a locked object): the version stays, and the next undo is taken. */
        g64_forge_host_free(hostFor);
        hostFor = editing_host();
        g64_forge_client_reset(&a);
        g64_forge_client_edit(&a, G64_FORGE_MOVE, 31, p0, p1);
        g64_forge_client_close(&a);
        pump(&a, 1);
        gameSays = 0;
        g64_forge_client_edit(&a, G64_FORGE_MOVE, 31, p1, p2);
        g64_forge_client_close(&a);
        pump(&a, 1);
        gameSays = 1;
        a.undoResult = -1;
        ok = a.undoCount == 1 && g64_forge_client_undo(&a);
        pump(&a, 1);
        check(ok && a.undoResult == G64_FORGE_DONE, "an edit the game didn't carry out doesn't block an undo");
    }
    {
        /* An edit that never gets an answer counts as refused after G64_FORGE_TRIES sends; the next one goes. */
        uint8_t d2[G64_FORGE_MSG_MAX];
        float bad[3] = {1.00000012f, -5.96e-08f, 0}, good[3] = {0, 1, 0}, notTurn[3] = {0.5f, 0.5f, 0};
        g64_forge_client_reset(&a);
        g64_forge_client_enter(&a);
        g64_forge_client_tick(&a, 3, d2);
        for (i = 0; i < G64_FORGE_TRIES * G64_FORGE_RESEND + 1; i++)
            g64_forge_client_tick(&a, 3, d2);
        ok = !g64_forge_client_busy(&a) && a.enterResult == G64_FORGE_REFUSED;
        check(ok, "an edit the host never answers counts as refused");
        g64_forge_client_reset(&a);
        g64_forge_client_edit(&a, G64_FORGE_MOVE, 40, p0, p1);
        g64_forge_client_close(&a);
        g64_forge_client_enter(&a);
        g64_forge_client_tick(&a, 3, d2);
        g64_forge_client_fail(&a);
        ok = a.flying == 0 && a.undoCount == 0 && g64_forge_client_tick(&a, 3, d2) == 8;
        check(ok, "an edit that couldn't be sent counts as refused, and the next one goes out");
        g64_forge_client_reset(&a);
        ok = g64_forge_client_edit(&a, G64_FORGE_TURN, 0x0a, good, bad) && !g64_forge_client_edit(&a, G64_FORGE_TURN, 0x0b, good, notTurn);
        check(ok, "a turn a float step over length 1 is taken; one that isn't a turn never enters the history");
    }
    g64_forge_host_free(hostFor);
}

/* Stage 2: adds, deletes, restores and locks, on the host and in a player's history. */
static void adds_and_deletes(void) {
    g64_forge_client a, b;
    g64_forge_host *h = g64_forge_host_new(3);
    g64_forge_msg m;
    g64_forge_reply r;
    g64_forge_edit e;
    float at[3] = {10, 20, 30}, p0[3] = {0, 0, 0}, p1[3] = {1, 0, 0};
    int ok;
    /* The host: an add from a player who isn't editing is refused. */
    m = message(G64_FORGE_ADD, 0x0004, 1, 2, 3);
    m.seq = 1;
    ok = g64_forge_host_receive(h, 2, &m, &r) && r.ack.result == G64_FORGE_REFUSED;
    m = message(G64_FORGE_LOCK, 0x0004, 0, 0, 0);
    m.seq = 2;
    ok &= g64_forge_host_receive(h, 2, &m, &r) && r.ack.result == G64_FORGE_REFUSED;
    check(ok, "the host refuses an add and a lock from a player who isn't in edit mode");
    ok = host_enter(h, 2, 3, 50);
    m = message(G64_FORGE_ADD, 0x0004, 1, 2, 3);
    m.seq = 4;
    ok &= !g64_forge_host_receive(h, 2, &m, &r) && g64_forge_host_next(h, &e) && e.op == G64_FORGE_ADD &&
          e.player == 2 && e.ref == 0x0004;
    g64_forge_host_placed(h, 51);
    hostMade = 0x0096;
    ok &= g64_forge_host_final(h, 51, 1, hostMade, &r) && r.to == 2 && r.ack.result == G64_FORGE_DONE &&
          r.ack.ref == 0x0096 && r.ack.version == 1 && g64_forge_host_version(h, 0x0096) == 1;
    check(ok, "an add's answer names the object the game made, at version 1");
    m = message(G64_FORGE_ADD, 0x0004, 1, 2, 3);
    m.seq = 5;
    ok = !g64_forge_host_receive(h, 2, &m, &r);
    g64_forge_host_placed(h, 52);
    ok &= g64_forge_host_final(h, 52, 0, 0, &r) && r.ack.result == G64_FORGE_NOTHING && r.ack.ref == 0;
    check(ok, "an add that the game refused is answered as nothing done, with no object");
    /* A lock leaves the version; a delete and a restore count. */
    m = message(G64_FORGE_LOCK, 0x0096, 0, 0, 0);
    m.seq = 6;
    ok = !g64_forge_host_receive(h, 2, &m, &r);
    g64_forge_host_placed(h, 53);
    ok &= g64_forge_host_final(h, 53, 1, 0, &r) && r.ack.result == G64_FORGE_DONE &&
          g64_forge_host_version(h, 0x0096) == 1;
    m = message(G64_FORGE_DELETE, 0x0096, 0, 0, 0);
    m.seq = 7;
    ok &= !g64_forge_host_receive(h, 2, &m, &r);
    g64_forge_host_placed(h, 54);
    /* The game refuses: the object is locked. The version goes back. */
    ok &= g64_forge_host_final(h, 54, 0, 0, &r) && r.ack.result == G64_FORGE_NOTHING &&
          g64_forge_host_version(h, 0x0096) == 1;
    m.seq = 8;
    ok &= !g64_forge_host_receive(h, 2, &m, &r);
    g64_forge_host_placed(h, 55);
    ok &= g64_forge_host_final(h, 55, 1, 0, &r) && r.ack.result == G64_FORGE_DONE && r.ack.version == 2;
    m = message(G64_FORGE_RESTORE, 0x0096, 0, 0, 0);
    m.seq = 9;
    m.flags = G64_FORGE_UNDO;
    m.expect = 1;
    ok &= g64_forge_host_receive(h, 2, &m, &r) && r.ack.result == G64_FORGE_CHANGED;
    m.seq = 10;
    m.expect = 2;
    ok &= !g64_forge_host_receive(h, 2, &m, &r);
    g64_forge_host_placed(h, 56);
    ok &= g64_forge_host_final(h, 56, 1, 0, &r) && r.ack.version == 3;
    check(ok, "a lock leaves the version; a delete and a restore count, and a restore against an old version is refused");
    g64_forge_host_free(h);

    /* The player's side, through a host that answers at once. */
    hostFor = g64_forge_host_new(3);
    hostFrame = 0;
    gameSays = 1;
    g64_forge_client_reset(&a);
    g64_forge_client_reset(&b);
    g64_forge_client_enter(&a);
    pump(&a, 1);
    g64_forge_client_enter(&b);
    pump(&b, 2);
    hostMade = 0x0200;
    ok = g64_forge_client_add(&a, 0x0007, at) && a.undoCount == 1 && a.undo[0].pending == 1 && !g64_forge_client_undo(&a);
    pump(&a, 1);
    ok &= a.editResult == G64_FORGE_DONE && a.editOp == G64_FORGE_ADD && a.editRef == 0x0200 && a.undo[0].ref == 0x0200 &&
          a.undo[0].pending == 0 && a.undo[0].version == 1;
    check(ok, "an add is a step of the history, and its answer gives the step its object");
    /* Undo: the object is deleted. Redo: the same object comes back. */
    a.undoResult = -1;
    ok = g64_forge_client_undo(&a);
    pump(&a, 1);
    ok &= sent.edit.op == G64_FORGE_DELETE && sent.edit.ref == 0x0200 && sent.flags == G64_FORGE_UNDO &&
          sent.expect == 1 && a.undoResult == G64_FORGE_DONE && a.undoCount == 0 && a.redoCount == 1;
    ok &= g64_forge_client_redo(&a);
    pump(&a, 1);
    ok &= sent.edit.op == G64_FORGE_RESTORE && sent.edit.ref == 0x0200 && sent.expect == 2 && a.undoCount == 1 &&
          a.redoCount == 0 && g64_forge_host_version(hostFor, 0x0200) == 3;
    check(ok, "the undo of an add deletes its object, and the redo restores the same one");
    /* A delete, its undo and its redo. */
    ok = g64_forge_client_delete(&a, 0x2005) && a.undoCount == 2;
    pump(&a, 1);
    ok &= a.editResult == G64_FORGE_DONE && a.editOp == G64_FORGE_DELETE && a.editRef == 0x2005 &&
          g64_forge_client_undo(&a);
    pump(&a, 1);
    ok &= sent.edit.op == G64_FORGE_RESTORE && sent.edit.ref == 0x2005 && sent.flags == G64_FORGE_UNDO &&
          a.undoCount == 1 && a.redoCount == 1 && g64_forge_client_redo(&a);
    pump(&a, 1);
    ok &= sent.edit.op == G64_FORGE_DELETE && a.undoCount == 2;
    check(ok, "a delete is a step: its undo restores the object, and its redo deletes it again");
    /* Another player changes the added object: the undo of the add is refused. */
    hostMade = 0x0202;
    g64_forge_client_add(&a, 0x0007, at);
    pump(&a, 1);
    g64_forge_client_edit(&b, G64_FORGE_MOVE, 0x0202, p0, p1);
    g64_forge_client_close(&b);
    pump(&b, 2);
    a.undoResult = -1;
    ok = a.undoCount == 3 && g64_forge_client_undo(&a);
    pump(&a, 1);
    ok &= a.undoResult == G64_FORGE_CHANGED && a.undoCount == 2 && a.undoRef == 0x0202;
    check(ok, "the undo of an add is refused after another player moved the object");
    /* An add the game refuses leaves no step. A lock is no step. */
    gameSays = 0;
    g64_forge_client_add(&a, 0x0007, at);
    pump(&a, 1);
    ok = a.editResult == G64_FORGE_NOTHING && a.undoCount == 2;
    gameSays = 1;
    a.editResult = -1;
    ok &= g64_forge_client_lock(&a, 0x0003, 1) && a.undoCount == 2;
    pump(&a, 1);
    ok &= a.editResult == G64_FORGE_DONE && a.editOp == G64_FORGE_LOCK && a.editRef == 0x0003;
    ok &= g64_forge_client_lock(&a, 0x0003, 0);
    pump(&a, 1);
    ok &= a.editOp == G64_FORGE_UNLOCK && a.editResult == G64_FORGE_DONE;
    check(ok, "a refused add leaves no step; a lock and an unlock are answered and are no steps");
    {
        float far[3] = {0, 200000.0f, 0};
        ok = !g64_forge_client_add(&a, 0x4000, at) && !g64_forge_client_add(&a, 1, far) &&
             !g64_forge_client_delete(&a, 0x7000) && a.undoCount == 2 && !g64_forge_client_busy(&a);
        check(ok, "an add or a delete that the host would refuse is not queued");
    }
    {
        /* A queued add of the palette's thing number 5 (what 0x0005), while another player changes the platform
           with ref 0x0005: the answer about the platform must not mark the add's step. */
        int before = a.undoCount;
        g64_forge_client_edit(&a, G64_FORGE_MOVE, 0x0005, p0, p1);
        g64_forge_client_close(&a);
        pump(&a, 1);
        g64_forge_client_edit(&b, G64_FORGE_MOVE, 0x0005, p0, p1);
        g64_forge_client_close(&b);
        pump(&b, 2);
        g64_forge_client_edit(&a, G64_FORGE_MOVE, 0x0005, p1, p0);
        g64_forge_client_close(&a);
        hostMade = 0x0096;
        ok = g64_forge_client_add(&a, 0x0005, at) && a.undo[a.undoCount - 1].ref == G64_FORGE_NO_REF;
        pump(&a, 1);
        ok &= a.undo[a.undoCount - 2].stale == 0 && a.undo[a.undoCount - 3].stale == 1 &&
              a.undo[a.undoCount - 1].stale == 0;
        pump(&a, 1);
        ok &= a.undoCount == before + 3 && a.undo[a.undoCount - 1].ref == 0x0096 && a.undo[a.undoCount - 1].stale == 0;
        a.undoResult = -1;
        ok &= g64_forge_client_undo(&a);
        pump(&a, 1);
        ok &= a.undoResult == G64_FORGE_DONE && sent.edit.op == G64_FORGE_DELETE && sent.edit.ref == 0x0096;
        check(ok, "an add that waits is not marked by another object's answer, and its undo deletes what it made");
    }
    {
        /* An undo that the game doesn't carry out (the object is locked) leaves its step. It can be tried again. */
        int steps = a.undoCount, redos;
        gameSays = 0;
        a.undoResult = -1;
        ok = g64_forge_client_undo(&a);
        pump(&a, 1);
        ok &= a.undoResult == G64_FORGE_NOTHING && a.undoKind == 1 && a.undoCount == steps;
        gameSays = 1;
        a.undoResult = -1;
        ok &= g64_forge_client_undo(&a);
        pump(&a, 1);
        ok &= a.undoResult == G64_FORGE_DONE && a.undoCount == steps - 1 && a.redoCount >= 1;
        /* The same for a redo. A step that no later try would carry out is taken out by the caller. */
        redos = a.redoCount;
        gameSays = 0;
        a.undoResult = -1;
        ok &= g64_forge_client_redo(&a);
        pump(&a, 1);
        ok &= a.undoResult == G64_FORGE_NOTHING && a.undoKind == 2 && a.redoCount == redos;
        g64_forge_client_forget(&a, 2);
        ok &= a.redoCount == redos - 1;
        gameSays = 1;
        check(ok, "an undo or a redo that the game didn't carry out keeps its step, until the caller ends it");
    }
    g64_forge_host_free(hostFor);
}

int main(void) {
    messages();
    host_side();
    player_side();
    adds_and_deletes();
    printf("%s the Forge's messages, host and history\n", failures ? "FAIL" : "ok  ");
    return failures != 0;
}
