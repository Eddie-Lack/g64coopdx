/* A level pack (pack.h). */
#include "pack.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <sys/stat.h>
#endif

#include "../../third_party/monocypher/monocypher.h"
#include "levcheck.h"
#include "../../weemitt/src/port/u8file.h"

/* One "key=value" line of the manifest, without its end. Returns 0, or -1. seen has a bit for each key so far. */
static int manifest_line(const char *line, size_t len, g64_pack *out, unsigned *seen) {
    size_t i;
    if (len > 7 && memcmp(line, "format=", 7) == 0) {
        if ((*seen & 1) || len != 8 || line[7] != '1')
            return -1;
        *seen |= 1;
        return 0;
    }
    if (len > 5 && memcmp(line, "name=", 5) == 0) {
        if ((*seen & 2) || len - 5 > G64_PACK_NAME)
            return -1;
        for (i = 5; i < len; i++)
            if (line[i] < 32 || line[i] > 126)
                return -1;
        memcpy(out->name, line + 5, len - 5);
        out->name[len - 5] = 0;
        *seen |= 2;
        return 0;
    }
    if (len > 6 && memcmp(line, "level=", 6) == 0) {
        int v = 0;
        if ((*seen & 4) || len - 6 > 2)
            return -1;
        for (i = 6; i < len; i++) {
            if (line[i] < '0' || line[i] > '9')
                return -1;
            v = v * 10 + (line[i] - '0');
        }
        /* No leading zero: one way to write each number. */
        if (v >= G64_PACK_LEVELS || (len - 6 == 2 && line[6] == '0'))
            return -1;
        out->level = v;
        *seen |= 4;
        return 0;
    }
    return -1;
}

int g64_pack_parse_manifest(const uint8_t *d, size_t n, g64_pack *out) {
    g64_pack p;
    unsigned seen = 0;
    size_t at = 0;
    if (!d || !out || n == 0 || n > G64_PACK_MANIFEST_MAX)
        return -1;
    memset(&p, 0, sizeof p);
    while (at < n) {
        size_t end = at, len;
        while (end < n && d[end] != '\n')
            end++;
        /* Every line ends with a line feed alone. A carriage return is refused like any other control character. A
           manifest has one way to be written: the pack's id is a hash of the file's bytes. */
        if (end == n)
            return -1;
        len = end - at;
        if (manifest_line((const char *)d + at, len, &p, &seen) != 0)
            return -1;
        at = end + 1;
    }
    /* format and name are needed. A pack without level= has no level file: its script plays in the game's own
       levels. */
    if ((seen & 3) != 3)
        return -1;
    memcpy(out->name, p.name, sizeof out->name);
    out->level = (seen & 4) ? p.level : -1;
    return 0;
}

int g64_pack_check_level(const uint8_t *lev, size_t n) {
    uint32_t size;
    if (!lev || n < 8 || n > G64_PACK_LEVEL_MAX)
        return -1;
    size = (uint32_t)lev[0] << 24 | (uint32_t)lev[1] << 16 | (uint32_t)lev[2] << 8 | lev[3];
    return size == n ? 0 : -1;
}

static void hash_file(crypto_blake2b_ctx *ctx, const char *name, const uint8_t *d, size_t n) {
    uint8_t len[4] = {(uint8_t)n, (uint8_t)(n >> 8), (uint8_t)(n >> 16), (uint8_t)(n >> 24)};
    crypto_blake2b_update(ctx, (const uint8_t *)name, strlen(name) + 1);
    crypto_blake2b_update(ctx, len, sizeof len);
    crypto_blake2b_update(ctx, d, n);
}

static uint32_t rom_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/* The ROM offset that two instructions of the game's code load: "lui REG, high" and then "addiu REG, REG, low" or
 * "ori REG, REG, low". The game's loader has such a pair for the start of the level files and one for their end,
 * and Glovebox changes them when it moves the files. Returns 0 when the words at that place aren't such a pair, or
 * the address isn't in the cartridge. */
static uint32_t code_pointer(const uint8_t *rom, size_t size, size_t at) {
    uint32_t hi, lo, addr, op;
    if (size < 8 || at > size - 8)
        return 0;
    hi = rom_be32(rom + at);
    lo = rom_be32(rom + at + 4);
    /* The second instruction is "addiu" in the game's own ROM, which adds a signed low half, and "ori" in a ROM
     * that Glovebox built, which puts in an unsigned one. */
    op = lo >> 26;
    if ((hi >> 26) != 0x0F || (op != 0x09 && op != 0x0D) || ((hi >> 16) & 31) != ((lo >> 16) & 31) ||
        ((lo >> 21) & 31) != ((lo >> 16) & 31))
        return 0;
    addr = ((hi & 0xFFFF) << 16) + (lo & 0xFFFF) - ((op == 0x09 && (lo & 0x8000)) ? 0x10000u : 0u);
    /* The cartridge is at 0xB0000000 in the game's addresses. */
    if ((addr >> 28) != 0xB)
        return 0;
    return addr & 0x0FFFFFFF;
}

