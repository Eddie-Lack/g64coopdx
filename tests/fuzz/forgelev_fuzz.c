/* A libFuzzer target for the Forge's level writer (src/client/forgelev.c) and the level editor's canvas
 * (src/client/canvas.c). The input is a count of objects, the objects' fields, and a level file. The writer must fail
 * or give a file that passes the structure check, whose first word is its size. A level without objects must come
 * back with the same bytes. The canvas's strip must fail or give such a file too, no larger than the input, which a
 * second strip leaves as it is.
 *
 * Build and run: make fuzz (clang with -fsanitize=fuzzer). */
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/client/canvas.h"
#include "../../src/client/forgelev.h"
#include "../../src/client/levcheck.h"

/* A garib group with a garib, or nothing, by the low bit of what. */
static int tokens(uint16_t what, const float pos[3], float yaw, uint8_t *out, int max) {
    static const uint8_t group[6] = {0, 133, 0, 0, 0, 1};
    int k;
    (void)yaw;
    if (!(what & 1) || max < 26)
        return (what & 2) ? -5 : 0;
    memcpy(out, group, 6);
    out[6] = 0, out[7] = 134;
    for (k = 0; k < 3; k++) {
        uint32_t v;
        memcpy(&v, &pos[k], 4);
        out[8 + 4 * k] = (uint8_t)(v >> 24);
        out[9 + 4 * k] = (uint8_t)(v >> 16);
        out[10 + 4 * k] = (uint8_t)(v >> 8);
        out[11 + 4 * k] = (uint8_t)v;
    }
    out[20] = 0, out[21] = (uint8_t)((what >> 2) & 3);
    out[22] = out[23] = 0;
    return 24;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    static G64ForgeObject objs[16];
    uint8_t *file, *out = NULL;
    size_t n = 0, at = 0, i;
    int count, changes = 0;
    const char *why;
    if (size < 1)
        return 0;
    count = data[0] % 17;
    data++, size--;
    memset(objs, 0, sizeof objs);
    for (i = 0; i < (size_t)count; i++) {
        G64ForgeObject *o = &objs[i];
        if (size < 24)
            return 0;
        o->kind = data[0];
        o->state = data[1];
        o->flags = data[2];
        o->what = (uint16_t)(data[3] | data[4] << 8);
        o->fileAt = (uint32_t)(data[5] | data[6] << 8);
        memcpy(o->anchor, data + 7, 12);
        memcpy(&o->qy, data + 19, 4);
        o->qw = data[23] ? 1.0f : 0.0f;
        memcpy(&o->startYaw, data + 19, 4);
        data += 24, size -= 24;
    }
    if (size == 0)
        return 0;
    file = malloc(size);
    if (!file)
        return 0;
    memcpy(file, data, size);
    if (size >= 8 && (data[size - 1] & 3) != 0) {
        file[0] = (uint8_t)(size >> 24);
        file[1] = (uint8_t)(size >> 16);
        file[2] = (uint8_t)(size >> 8);
        file[3] = (uint8_t)size;
    }
    why = g64_forge_level_write(file, size, objs, count, tokens, &out, &n, &changes);
    if (why) {
        if (out)
            __builtin_trap();
    } else {
        if (!out || n < 8 || n > 1024 * 1024 || g64_lev_check(out, n, NULL, NULL, &at) != NULL ||
            ((size_t)out[0] << 24 | (size_t)out[1] << 16 | (size_t)out[2] << 8 | out[3]) != n)
            __builtin_trap();
        if (changes == 0 && (n != size || memcmp(out, file, n) != 0))
            __builtin_trap();
    }
    free(out);
    out = NULL;
    why = g64_forge_level_write(file, size, NULL, 0, tokens, &out, &n, &changes);
    if (!why && (n != size || memcmp(out, file, n) != 0))
        __builtin_trap();
    free(out);
    out = NULL;
    why = g64_canvas_strip(file, size, &out, &n, &changes);
    if (why) {
        if (out)
            __builtin_trap();
    } else {
        uint8_t *again = NULL;
        size_t m = 0;
        int dropped = -1;
        if (!out || n > size || g64_lev_check(out, n, NULL, NULL, &at) != NULL ||
            ((size_t)out[0] << 24 | (size_t)out[1] << 16 | (size_t)out[2] << 8 | out[3]) != n)
            __builtin_trap();
        if (g64_canvas_strip(out, n, &again, &m, &dropped) != NULL || dropped != 0 || m != n ||
            memcmp(again, out, n) != 0)
            __builtin_trap();
        free(again);
    }
    free(out);
    free(file);
    return 0;
}
