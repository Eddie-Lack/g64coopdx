/* A libFuzzer target for solo's save file read from outside the game (src/client/soloslots.c). The input is a save
 * file as it may be on disk: any length, any bytes. The reader must keep every number in range, and CHOSIS must be
 * there. A merge of the file's own progress changes nothing. A merge of any progress keeps every byte outside the
 * slot's levels, garibs, hub and checksum, and the slot reads back with a right checksum.
 *
 * Build and run: make fuzz-soloslots (clang with -fsanitize=fuzzer). */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/client/soloslots.h"

static const char cart[4] = {'G', 'L', 'V', 'R'};

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    g64_slot_info info[G64_SLOTS], again[G64_SLOTS];
    uint8_t file[G64_SLOTS_SIZE], before[G64_SLOTS_SIZE];
    g64_progress p;
    int i, k, n;
    /* The first 4 bytes are the cartridge id half the time: then the slots are read. */
    memset(file, 0, sizeof file);
    memcpy(file, data, size < sizeof file ? size : sizeof file);
    if (size > 0 && (data[0] & 1))
        memcpy(file, cart, 4);
    n = g64_slots_read(file, size < sizeof file ? size : sizeof file, cart, info);
    if (n < 1 || n > G64_SLOTS || !info[G64_SLOT_CHOSIS].used)
        abort();
    for (i = 0; i < G64_SLOTS; i++) {
        const g64_slot_info *o = &info[i];
        if (!o->used)
            continue;
        if (o->progress.levels & ~G64_SLOT_ALL_LEVELS || o->progress.all_garibs & ~G64_SLOT_ALL_LEVELS ||
            o->progress.hub_target > G64_MAX_HUB || o->progress.hub_level > G64_MAX_HUB || o->levels_done < 0 ||
            o->levels_done > 30 || memchr(o->name, 0, sizeof o->name) == NULL)
            abort();
        for (k = 0; o->name[k]; k++)
            if (!((o->name[k] >= 'A' && o->name[k] <= 'Z') || (o->name[k] >= '0' && o->name[k] <= '9') ||
                  o->name[k] == '-'))
                abort();
    }
    if (size < sizeof file)
        return 0;
    /* A whole file: each slot takes its own progress (no change), then progress from the input's tail. */
    for (i = 0; i < G64_SLOTS; i++) {
        memcpy(before, file, sizeof file);
        if (info[i].used && i != G64_SLOT_CHOSIS && g64_slots_merge(file, cart, i, &info[i].progress) != 0)
            abort();
        if (memcmp(before, file, sizeof file) != 0)
            abort();
    }
    memset(&p, 0, sizeof p);
    if (size >= sizeof file + 10) {
        const uint8_t *t = data + sizeof file;
        p.levels = (uint32_t)t[0] | (uint32_t)t[1] << 8 | (uint32_t)t[2] << 16 | (uint32_t)t[3] << 24;
        p.all_garibs = (uint32_t)t[4] | (uint32_t)t[5] << 8 | (uint32_t)t[6] << 16 | (uint32_t)t[7] << 24;
        p.hub_target = t[8];
        p.hub_level = t[9];
    }
    for (i = 0; i < G64_SLOTS; i++) {
        size_t at = 0xF8 + 0x1C * (size_t)i, b;
        memcpy(before, file, sizeof file);
        if (g64_slots_merge(file, cart, i, &p) == 0) {
            if (memcmp(before, file, sizeof file) != 0)
                abort();
            continue;
        }
        if (!info[i].used || i == G64_SLOT_CHOSIS)
            abort();
        for (b = 0; b < sizeof file; b++) {
            int mine = (b >= at + 4 && b < at + 12) || b == at + 0x12 || b == at + 0x13 ||
                       (b >= 0x1A0 + 4 * (size_t)i && b < 0x1A4 + 4 * (size_t)i);
            if (!mine && file[b] != before[b])
                abort();
        }
        g64_slots_read(file, sizeof file, cart, again);
        if (!again[i].used || (again[i].progress.levels & info[i].progress.levels) != info[i].progress.levels)
            abort();
    }
    return 0;
}