/* Where the game's code keeps the two pairs (weemitt's LoadLandscapeFile; the ROM's map in libgarib's formats). */
#define LEVELS_START_CODE 341164
#define LEVELS_END_CODE 341348

const char *g64_pack_level_from_rom(const uint8_t *rom, size_t size, int num, size_t *at, size_t *levSize) {
    uint32_t pos, end, n;
    int i;
    if (size < 0x1000 || rom_be32(rom) != 0x80371240u)
        return "this isn't a ROM in the .z64 byte order";
    if (num < 0 || num >= G64_PACK_LEVELS)
        return "the game has no level with that number";
    pos = code_pointer(rom, size, LEVELS_START_CODE);
    end = code_pointer(rom, size, LEVELS_END_CODE);
    if (pos == 0 || end == 0 || pos >= end || end > size)
        return "the ROM's code doesn't say where the level files are";
    for (i = 0;; i++) {
        if (end - pos < 8)
            return "the ROM has no level file with that number";
        n = rom_be32(rom + pos);
        if (n < 8 || n > end - pos)
            return "a level file in the ROM has a wrong size";
        if (i == num)
            break;
        pos += n;
    }
    if (n > G64_PACK_LEVEL_MAX)
        return "the level file is too large for a pack";
    *at = pos;
    *levSize = n;
    return NULL;
}

int g64_pack_check_script(const uint8_t *script, size_t n) {
    if (!script || n < 1 || n > G64_PACK_SCRIPT_MAX || script[0] == 0x1B)
        return -1;
    return memchr(script, 0, n) ? -1 : 0;
}

void g64_pack_make_id(const uint8_t *manifest, size_t manifestSize, const uint8_t *lev, size_t levSize,
                      const uint8_t *script, size_t scriptSize, const uint8_t *models, size_t modelsSize,
                      uint8_t id[G64_PACK_ID]) {
    static const char head[] = "g64pack 1";
    uint8_t hash[32];
    crypto_blake2b_ctx ctx;
    crypto_blake2b_init(&ctx, sizeof hash);
    crypto_blake2b_update(&ctx, (const uint8_t *)head, sizeof head);
    hash_file(&ctx, "pack.txt", manifest, manifestSize);
    if (lev)
        hash_file(&ctx, "level.lev", lev, levSize);
    if (script)
        hash_file(&ctx, "script.lua", script, scriptSize);
    if (models)
        hash_file(&ctx, "models.bin", models, modelsSize);
    crypto_blake2b_final(&ctx, hash);
    memcpy(id, hash, G64_PACK_ID);
}

/* Reads a whole file of at most max bytes. Returns its bytes (the caller frees them), or NULL. */
static uint8_t *read_file(const char *dir, const char *name, size_t max, size_t *size) {
    char path[1024];
    uint8_t *d;
    size_t n;
    FILE *f;
    if (snprintf(path, sizeof path, "%s/%s", dir, name) >= (int)sizeof path)
        return NULL;
    f = u8_fopen(path, "rb");
    if (!f)
        return NULL;
    d = malloc(max + 1);
    n = d ? fread(d, 1, max + 1, f) : 0;
    fclose(f);
    if (!d || n == 0 || n > max) {
        free(d);
        return NULL;
    }
    *size = n;
    return d;
}

static uint8_t *copy_bytes(const uint8_t *d, size_t n) {
    uint8_t *c = malloc(n ? n : 1);
    if (c && n)
        memcpy(c, d, n);
    return c;
}

const char *g64_pack_check_models(const uint8_t *models, size_t n, const g64_pack_banks *banks, G64Models *info,
                                  size_t *at) {
    G64Models m;
    size_t where = 0;
    const char *why;
    if (!models || n == 0 || n > G64_PACK_MODELS_MAX) {
        why = "models.bin is empty or larger than 4 MiB plus its header";
    } else {
        why = g64_models_check(models, n, banks ? banks->exists : NULL, banks ? banks->user : NULL, &m, &where);
        if (!why && banks && banks->rom)
            why = g64_models_check_rom(models, n, banks->rom, &where);
    }
    if (at)
        *at = why ? where : 0;
    if (!why && info)
        *info = m;
    return why;
}

