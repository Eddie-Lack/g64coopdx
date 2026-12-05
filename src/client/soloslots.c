/* Solo's save files (soloslots.h). */
#include "soloslots.h"

#include <string.h>

#define SLOTS_AT 0xF8
#define SLOT_SIZE 0x1C
#define CRCS_AT 0x1A0
#define EMPTY_NAME 13

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

uint32_t g64_slots_crc(const uint8_t *d, size_t n) {
    uint32_t crc = 0;
    size_t i;
    int b;
    for (i = 0; i < n; i++) {
        crc ^= (uint32_t)d[i] << 24;
        for (b = 0; b < 8; b++)
            crc = (crc & 0x80000000u) ? (crc << 1) ^ 0x04C11DB7u : crc << 1;
    }
    return crc;
}

static int count_bits(uint32_t v) {
    int n = 0;
    for (; v; v &= v - 1)
        n++;
    return n;
}

/* The worlds done, as the game works them out when it goes on with a file (ContinueGame): a world is done when its
   boss's bit is set. */
static uint8_t worlds_of(uint32_t levels) {
    uint8_t w = 0;
    int i;
    for (i = 1; i < 7; i++)
        if ((levels >> (i * 5 - 2)) & 1)
            w |= (uint8_t)(1u << i);
    return w;
}

/* 1 when the file has the game's cartridge id and is long enough to hold the files and their checksums. */
static int file_ok(const uint8_t *data, size_t size, const char cart[4]) {
    return data && cart && size >= CRCS_AT + 4 * G64_SLOTS && memcmp(data, cart, 4) == 0;
}

/* 1 when file i's checksum is right and the file has a game. */
static int slot_ok(const uint8_t *data, int i) {
    const uint8_t *s = data + SLOTS_AT + SLOT_SIZE * i;
    return g64_slots_crc(s, SLOT_SIZE) == get32(data + CRCS_AT + 4 * i) && s[0] != EMPTY_NAME;
}

static void chosis(g64_slot_info *o) {
    memset(o, 0, sizeof *o);
    o->used = 1;
    memcpy(o->name, "CHOSIS", 7);
    o->progress.levels = o->progress.all_garibs = G64_SLOT_ALL_LEVELS;
    o->progress.hub_target = o->progress.hub_level = G64_MAX_HUB;
    o->progress.worlds_done = worlds_of(G64_SLOT_ALL_LEVELS);
    o->levels_done = 30;
}

int g64_slots_read(const uint8_t *data, size_t size, const char cart[4], g64_slot_info out[G64_SLOTS]) {
    int i, n = 0, ok = file_ok(data, size, cart);
    for (i = 0; i < G64_SLOTS; i++) {
        g64_slot_info *o = &out[i];
        const uint8_t *s;
        int k;
        if (i == G64_SLOT_CHOSIS) {
            chosis(o);
            n++;
            continue;
        }
        memset(o, 0, sizeof *o);
        if (!ok || !slot_ok(data, i))
            continue;
        s = data + SLOTS_AT + SLOT_SIZE * i;
        o->used = 1;
        /* The name as the game's font draws it: only its letters and digits are kept. */
        for (k = 0; k < 3; k++) {
            char c = (char)s[k];
            o->name[k] = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ? c : c >= 'a' && c <= 'z' ? c - 32 : '-';
        }
        o->name[3] = 0;
        o->progress.levels = get32(s + 4) & G64_SLOT_ALL_LEVELS;
        o->progress.all_garibs = get32(s + 8) & G64_SLOT_ALL_LEVELS;
        o->progress.hub_target = s[0x12] > G64_MAX_HUB ? G64_MAX_HUB : s[0x12];
        o->progress.hub_level = s[0x13] > G64_MAX_HUB ? G64_MAX_HUB : s[0x13];
        o->progress.worlds_done = worlds_of(o->progress.levels);
        o->levels_done = count_bits(o->progress.levels);
        n++;
    }
    return n;
}

int g64_slots_merge(uint8_t data[G64_SLOTS_SIZE], const char cart[4], int slot, const g64_progress *p) {
    uint8_t *s;
    uint32_t levels, garibs;
    uint8_t target, level;
    if (!p || slot < 0 || slot >= G64_SLOTS || slot == G64_SLOT_CHOSIS || !file_ok(data, G64_SLOTS_SIZE, cart) ||
        !slot_ok(data, slot))
        return 0;
    s = data + SLOTS_AT + SLOT_SIZE * slot;
    levels = get32(s + 4) | (p->levels & G64_SLOT_ALL_LEVELS);
    garibs = get32(s + 8) | (p->all_garibs & G64_SLOT_ALL_LEVELS);
    target = s[0x12];
    level = s[0x13];
    if (p->hub_target <= G64_MAX_HUB && p->hub_target > target)
        target = p->hub_target;
    if (p->hub_level <= G64_MAX_HUB && p->hub_level > level)
        level = p->hub_level;
    if (levels == get32(s + 4) && garibs == get32(s + 8) && target == s[0x12] && level == s[0x13])
        return 0;
    put32(s + 4, levels);
    put32(s + 8, garibs);
    s[0x12] = target;
    s[0x13] = level;
    put32(data + CRCS_AT + 4 * slot, g64_slots_crc(s, SLOT_SIZE));
    return 1;
}