int g64_pack_from_bytes(const uint8_t *manifest, size_t manifestSize, const uint8_t *lev, size_t levSize,
                        const uint8_t *script, size_t scriptSize, const uint8_t *models, size_t modelsSize,
                        const g64_pack_banks *banks, int strict, g64_pack *out, char *err, size_t errSize) {
    G64Models info;
    memset(&info, 0, sizeof info);
    memset(out, 0, sizeof *out);
    out->level = -1;
    if (!manifest || manifestSize > G64_PACK_MANIFEST_MAX || g64_pack_parse_manifest(manifest, manifestSize, out) != 0) {
        memset(out, 0, sizeof *out);
        out->level = -1;
        snprintf(err, errSize, "the level pack's pack.txt isn't as it must be (format=1, name=, level=)");
        return -1;
    }
    if (out->level < 0) {
        /* A pack of a script alone: no level file and no models, which only a level of the pack's own places. */
        if (lev || levSize || models || !script) {
            memset(out, 0, sizeof *out);
            out->level = -1;
            snprintf(err, errSize,
                     lev || levSize ? "the level pack has a level.lev, but its pack.txt names no level"
                     : models       ? "the level pack has a models.bin, but no level"
                                    : "the level pack has neither a level nor a script");
            return -1;
        }
    } else if (g64_pack_check_level(lev, levSize) != 0) {
        memset(out, 0, sizeof *out);
        out->level = -1;
        snprintf(err, errSize, "the level pack has no level.lev, or it isn't a level file");
        return -1;
    }
    if (script && g64_pack_check_script(script, scriptSize) != 0) {
        memset(out, 0, sizeof *out);
        out->level = -1;
        snprintf(err, errSize, "the level pack's script.lua is empty, too long, or not Lua source text");
        return -1;
    }
    if (models) {
        size_t at = 0;
        const char *why = g64_pack_check_models(models, modelsSize, banks, &info, &at);
        if (why) {
            memset(out, 0, sizeof *out);
            out->level = -1;
            snprintf(err, errSize, "the level pack's models.bin didn't pass the check: %s (at byte %u)", why,
                     (unsigned)at);
            return -1;
        }
    }
    if (strict && lev) {
        size_t at = 0;
        const char *why = g64_lev_check(lev, levSize, NULL, NULL, &at);
        if (why) {
            memset(out, 0, sizeof *out);
            out->level = -1;
            snprintf(err, errSize, "the level file didn't pass the check: %s (at byte %u)", why, (unsigned)at);
            return -1;
        }
    }
    out->manifest = copy_bytes(manifest, manifestSize);
    out->manifestSize = manifestSize;
    if (lev) {
        out->lev = copy_bytes(lev, levSize);
        out->levSize = levSize;
    }
    if (script) {
        out->script = copy_bytes(script, scriptSize);
        out->scriptSize = scriptSize;
    }
    if (models) {
        out->models = copy_bytes(models, modelsSize);
        out->modelsSize = modelsSize;
        out->modelsInfo = info;
    }
    if (!out->manifest || (lev && !out->lev) || (script && !out->script) || (models && !out->models)) {
        g64_pack_free(out);
        snprintf(err, errSize, "no memory for the level pack");
        return -1;
    }
    g64_pack_make_id(manifest, manifestSize, lev, levSize, script, scriptSize, models, modelsSize, out->id);
    return 0;
}

uint8_t *g64_pack_blob(const g64_pack *p, size_t *size) {
    size_t n = p->manifestSize + p->levSize + p->scriptSize + p->modelsSize;
    uint8_t *b;
    *size = 0;
    if (!p->manifest || n == 0)
        return NULL;
    b = (uint8_t *)malloc(n);
    if (!b)
        return NULL;
    memcpy(b, p->manifest, p->manifestSize);
    if (p->lev)
        memcpy(b + p->manifestSize, p->lev, p->levSize);
    if (p->script)
        memcpy(b + p->manifestSize + p->levSize, p->script, p->scriptSize);
    if (p->models)
        memcpy(b + p->manifestSize + p->levSize + p->scriptSize, p->models, p->modelsSize);
    *size = n;
    return b;
}

int g64_pack_from_blob(const uint8_t *blob, size_t n, size_t manifestSize, size_t levSize, size_t scriptSize,
                       size_t modelsSize, const g64_pack_banks *banks, int strict, g64_pack *out, char *err,
                       size_t errSize) {
    /* Each size is at most its file's limit before they are added, so the sum can't wrap. */
    if (!blob || manifestSize > G64_PACK_MANIFEST_MAX || levSize > G64_PACK_LEVEL_MAX ||
        scriptSize > G64_PACK_SCRIPT_MAX || modelsSize > G64_PACK_MODELS_MAX ||
        manifestSize + levSize + scriptSize + modelsSize != n) {
        memset(out, 0, sizeof *out);
        out->level = -1;
        snprintf(err, errSize, "the level pack's sizes don't add up to its bytes");
        return -1;
    }
    /* A part of size 0 is a part the pack lacks: g64_pack_from_bytes takes NULL for it. */
    return g64_pack_from_bytes(blob, manifestSize, levSize ? blob + manifestSize : NULL, levSize,
                               scriptSize ? blob + manifestSize + levSize : NULL, scriptSize,
                               modelsSize ? blob + manifestSize + levSize + scriptSize : NULL, modelsSize, banks,
                               strict, out, err, errSize);
}

int g64_pack_from_download(const uint8_t *blob, size_t n, size_t manifestSize, size_t levSize, size_t scriptSize,
                           size_t modelsSize, const uint8_t id[G64_PACK_ID], const char *name,
                           const g64_pack_banks *banks, g64_pack *out, char *err, size_t errSize) {
    if (modelsSize && (!banks || !banks->rom)) {
        memset(out, 0, sizeof *out);
        out->level = -1;
        snprintf(err, errSize, "there's no index of the ROM's banks to check the level pack's models with");
        return -1;
    }
    if (g64_pack_from_blob(blob, n, manifestSize, levSize, scriptSize, modelsSize, banks, 1, out, err, errSize) != 0)
        return -1;
    if (memcmp(out->id, id, G64_PACK_ID) != 0 || strcmp(out->name, name) != 0) {
        g64_pack_free(out);
        snprintf(err, errSize, "it isn't the pack the host named");
        return -1;
    }
    return 0;
}

int g64_pack_may_send(const g64_pack *p, const uint8_t *rom, size_t romSize, const g64_pack_banks *banks, char *err,
                      size_t errSize) {
    const char *why;
    size_t at = 0;
    int num;
    if (!p->manifest) {
        snprintf(err, errSize, "there's no pack");
        return -1;
    }
    /* A pack of a script alone holds no level: its script was checked when it was read. */
    if (!p->lev)
        return 0;
    num = g64_pack_rom_level(p, rom, romSize);
    if (num >= 0) {
        snprintf(err, errSize, "the pack's level is level %d of the ROM", num);
        return -1;
    }
    num = g64_pack_rom_derived(p, rom, romSize);
    if (num >= 0) {
        snprintf(err, errSize, "the pack's level holds most of level %d of the ROM", num);
        return -1;
    }
    why = g64_pack_check_strict(p, &at);
    if (why) {
        snprintf(err, errSize, "the pack's level file doesn't pass the check (%s)", why);
        return -1;
    }
    if (p->models) {
        G64Models found;
        if (!banks || !banks->rom) {
            snprintf(err, errSize, "there's no index of the ROM's banks to check the pack's models with");
            return -1;
        }
        why = g64_pack_check_models(p->models, p->modelsSize, banks, &found, &at);
        if (why) {
            snprintf(err, errSize, "the pack's models.bin doesn't pass the check (%s, at byte %u)", why,
                     (unsigned)at);
            return -1;
        }
    }
    return 0;
}

/* Reads an optional file. Returns 0 when it isn't there (data stays NULL) or was read, and -1 when it is there but
 * is empty, can't be read or is larger than max. */
static int read_optional(const char *dir, const char *name, size_t max, uint8_t **data, size_t *size) {
    char path[1024];
    FILE *f = NULL;
    *data = NULL;
    *size = 0;
    if (snprintf(path, sizeof path, "%s/%s", dir, name) < (int)sizeof path)
        f = u8_fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    *data = read_file(dir, name, max, size);
    return *data ? 0 : -1;
}

int g64_pack_load(const char *dir, const g64_pack_banks *banks, g64_pack *out, char *err, size_t errSize) {
    size_t manifestSize = 0, levSize = 0, scriptSize = 0, modelsSize = 0;
    uint8_t *manifest, *lev = NULL, *script = NULL, *models = NULL;
    int r = -1;
    memset(out, 0, sizeof *out);
    out->level = -1;
    manifest = read_file(dir, "pack.txt", G64_PACK_MANIFEST_MAX, &manifestSize);
    if (!manifest) {
        snprintf(err, errSize, "the level pack has no pack.txt, or it is too long");
        return -1;
    }
    if (read_optional(dir, "level.lev", G64_PACK_LEVEL_MAX, &lev, &levSize) != 0) {
        /* level.lev is optional too: pack.txt says whether the pack must have one. */
        snprintf(err, errSize, "the level pack's level.lev is empty or too long");
    } else if (read_optional(dir, "script.lua", G64_PACK_SCRIPT_MAX, &script, &scriptSize) != 0) {
        /* The script and the models are optional: a file that is there must be one. */
        snprintf(err, errSize, "the level pack's script.lua is empty, too long, or not Lua source text");
    } else if (read_optional(dir, "models.bin", G64_PACK_MODELS_MAX, &models, &modelsSize) != 0) {
        snprintf(err, errSize, "the level pack's models.bin is empty, or larger than 4 MiB plus its header");
    } else {
        r = g64_pack_from_bytes(manifest, manifestSize, lev, levSize, script, scriptSize, models, modelsSize, banks, 0,
                                out, err, errSize);
    }
    free(manifest);
    free(lev);
    free(script);
    free(models);
    return r;
}

const char *g64_pack_check_strict(const g64_pack *p, size_t *at) {
    size_t where = 0;
    const char *why = !p || !p->lev ? "there's no level file"
                      : g64_lev_check(p->lev, p->levSize, NULL, NULL, &where);
    if (at)
        *at = where;
    return why;
}

/* The tokens whose fields hold an object id, and the id's offset in the fields (pack.h). Token numbers are weemitt's
   enum Token. */
enum { TOKEN_PLATFORM = 98, TOKEN_DESTRUCTIBLE = 101, TOKEN_ROPEBRIDGE = 141, TOKEN_ORBITBRIDGE = 143,
       TOKEN_SINEBRIDGE = 144, TOKEN_BACKGROUND = 145, TOKEN_LANDSCAPE = 146, TOKEN_WATER = 160, TOKEN_CAMEO_OBJ = 188 };

static int id_offset(int token) {
    switch (token) {
    case TOKEN_PLATFORM: case TOKEN_BACKGROUND: case TOKEN_LANDSCAPE: case TOKEN_CAMEO_OBJ:
        return 0;
    case TOKEN_SINEBRIDGE:
        return 4;
    case TOKEN_DESTRUCTIBLE: case TOKEN_ROPEBRIDGE:
        return 6;
    case TOKEN_ORBITBRIDGE:
        return 8;
    case TOKEN_WATER:
        return 38;
    default:
        return -1;
    }
}

typedef struct {
    size_t *at;
    size_t count, cap;
    int oom;
} id_places;

/* levcheck calls this before it checks the token's length, so it only notes where each id token starts. */
static void note_id_token(void *user, size_t offset, int token) {
    id_places *w = user;
    if (id_offset(token) < 0 || w->oom)
        return;
    if (w->count == w->cap) {
        size_t cap = w->cap ? w->cap * 2 : 64;
        size_t *at = realloc(w->at, cap * sizeof *at);
        if (!at) {
            w->oom = 1;
            return;
        }
        w->at = at;
        w->cap = cap;
    }
    w->at[w->count++] = offset;
}

const char *g64_lev_object_ids(const uint8_t *lev, size_t n, g64_lev_id_fn fn, void *user, size_t *at) {
    id_places w;
    const char *why;
    size_t i;
    memset(&w, 0, sizeof w);
    why = g64_lev_check(lev, n, note_id_token, &w, at);
    if (!why && w.oom)
        why = "out of memory";
    /* The check has passed: every token's fields lie inside the file. */
    for (i = 0; !why && i < w.count; i++) {
        int token = (lev[w.at[i]] << 8) | lev[w.at[i] + 1];
        fn(user, w.at[i], token, rom_be32(lev + w.at[i] + 2 + id_offset(token)));
    }
    free(w.at);
    return why;
}

typedef struct {
    const uint8_t *models;
    const G64Models *info;
    const g64_level_banks *banks;
    g64_bank_has_fn has;
    void *user;
    const char *why;
    size_t at;
} id_rule;

/* 1 when the pack's own object bank's directory has the id. models.bin passed its check, so the directory's
   numEntries entries of 8 bytes lie in the bank. */
static int pack_has(const id_rule *r, uint32_t id) {
    unsigned i;
    if (!r->models || !r->info || r->info->objSize == 0)
        return 0;
    for (i = 0; i < r->info->numEntries; i++)
        if (rom_be32(r->models + r->info->objAt + 8 * (size_t)i) == id)
            return 1;
    return 0;
}

static void apply_id_rule(void *user, size_t offset, int token, uint32_t id) {
    id_rule *r = user;
    unsigned i;
    int found = 0;
    if (r->why)
        return;
    /* A broken platform's debris with id 0 has no object, as in the game's own levels. */
    if (token == TOKEN_DESTRUCTIBLE && id == 0)
        return;
    if (pack_has(r, id)) {
        if (token == TOKEN_CAMEO_OBJ) {
            r->why = "a CAMEO_OBJ names one of the pack's own models: the game animates a cameo, and a pack's model "
                     "has no animation";
            r->at = offset;
        }
        return;
    }
    for (i = 0; !found && r->banks && i < r->banks->count && i < G64_LEVEL_BANKS_MAX; i++)
        found = r->has(r->user, r->banks->num[i], id);
    for (i = 0; !found && r->info && i < r->info->numObj && i < G64_MODELS_RETAIL_MAX; i++)
        found = r->has(r->user, r->info->obj[i], id);
    if (!found) {
        r->why = "the level names an object that is in no bank the level has: not in the level's own banks, the "
                 "pack's models or the retail banks it names";
        r->at = offset;
    }
}

const char *g64_pack_check_ids(const uint8_t *lev, size_t levSize, const uint8_t *models, const G64Models *info,
                               const g64_level_banks *banks, g64_bank_has_fn has, void *user, size_t *at) {
    id_rule r;
    size_t where = 0;
    const char *why;
    memset(&r, 0, sizeof r);
    r.models = models;
    r.info = models ? info : NULL;
    r.banks = banks;
    r.has = has;
    r.user = user;
    why = g64_lev_object_ids(lev, levSize, apply_id_rule, &r, &where);
    if (!why && r.why) {
        why = r.why;
        where = r.at;
    }
    *at = where;
    return why;
}

const char *g64_pack_check_level_ids(const g64_pack *p, const g64_level_banks *banks, g64_bank_has_fn has, void *user,
                                     size_t *at) {
    *at = 0;
    if (!p || !p->lev)
        return "there's no level file";
    return g64_pack_check_ids(p->lev, p->levSize, p->models, &p->modelsInfo, banks, has, user, at);
}

int g64_pack_rom_level(const g64_pack *p, const uint8_t *rom, size_t size) {
    int num;
    if (!p || !p->lev || !rom)
        return -1;
    for (num = 0; num < G64_PACK_LEVELS; num++) {
        size_t at = 0, n = 0;
        if (g64_pack_level_from_rom(rom, size, num, &at, &n) != NULL)
            break;
        if (n == p->levSize && memcmp(rom + at, p->lev, n) == 0)
            return num;
    }
    return -1;
}

/* The tokens of a level file that place something: their hashes, sorted. A token counts when it has 12 bytes of
   fields or more and isn't one that names only an object or an instruction, which two levels may share. */
typedef struct {
    const uint8_t *lev;
    size_t n, last, count, room;
    int lastToken, failed;
    uint64_t *hash;
} placed;

static void placed_add(placed *w, size_t end) {
    size_t size = end - w->last, i;
    uint64_t h = 1469598103934665603ull;
    int t = w->lastToken;
    /* PLATFORM (98) and the three kinds of enemy instruction (154 to 156). */
    if (size < 14 || t == 98 || (t >= 154 && t <= 156))
        return;
    if (w->count == w->room) {
        size_t room = w->room ? w->room * 2 : 256;
        uint64_t *more = realloc(w->hash, room * sizeof *more);
        if (!more) {
            w->failed = 1;
            return;
        }
        w->hash = more;
        w->room = room;
    }
    for (i = w->last; i < end; i++)
        h = (h ^ w->lev[i]) * 1099511628211ull;
    w->hash[w->count++] = h;
}

static void placed_token(void *user, size_t offset, int token) {
    placed *w = user;
    if (w->last)
        placed_add(w, offset);
    w->last = offset;
    w->lastToken = token;
}

static int placed_order(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static int placed_of(const uint8_t *lev, size_t n, placed *w) {
    size_t at = 0;
    memset(w, 0, sizeof *w);
    w->lev = lev;
    w->n = n;
    if (g64_lev_check(lev, n, placed_token, w, &at) != NULL || w->failed) {
        free(w->hash);
        w->hash = NULL;
        return -1;
    }
    qsort(w->hash, w->count, sizeof *w->hash, placed_order);
    return 0;
}

int g64_pack_rom_derived(const g64_pack *p, const uint8_t *rom, size_t size) {
    placed mine, theirs;
    int num, found = -1;
    if (!p || !p->lev || !rom)
        return -1;
    if (placed_of(p->lev, p->levSize, &mine) != 0)
        return -1;
    for (num = 0; num < G64_PACK_LEVELS && found < 0 && mine.count > 0; num++) {
        size_t at = 0, n = 0, i = 0, j = 0, same = 0;
        if (g64_pack_level_from_rom(rom, size, num, &at, &n) != NULL)
            break;
        if (placed_of(rom + at, n, &theirs) != 0)
            continue;
        /* Each of the ROM level's tokens answers for one of the pack's. */
        while (i < mine.count && j < theirs.count) {
            if (mine.hash[i] == theirs.hash[j])
                same++, i++, j++;
            else if (mine.hash[i] < theirs.hash[j])
                i++;
            else
                j++;
        }
        /* The count is of the ROM level's tokens, whatever else the pack holds: objects added to a level don't
           make it less the game's. A level with few tokens counts by its share. */
        if (same >= G64_PACK_DERIVED_MIN ||
            (same >= G64_PACK_DERIVED_FEW && same * G64_PACK_DERIVED_SHARE >= theirs.count))
            found = num;
        free(theirs.hash);
    }
    free(mine.hash);
    return found;
}

void g64_pack_layout_of(const g64_pack *p, size_t romSize, g64_pack_layout *l) {
    memset(l, 0, sizeof *l);
    l->levAt = romSize;
    l->scriptAt = romSize + p->levSize;
    l->size = l->scriptAt + p->scriptSize;
    if (p->models && p->modelsInfo.texSize) {
        l->texAt = (l->size + 7) & ~(size_t)7;
        l->texSize = p->modelsInfo.texSize;
        l->objAt = l->texAt + l->texSize;
        l->objSize = p->modelsInfo.objSize;
        l->size = l->objAt + l->objSize;
    }
}

void g64_pack_layout_fill(const g64_pack *p, const g64_pack_layout *l, uint8_t *buf) {
    memset(buf + l->levAt, 0, l->size - l->levAt);
    if (p->lev)
        memcpy(buf + l->levAt, p->lev, p->levSize);
    if (p->script)
        memcpy(buf + l->scriptAt, p->script, p->scriptSize);
    /* models.bin holds the object bank right after the texture bank. */
    if (l->texSize)
        memcpy(buf + l->texAt, p->models + p->modelsInfo.texAt, l->texSize + l->objSize);
}

/* Makes a folder. Returns 0 when it's there afterwards. */
static int make_dir(const char *path) {
    if (u8_mkdir(path) == 0)
        return 0;
    return errno == EEXIST ? 0 : -1;
}

/* Writes a file through another name, and gives it its own name only when every byte is written and the file is
 * closed: a file with a pack's name is whole. */
static int write_file(const char *dir, const char *name, const uint8_t *d, size_t n) {
    char path[1100], tmp[1100];
    FILE *f;
    int ok;
    if (snprintf(path, sizeof path, "%s/%s", dir, name) >= (int)sizeof path ||
        snprintf(tmp, sizeof tmp, "%s/%s.part", dir, name) >= (int)sizeof tmp)
        return -1;
    f = u8_fopen(tmp, "wb");
    if (!f)
        return -1;
    ok = fwrite(d, 1, n, f) == n;
    ok &= fclose(f) == 0;
    if (ok)
        ok = u8_replace(tmp, path) == 0;
    if (!ok)
        u8_remove(tmp);
    return ok ? 0 : -1;
}

int g64_pack_cache_dir(const char *base, const uint8_t id[G64_PACK_ID], char *out, size_t outSize) {
    static const char hex[] = "0123456789abcdef";
    char name[2 * G64_PACK_ID + 1];
    int i;
    for (i = 0; i < G64_PACK_ID; i++) {
        name[2 * i] = hex[id[i] >> 4];
        name[2 * i + 1] = hex[id[i] & 15];
    }
    name[2 * G64_PACK_ID] = 0;
    if (!base || !base[0] || snprintf(out, outSize, "%s/packs/%s", base, name) >= (int)outSize)
        return -1;
    return 0;
}

/* Writes an optional file of a kept pack, or removes one that the pack doesn't have. */
static int keep_optional(const char *dir, const char *name, const uint8_t *d, size_t n) {
    char path[1100];
    if (d)
        return write_file(dir, name, d, n);
    if (snprintf(path, sizeof path, "%s/%s", dir, name) < (int)sizeof path)
        u8_remove(path);
    return 0;
}

int g64_pack_save(const char *dir, const g64_pack *p, char *err, size_t errSize) {
    if (!dir || !p || !p->manifest) {
        snprintf(err, errSize, "there's no folder to keep the level pack in");
        return -1;
    }
    {
        /* The folder above it, when it isn't there yet. */
        char above[1024];
        const char *cut = strrchr(dir, '/');
        if (cut && cut > dir && (size_t)(cut - dir) < sizeof above) {
            memcpy(above, dir, (size_t)(cut - dir));
            above[cut - dir] = 0;
            make_dir(above);
        }
    }
    if (make_dir(dir) != 0 || write_file(dir, "pack.txt", p->manifest, p->manifestSize) != 0 ||
        keep_optional(dir, "level.lev", p->lev, p->levSize) != 0) {
        snprintf(err, errSize, "the level pack couldn't be written to %s", dir);
        return -1;
    }
    /* The folder may hold what an earlier, cut write left. A script or models that aren't this pack's would change
       the id. */
    if (keep_optional(dir, "script.lua", p->script, p->scriptSize) != 0 ||
        keep_optional(dir, "models.bin", p->models, p->modelsSize) != 0) {
        snprintf(err, errSize, "the level pack couldn't be written to %s", dir);
        return -1;
    }
    return 0;
}

int g64_pack_cache_save(const char *base, const g64_pack *p, char *err, size_t errSize) {
    char packs[1024], dir[1024];
    if (!p || !p->manifest || g64_pack_cache_dir(base, p->id, dir, sizeof dir) != 0 ||
        snprintf(packs, sizeof packs, "%s/packs", base) >= (int)sizeof packs) {
        snprintf(err, errSize, "there's no folder to keep the level pack in");
        return -1;
    }
    if (make_dir(packs) != 0) {
        snprintf(err, errSize, "the level pack couldn't be written to %s", dir);
        return -1;
    }
    return g64_pack_save(dir, p, err, errSize);
}

int g64_pack_make(const char *name, int level, const uint8_t *lev, size_t levSize, const uint8_t *script,
                  size_t scriptSize, const uint8_t *models, size_t modelsSize, const g64_pack_banks *banks,
                  g64_pack *out, char *err, size_t errSize) {
    char manifest[128];
    int n;
    memset(out, 0, sizeof *out);
    out->level = -1;
    if (!name || strlen(name) < 1 || strlen(name) > G64_PACK_NAME || level < 0 || level >= G64_PACK_LEVELS) {
        snprintf(err, errSize, "the pack's name or level can't be used");
        return -1;
    }
    n = snprintf(manifest, sizeof manifest, "format=1\nname=%s\nlevel=%d\n", name, level);
    /* The reader checks the name's characters, the level file's structure and the other parts. */
    return g64_pack_from_bytes((const uint8_t *)manifest, (size_t)n, lev, levSize, script, scriptSize, models,
                               modelsSize, banks, 1, out, err, errSize);
}

int g64_pack_cache_load(const char *base, const uint8_t id[G64_PACK_ID], const g64_pack_banks *banks, g64_pack *out,
                        char *err, size_t errSize) {
    char dir[1024];
    memset(out, 0, sizeof *out);
    out->level = -1;
    if (g64_pack_cache_dir(base, id, dir, sizeof dir) != 0) {
        snprintf(err, errSize, "there's no folder that keeps level packs");
        return -1;
    }
    if (g64_pack_load(dir, banks, out, err, errSize) != 0)
        return -1;
    /* The folder's name is only where to look. The files' own id and the check decide. */
    if (memcmp(out->id, id, G64_PACK_ID) != 0) {
        g64_pack_free(out);
        snprintf(err, errSize, "the kept level pack isn't the one its folder names");
        return -1;
    }
    if (out->lev) {
        size_t at = 0;
        const char *why = g64_pack_check_strict(out, &at);
        if (why) {
            g64_pack_free(out);
            snprintf(err, errSize, "the level file didn't pass the check: %s (at byte %u)", why, (unsigned)at);
            return -1;
        }
    }
    return 0;
}

void g64_pack_free(g64_pack *p) {
    if (p) {
        free(p->manifest);
        free(p->lev);
        free(p->script);
        free(p->models);
        memset(p, 0, sizeof *p);
        p->level = -1;
    }
}

/* The game's levels by number (weemitt's enum Level). */
static const char *const levelNames[G64_PACK_LEVELS] = {
    "Hub 1",          "Hub 2",          "Hub 3",         "Hub 4",           "Hub 5",          "Hub 6",
    "Hub 7",          "Hub 8",          "Crystal cave",  "Training course", "Atlantis 1",     "Atlantis 2",
    "Atlantis 3",     "Atlantis boss",  "Atlantis bonus", "Carnival 1",     "Carnival 2",     "Carnival 3",
    "Carnival boss",  "Carnival bonus", "Pirates 1",     "Pirates 2",       "Pirates 3",      "Pirates boss",
    "Pirates bonus",  "Prehistoric 1",  "Prehistoric 2", "Prehistoric 3",   "Prehistoric boss", "Prehistoric bonus",
    "Fear 1",         "Fear 2",         "Fear 3",        "Fear boss",       "Fear bonus",     "Space 1",
    "Space 2",        "Space 3",        "Space boss 1",  "Space boss, between", "Space boss 3", "Space bonus",
    "Wayroom",        "Presents",       "Flythrough 1",  "Flythrough 2",    "Intro",          "Outro"};

const char *g64_level_name(int level) { return level >= 0 && level < G64_PACK_LEVELS ? levelNames[level] : ""; }
