/* g64coopdx: the start screen of the online program. It opens when the program starts without options (from a double
   click): host an online game, join one by its room code, or play alone. It looks like the game's title menu: the
   game's own title screen runs behind it (platform.c) and draws its pages (weemitt's g64title.c). It connects
   through g64coopdx's netplay.c, which keeps the window drawing while it waits. */
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../game/g64title.h"
#include "../game/g64models.h"
#include "g64launcher.h"
#include "prefpath.h"
#include "menu.h"
#include "../../../src/client/netplay.h"
#include "../../../src/client/packdir.h"
#include "u8file.h"
#include "../gfx/gfx.h"
extern "C" {
#include "../../../src/client/soundout.h"
}
#include "../../../src/session/session.h"
extern "C" {
const char *g64_level_name(int level);
}

/* The characters of a room code (the relay's relayCodeChars): no I, O, 0 or 1, which are easy to mix up. */
static const char codeChars[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

/* A room code's character in capitals, or 0 when a room code can't hold it. */
static char code_char(char c) {
    if (c >= 'a' && c <= 'z')
        c = (char)(c - 'a' + 'A');
    return c && strchr(codeChars, c) ? c : 0;
}

/* The characters a controller steps through on a name or a title: those that the game's fonts draw. */
static const char textChars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!'*,-./:? ";

/* The player's colors: a palette, or custom. Each color is chosen (G64_COLOR_SET plus 0xRRGGBB) or automatic (0, the
   color of the player's number). The colors multiply the glove's and the ball's own: white keeps them. The menu's
   words are in capitals, as the game writes its own menu items.

   The player also chooses a model for the glove and one for the ball (g64models.h). The Cross-Stitch palette is
   Cross-Stitch's own model in its own colors: while it's chosen, the glove's model is Cross-Stitch.

   They're kept in colors.txt, in the program's own folder: the palette's number, the two custom colors and the two
   models. */
typedef struct {
    const char *name;
    unsigned glove, ball;
    const char *model; /* the glove's model, by its name in g64models.c, or NULL for the player's choice */
} palette;
static const palette palettes[] = {
    {"AUTOMATIC", 0, 0, NULL},
    {"CLASSIC", G64_COLOR_SET | 0xFFFFFF, G64_COLOR_SET | 0xFFFFFF, NULL},
    {"CROSS-STITCH", G64_COLOR_SET | 0xFFFFFF, G64_COLOR_SET | 0xFFFFFF, "CROSS-STITCH"},
    {"BLUE", G64_COLOR_SET | 0x60A0FF, G64_COLOR_SET | 0x60A0FF, NULL},
    {"GREEN", G64_COLOR_SET | 0x70FF70, G64_COLOR_SET | 0x70FF70, NULL},
    {"YELLOW", G64_COLOR_SET | 0xFFE040, G64_COLOR_SET | 0xFFE040, NULL},
    {"RED", G64_COLOR_SET | 0xFF6060, G64_COLOR_SET | 0xFF6060, NULL},
    {"PURPLE", G64_COLOR_SET | 0xC070FF, G64_COLOR_SET | 0xC070FF, NULL},
    {"ORANGE", G64_COLOR_SET | 0xFFA040, G64_COLOR_SET | 0xFFA040, NULL},
    {"CYAN", G64_COLOR_SET | 0x60FFFF, G64_COLOR_SET | 0x60FFFF, NULL},
};
#define PALETTES ((int)(sizeof palettes / sizeof palettes[0]))
#define CUSTOM PALETTES
static int choice;
static unsigned custom[2] = {G64_COLOR_SET | 0xFFFFFF, G64_COLOR_SET | 0xFFFFFF};
static int models[2]; /* the player's choice for the glove and the ball */
static int colorsLoaded;

/* The model that's drawn for the glove (G64_MODEL_GLOVE) or the ball: the palette's, or the player's choice. */
static int model_of(int kind) {
    int i;
    if (kind == G64_MODEL_GLOVE && choice < CUSTOM && palettes[choice].model) {
        for (i = 0; i < G64ModelCount(kind); i++)
            if (!strcmp(G64ModelLabel(kind, i), palettes[choice].model))
                return i;
    }
    return models[kind] >= 0 && models[kind] < G64ModelCount(kind) ? models[kind] : 0;
}

/* The glove's and the ball's color words, each with its model's number. */
static unsigned color_word(int kind) {
    unsigned c = choice == CUSTOM ? custom[kind] : kind == G64_MODEL_GLOVE ? palettes[choice].glove : palettes[choice].ball;
    return c | ((unsigned)model_of(kind) << G64_MODEL_SHIFT);
}

static void colors_path(char *out, size_t size) {
    char *pref = SDL_GetPrefPath(PORT_PREF_ORG, PORT_PREF_APP);
    snprintf(out, size, "%scolors.txt", pref ? pref : "");
    if (pref)
        SDL_free(pref);
}

static void apply_colors(void) {
    netplay_set_colors(color_word(G64_MODEL_GLOVE), color_word(G64_MODEL_BALL));
}

static void read_colors(void) {
    char path[1024];
    FILE *f;
    int c;
    unsigned g, b;
    int mg = 0, mb = 0;
    colorsLoaded = 1;
    colors_path(path, sizeof path);
    f = u8_fopen(path, "r");
    if (f) {
        /* A file from before the models has three numbers. */
        int n = fscanf(f, "%d %x %x %d %d", &c, &g, &b, &mg, &mb);
        if (n >= 3 && c >= 0 && c <= CUSTOM) {
            choice = c;
            custom[0] = G64_COLOR_SET | (g & 0xFFFFFF);
            custom[1] = G64_COLOR_SET | (b & 0xFFFFFF);
        }
        if (n == 5) {
            models[0] = mg >= 0 && mg < G64ModelCount(G64_MODEL_GLOVE) ? mg : 0;
            models[1] = mb >= 0 && mb < G64ModelCount(G64_MODEL_BALL) ? mb : 0;
        }
        fclose(f);
    }
}

/* The saved colors and models, for this machine's player. */
static void load_colors(void) {
    read_colors();
    apply_colors();
}

static void save_colors(void) {
    char path[1024];
    FILE *f;
    colors_path(path, sizeof path);
    f = u8_fopen(path, "w");
    if (f) {
        fprintf(f, "%d %06x %06x %d %d\n", choice, custom[0] & 0xFFFFFF, custom[1] & 0xFFFFFF, models[0], models[1]);
        fclose(f);
    }
}

/* The player's name, kept in name.txt in the program's own folder. */
static char nameText[17];
static int nameLoaded;

static void name_path(char *out, size_t size) {
    char *pref = SDL_GetPrefPath(PORT_PREF_ORG, PORT_PREF_APP);
    snprintf(out, size, "%sname.txt", pref ? pref : "");
    if (pref)
        SDL_free(pref);
}

static void load_name(void) {
    char path[1024];
    FILE *f;
    nameLoaded = 1;
    /* A name given on the command line stays. */
    if (!netplay_name_chosen()) {
        name_path(path, sizeof path);
        f = u8_fopen(path, "r");
        if (f) {
            if (fgets(nameText, sizeof nameText, f))
                nameText[strcspn(nameText, "\r\n")] = 0;
            fclose(f);
            /* "Player" was the name of everyone who typed none: now such a player is "Player N". */
            if (!strcmp(nameText, "Player"))
                nameText[0] = 0;
        }
        if (nameText[0])
            netplay_set_name(nameText);
    }
    snprintf(nameText, sizeof nameText, "%s", netplay_name());
}

void g64_load_name(void) {
    if (!nameLoaded)
        load_name();
}

void g64_save_name(void) {
    char path[1024];
    FILE *f;
    name_path(path, sizeof path);
    f = u8_fopen(path, "w");
    if (f) {
        fprintf(f, "%s\n", netplay_name());
        fclose(f);
    }
}

static void save_name(void) {
    netplay_set_name(nameText);
    g64_save_name();
}

/* The save file that solo played last (g64_solo_file_played), kept in solo-last.txt as its number, 1 to 6. */
static int soloLast = -2; /* -2 not read yet, -1 none */

static void solo_last_path(char *out, size_t size) {
    char *pref = SDL_GetPrefPath(PORT_PREF_ORG, PORT_PREF_APP);
    snprintf(out, size, "%ssolo-last.txt", pref ? pref : "");
    if (pref)
        SDL_free(pref);
}

static int solo_last(void) {
    if (soloLast == -2) {
        char path[1024];
        FILE *f;
        int n = 0;
        soloLast = -1;
        solo_last_path(path, sizeof path);
        f = u8_fopen(path, "r");
        if (f) {
            if (fscanf(f, "%d", &n) == 1 && n >= 1 && n <= NETPLAY_SAVE_FILES)
                soloLast = n - 1;
            fclose(f);
        }
    }
    return soloLast;
}

void g64_solo_file_played(int slot) {
    char path[1024];
    FILE *f;
    if (slot < 0 || slot >= NETPLAY_SAVE_FILES || slot == solo_last())
        return;
    soloLast = slot;
    solo_last_path(path, sizeof path);
    f = u8_fopen(path, "w");
    if (f) {
        fprintf(f, "%d\n", slot + 1);
        fclose(f);
    }
}

/* The player's other choices, kept in options.txt in the program's own folder: the input delay, and the host's
   choices on HOST GAME (the players, the ball controls, the balls, the worlds, the list and its title). The first
   line holds the numbers, the second the title, the third the pack's folder and the fourth the start level. */
static int optionsLoaded;
static int savedWanted;
static char savedPack[1024]; /* the folder of the pack chosen on HOST GAME, or "" */

static void options_path(char *out, size_t size) {
    char *pref = SDL_GetPrefPath(PORT_PREF_ORG, PORT_PREF_APP);
    snprintf(out, size, "%soptions.txt", pref ? pref : "");
    if (pref)
        SDL_free(pref);
}

void g64_load_options(int host) {
    char path[1024], title[64] = "";
    FILE *f;
    int delay, wanted, normal, anyBall, anyWorld, listed, tags = 1;
    if (optionsLoaded)
        return;
    optionsLoaded = 1;
    options_path(path, sizeof path);
    f = u8_fopen(path, "r");
    if (!f)
        return;
    /* A file from before the name tags has six numbers. */
    if (fscanf(f, "%d %d %d %d %d %d", &delay, &wanted, &normal, &anyBall, &anyWorld, &listed) == 6) {
        if (fscanf(f, " %d", &tags) != 1)
            tags = 1;
        netplay_set_input_delay(delay);
        netplay_set_name_tags(tags);
        if (host) {
            savedWanted = wanted >= 2 && wanted <= 16 ? wanted : 0;
            netplay_set_normal_ball(normal != 0);
            netplay_set_any_ball(anyBall != 0);
            netplay_set_any_world(anyWorld != 0);
            if (fgetc(f) == '\n' && fgets(title, sizeof title, f))
                title[strcspn(title, "\r\n")] = 0;
            netplay_set_public(listed != 0, title);
            if (fgets(savedPack, sizeof savedPack, f)) {
                int startLevel;
                savedPack[strcspn(savedPack, "\r\n")] = 0;
                /* A file from before the LEVEL bar has no fourth line. */
                if (fscanf(f, "%d", &startLevel) == 1)
                    netplay_set_host_level(startLevel);
            }
        }
    }
    fclose(f);
}

static void save_options(int wanted) {
    char path[1024];
    FILE *f;
    options_path(path, sizeof path);
    f = u8_fopen(path, "w");
    if (f) {
        fprintf(f, "%d %d %d %d %d %d %d\n%s\n%s\n%d\n", netplay_input_delay(), wanted, netplay_host_normal_ball(),
                netplay_host_any_ball(), netplay_host_any_world(), netplay_public(), netplay_name_tags(),
                netplay_public_title(), savedPack, netplay_host_level());
        fclose(f);
    }
}

/* The OPTIONS for the Esc menu (g64launcher.h). */
int g64_palette_count(void) { return PALETTES; }
const char *g64_palette_name(int i) { return i >= 0 && i < PALETTES ? palettes[i].name : "CUSTOM"; }
int g64_palette(void) {
    /* Read, not applied: a game started with colors from elsewhere keeps them until the player changes one. */
    if (!colorsLoaded)
        read_colors();
    return choice;
}
void g64_set_palette(int i) {
    if (!colorsLoaded)
        read_colors();
    choice = i >= 0 && i <= CUSTOM ? i : 0;
    save_colors();
    apply_colors();
}
int g64_model(int kind) {
    if (!colorsLoaded)
        read_colors();
    return kind == G64_MODEL_GLOVE || kind == G64_MODEL_BALL ? models[kind] : 0;
}
void g64_set_model(int kind, int i) {
    if (!colorsLoaded)
        read_colors();
    if ((kind != G64_MODEL_GLOVE && kind != G64_MODEL_BALL) || i < 0 || i >= G64ModelCount(kind))
        return;
    models[kind] = i;
    save_colors();
    apply_colors();
}
unsigned g64_custom_color(int kind) {
    if (!colorsLoaded)
        read_colors();
    return kind == G64_MODEL_GLOVE || kind == G64_MODEL_BALL ? custom[kind] & 0xFFFFFF : 0;
}
void g64_set_custom_color(int kind, unsigned rgb) {
    if (!colorsLoaded)
        read_colors();
    if (kind != G64_MODEL_GLOVE && kind != G64_MODEL_BALL)
        return;
    custom[kind] = G64_COLOR_SET | (rgb & 0xFFFFFF);
    save_colors();
    apply_colors();
}
void g64_set_name_tags(int on) {
    char path[1024], rest[2048] = "";
    int v[7] = {netplay_input_delay(), 0, 0, 0, 0, 0, 1};
    FILE *f;
    netplay_set_name_tags(on);
    /* Only the name tags change in options.txt: during a game the host's choices in this program may not be the ones
       saved. A file from before the name tags has six numbers. */
    options_path(path, sizeof path);
    f = u8_fopen(path, "r");
    if (f) {
        size_t n;
        if (fscanf(f, "%d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6 && fscanf(f, " %d", &v[6]) != 1)
            v[6] = 1;
        while (fgetc(f) != '\n' && !feof(f)) {
        }
        n = fread(rest, 1, sizeof rest - 1, f);
        rest[n] = 0;
        fclose(f);
    } else {
        snprintf(rest, sizeof rest, "\n\n");
    }
    v[6] = netplay_name_tags();
    f = u8_fopen(path, "w");
    if (f) {
        fprintf(f, "%d %d %d %d %d %d %d\n%s", v[0], v[1], v[2], v[3], v[4], v[5], v[6], rest);
        fclose(f);
    }
}
void g64_set_player_name(const char *name) {
    netplay_set_name(name);
    g64_save_name();
}

/* The level packs that HOST GAME offers: each folder with a pack.txt in "packs" next to the program, in "packs" in
   the folder the program was started in, and the packs kept from hosts (in "packs" in the program's own folder). The
   name is the one in pack.txt. The pack itself is read only when it's chosen (netplay_set_pack). */
#define PACKS_MAX 32
/* Where a pack comes from: a folder next to the program or the command line, a download from a host, or a save of
   the Forge (a folder whose name starts with forge-). */
enum { FROM_FOLDER, FROM_DOWNLOAD, FROM_SAVE };
typedef struct {
    char dir[1024];
    char name[33];
    int level; /* the level that pack.txt names, or -1 */
    int from;
    int owned;          /* the pack lies directly in packsOwned: the player may delete it */
    int checked;        /* 0 not checked yet, 1 passed MODS's CHECK, -1 failed it */
    char check[16];     /* the check's short result: OK, or the failed check's name */
    char checkWhy[300]; /* why it failed */
    int gameData;       /* 1 the pack holds game data, 0 not, -1 it doesn't load, -2 not known yet */
} pack_entry;
static pack_entry packList[PACKS_MAX];
/* The packs folder in the program's folder for settings: downloads and the Forge's saves. The player owns the packs
   in it. */
static char packsOwned[1100];
static int packCount;
static int packChoice = -1; /* the chosen pack in packList, or -1 for none */
static int packLocal;       /* the chosen pack holds a level of the game: it is never sent to another player */

/* Reads a pack's name and level from its pack.txt. Returns 0 when the file has no name. */
/* A pack whose pack.txt names no level: a script alone, for the game's own levels. */
#define PACK_ALL_LEVELS (-2)

static int read_pack_txt(const char *dir, char *name, size_t size, int *level) {
    char path[1100], line[128];
    FILE *f;
    snprintf(path, sizeof path, "%s/pack.txt", dir);
    name[0] = 0;
    *level = PACK_ALL_LEVELS;
    f = u8_fopen(path, "r");
    if (!f) {
        *level = -1;
        return 0;
    }
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!strncmp(line, "name=", 5))
            snprintf(name, size, "%.32s", line + 5);
        else if (!strncmp(line, "level=", 6))
            *level = atoi(line + 6);
    }
    fclose(f);
    return name[0] != 0;
}

static void add_pack(const char *dir, const char *name, int level, int from) {
    pack_entry *e;
    int i;
    if (packCount >= PACKS_MAX)
        return;
    for (i = 0; i < packCount; i++)
        if (!strcmp(packList[i].dir, dir))
            return;
    e = &packList[packCount];
    memset(e, 0, sizeof *e);
    snprintf(e->dir, sizeof e->dir, "%s", dir);
    snprintf(e->name, sizeof e->name, "%s", name);
    e->level = level;
    e->from = from;
    e->owned = g64_pack_owned_name(packsOwned, dir) != NULL;
    e->gameData = -2;
    packCount++;
}

static int by_dir(const void *a, const void *b) {
    return strcmp(((const pack_entry *)a)->dir, ((const pack_entry *)b)->dir);
}

/* The packs in a folder, in the order of their folders' names. In the program's folder for settings (pref 1), a pack
   is a download, or a save of the Forge. */
static void scan_packs(const char *base, int pref) {
    u8_dir d;
    const char *e;
    int first = packCount;
    if (u8_opendir(&d, base) != 0)
        return;
    while ((e = u8_readdir(&d)) != NULL) {
        char dir[1024], name[33];
        int level;
        if (e[0] == '.')
            continue;
        snprintf(dir, sizeof dir, "%s/%s", base, e);
        if (read_pack_txt(dir, name, sizeof name, &level))
            add_pack(dir, name, level, !pref ? FROM_FOLDER : !strncmp(e, "forge-", 6) ? FROM_SAVE : FROM_DOWNLOAD);
    }
    u8_closedir(&d);
    qsort(packList + first, (size_t)(packCount - first), sizeof packList[0], by_dir);
}

/* Lists the packs again from their folders. The pack loaded now (--pack, or the choice) comes first. Returns its
   number in the list, or -1. */
static int list_packs(void) {
    char *base = SDL_GetBasePath(), *pref = SDL_GetPrefPath(PORT_PREF_ORG, PORT_PREF_APP);
    char dir[1100];
    int loaded = -1;
    packCount = 0;
    packsOwned[0] = 0;
    if (pref)
        snprintf(packsOwned, sizeof packsOwned, "%spacks", pref);
    if (netplay_pack_dir()[0]) {
        char name[33];
        int level;
        const char *owned = g64_pack_owned_name(packsOwned, netplay_pack_dir());
        read_pack_txt(netplay_pack_dir(), name, sizeof name, &level);
        /* A download or a save of the Forge keeps where it comes from when it is the choice. */
        add_pack(netplay_pack_dir(), netplay_pack_name(), level,
                 !owned ? FROM_FOLDER : !strncmp(owned, "forge-", 6) ? FROM_SAVE : FROM_DOWNLOAD);
        loaded = 0;
    }
    if (base) {
        snprintf(dir, sizeof dir, "%spacks", base);
        scan_packs(dir, 0);
        SDL_free(base);
    }
    scan_packs("packs", 0);
    if (pref) {
        snprintf(dir, sizeof dir, "%spacks", pref);
        scan_packs(dir, 1);
        SDL_free(pref);
    }
    return loaded;
}

/* Lists the packs again during the start screen: after a delete, and when a page with packs opens. A save of the
   level editor or a download shows without a restart. The choice and the checks' results stay with their packs. A
   chosen pack whose folder is gone is no longer the choice. */
static void refresh_packs(void) {
    static pack_entry old[PACKS_MAX];
    char chosen[1024];
    int oldCount = packCount, i, j;
    memcpy(old, packList, sizeof old);
    snprintf(chosen, sizeof chosen, "%s", packChoice >= 0 ? packList[packChoice].dir : "");
    list_packs();
    packChoice = -1;
    for (i = 0; i < packCount; i++) {
        if (chosen[0] && !strcmp(packList[i].dir, chosen))
            packChoice = i;
        for (j = 0; j < oldCount; j++)
            if (!strcmp(old[j].dir, packList[i].dir)) {
                packList[i].checked = old[j].checked;
                packList[i].gameData = old[j].gameData;
                snprintf(packList[i].check, sizeof packList[i].check, "%s", old[j].check);
                snprintf(packList[i].checkWhy, sizeof packList[i].checkWhy, "%s", old[j].checkWhy);
            }
    }
    if (chosen[0] && packChoice < 0) {
        char err[200];
        netplay_set_pack(NULL, err, sizeof err);
        savedPack[0] = 0;
    }
}

static void find_packs(void) {
    int i;
    /* A pack from the command line (--pack) comes first, and is the choice. */
    packChoice = list_packs();
    /* Else the pack chosen last time, when it's still there and still loads. */
    for (i = 0; packChoice < 0 && savedPack[0] && i < packCount; i++) {
        char err[200];
        if (!strcmp(packList[i].dir, savedPack) && netplay_set_pack(packList[i].dir, err, sizeof err) == 0)
            packChoice = i;
    }
}

/* The colors a custom choice steps through, for the glove and for the ball. */
typedef struct {
    const char *name;
    unsigned rgb;
} named_color;
static const named_color shades[] = {
    {"WHITE", 0xFFFFFF},  {"GRAY", 0x909090},     {"SLATE", 0x3A3A44}, {"BLACK", 0x000000},  {"RED", 0xFF4040},
    {"DARK RED", 0x8C1A1A}, {"ORANGE", 0xFFA040}, {"YELLOW", 0xFFE040}, {"LIME", 0xA0FF40},  {"GREEN", 0x40C040},
    {"TEAL", 0x40C0A0},   {"CYAN", 0x60FFFF},     {"SKY", 0x60A0FF},   {"BLUE", 0x4060FF},   {"PURPLE", 0xC070FF},
    {"PINK", 0xFF80C0},   {"BROWN", 0x8C5A2A},
};
#define SHADES ((int)(sizeof shades / sizeof shades[0]))

/* The shade of a custom color, or -1 when the saved color is none of them. */
static int shade_of(unsigned c) {
    int i;
    for (i = 0; i < SHADES; i++)
        if (shades[i].rgb == (c & 0xFFFFFF))
            return i;
    return -1;
}

int g64_shade_count(void) { return SHADES; }
const char *g64_shade_name(int i) { return i >= 0 && i < SHADES ? shades[i].name : "SAVED"; }
unsigned g64_shade_rgb(int i) { return i >= 0 && i < SHADES ? shades[i].rgb : 0xFFFFFF; }
int g64_shade_of(unsigned rgb) { return shade_of(rgb); }

static void step_shade(unsigned *c, int d) {
    int i = shade_of(*c);
    i = i < 0 ? 0 : (i + d + SHADES) % SHADES;
    *c = G64_COLOR_SET | shades[i].rgb;
}

/* The page that the start screen shows. The first page leads to SINGLEPLAYER, MULTIPLAYER, LEVEL EDITOR, SETTINGS and
   MODS. MULTIPLAYER leads to HOST GAME and JOIN GAME, SETTINGS to PLAYER, CAMERA and ONLINE, LEVEL EDITOR to EDIT
   LEVEL, EDIT PACK and MY LEVELS. SINGLEPLAYER's LEVEL SELECT and CHEATS lead to SAVE FILE and then to the levels,
   LOAD PACK to the packs. MODS leads to each pack's own page. */
enum {
    PAGE_MAIN, PAGE_HOST, PAGE_JOIN, PAGE_WAIT, PAGE_SINGLE, PAGE_MULTI, PAGE_EDITOR, PAGE_SETTINGS, PAGE_MODS,
    PAGE_PLAYER, PAGE_CAMERA, PAGE_ONLINE, PAGE_LEVELS, PAGE_PACKS, PAGE_SAVES, PAGE_FILES, PAGE_PLAY, PAGE_LOAD,
    PAGE_MOD,
};
/* What a row does. */
enum {
    R_HOST_PAGE, R_JOIN_PAGE, R_ALONE, R_QUIT,
    R_SINGLE_PAGE, R_MULTI_PAGE, R_EDITOR_PAGE, R_SETTINGS_PAGE, R_MODS_PAGE, R_PLAYER_PAGE, R_CAMERA_PAGE,
    R_ONLINE_PAGE, R_CONTROLS, R_PICTURE, R_SOUND, R_MOD, R_GRAY,
    R_PLAYERS, R_BALL_CONTROLS, R_ANY_BALL, R_ANY_WORLD, R_LEVEL, R_LISTED, R_TITLE, R_PACK, R_HOST, R_TRY,
    R_CODE, R_JOIN, R_ROOM,
    R_NAME, R_GLOVE_MODEL, R_BALL_MODEL, R_COLORS, R_GLOVE, R_BALL, R_DELAY, R_SENSITIVITY, R_FREE_CAMERA, R_INVERT_Y, R_TAGS,
    R_COPY, R_START_NOW, R_CANCEL, R_PACK_YES, R_PACK_NO, R_LEAVE_YES, R_LEAVE_NO,
    R_CANVAS, R_LEVELS_PAGE, R_PACKS_PAGE, R_SAVES_PAGE, R_EDIT_LEVEL, R_EDIT_PACK,
    R_CONTINUE, R_NEW_GAME, R_LEVEL_SELECT, R_CHEATS, R_LOAD_PAGE, R_FILE, R_PLAY_LEVEL, R_LOAD_PACK,
    R_MOD_CHOOSE, R_MOD_PLAY, R_MOD_EDIT, R_MOD_CHECK, R_MOD_DELETE, R_DELETE_YES, R_DELETE_NO,
};

/* Singleplayer's tool on SAVE FILE and the levels' page: NETPLAY_SINGLE_LEVELS or NETPLAY_SINGLE_CHEATS. */
static int singleTool = NETPLAY_SINGLE_LEVELS;

/* The page that B goes back to, and the row there that led to the page. */
static int parent_of(int page, int *what) {
    switch (page) {
        case PAGE_HOST: *what = R_HOST_PAGE; return PAGE_MULTI;
        case PAGE_JOIN: *what = R_JOIN_PAGE; return PAGE_MULTI;
        case PAGE_PLAYER: *what = R_PLAYER_PAGE; return PAGE_SETTINGS;
        case PAGE_CAMERA: *what = R_CAMERA_PAGE; return PAGE_SETTINGS;
        case PAGE_ONLINE: *what = R_ONLINE_PAGE; return PAGE_SETTINGS;
        case PAGE_SINGLE: *what = R_SINGLE_PAGE; return PAGE_MAIN;
        case PAGE_MULTI: *what = R_MULTI_PAGE; return PAGE_MAIN;
        case PAGE_EDITOR: *what = R_EDITOR_PAGE; return PAGE_MAIN;
        case PAGE_SETTINGS: *what = R_SETTINGS_PAGE; return PAGE_MAIN;
        case PAGE_MODS: *what = R_MODS_PAGE; return PAGE_MAIN;
        case PAGE_MOD: *what = R_MOD; return PAGE_MODS;
        case PAGE_LEVELS: *what = R_LEVELS_PAGE; return PAGE_EDITOR;
        case PAGE_PACKS: *what = R_PACKS_PAGE; return PAGE_EDITOR;
        case PAGE_SAVES: *what = R_SAVES_PAGE; return PAGE_EDITOR;
        case PAGE_FILES: *what = singleTool == NETPLAY_SINGLE_CHEATS ? R_CHEATS : R_LEVEL_SELECT; return PAGE_SINGLE;
        case PAGE_PLAY: *what = R_FILE; return PAGE_FILES;
        case PAGE_LOAD: *what = R_LOAD_PAGE; return PAGE_SINGLE;
        default: *what = -1; return PAGE_MAIN;
    }
}

/* The level behind each page (g64_backdrop), by its number in the game. */
static int backdrop_of(int page) {
    switch (page) {
        case PAGE_SINGLE:
        case PAGE_FILES:
        case PAGE_PLAY:
        case PAGE_LOAD: return 25;     /* Prehistoric 1 */
        case PAGE_MULTI:
        case PAGE_HOST:
        case PAGE_JOIN:
        case PAGE_WAIT: return 15;     /* Carnival 1 */
        case PAGE_EDITOR:
        case PAGE_LEVELS:
        case PAGE_PACKS:
        case PAGE_SAVES: return 22;    /* Pirates 3 */
        case PAGE_MODS:
        case PAGE_MOD: return 35;      /* Space 1 */
        case PAGE_SETTINGS:
        case PAGE_PLAYER:
        case PAGE_CAMERA:
        case PAGE_ONLINE: return 30;   /* Fear 1 */
        default: return 10;            /* Atlantis 1 */
    }
}

typedef struct {
    int what;
    int room; /* R_ROOM: the open game's number in the list */
    int flags;
} row_info;

/* A page offers all its rows to add_row. The game draws a window of G64_TITLE_ROWS of them, from the row rowFirst
   on (the launcher's optTop). rows holds the rows in the window; L.selected counts from its first. */
#define ROWS_ALL 64
static row_info rows[G64_TITLE_ROWS];
static int rowCount;
static int rowFirst;
/* All the page's rows, and each one's flags. */
static int rowAll;
static int rowFlagsAll[ROWS_ALL];
/* The first of all the rows whose what is rowWhat (the launcher's selectWhat), or -1. */
static int rowWhat = -1, rowWhatAt = -1;
/* The page that was built last. */
static int builtPage = -1;

static void add_row(int what, const char *label, const char *value, int flags, int room = 0) {
    int at = rowAll++;
    if (at < ROWS_ALL)
        rowFlagsAll[at] = flags;
    if (what == rowWhat && rowWhatAt < 0)
        rowWhatAt = at;
    if (at < rowFirst || rowCount >= G64_TITLE_ROWS)
        return;
    rows[rowCount].what = what;
    rows[rowCount].room = room;
    rows[rowCount].flags = flags;
    rowCount++;
    G64TitleRow(label, value, flags);
}

/* A test: G64_LAUNCHER_LOG=1 prints each note of the page on the standard output when it's new. */
static void log_note(const char *text) {
    static char last[16][64];
    static int lastCount;
    int i;
    if (!getenv("G64_LAUNCHER_LOG"))
        return;
    for (i = 0; i < lastCount; i++)
        if (!strcmp(last[i], text))
            return;
    printf("start screen note: %s\n", text);
    fflush(stdout);
    snprintf(last[lastCount % 16], sizeof last[0], "%s", text);
    if (lastCount < 16)
        lastCount++;
}

/* Small text below the rows, broken into lines of at most 30 characters: the menu's column is no wider. */
#define NOTE_LINE 30
static void note(const char *text, unsigned rgb) {
    char line[64];
    const char *s = text;
    log_note(text);
    while (*s) {
        int n = (int)strlen(s), cut = n;
        if (n > NOTE_LINE) {
            cut = NOTE_LINE;
            while (cut > NOTE_LINE / 2 && s[cut] != ' ')
                cut--;
            if (s[cut] != ' ')
                cut = NOTE_LINE;
        }
        snprintf(line, sizeof line, "%.*s", cut, s);
        G64TitleNote(line, rgb);
        s += cut;
        while (*s == ' ')
            s++;
    }
}

#define RED 0xFF7878u
#define YELLOW 0xFFD278u

/* The most names a panel shows. */
#define PANEL_NAMES 8

/* The levels of EDIT LEVEL, LEVEL SELECT and CHEATS: those a game can start in (0 to 41), but Space boss 2 (39). That
   level is a scene between the boss's parts: the game goes on to level 40 by itself, about 650 frames in, and edit
   mode never starts there. Edit mode starts in Crystal cave (8) at once, and in Atlantis bonus (14) after its
   opening. Crystal cave plays as in the game: on CHOSIS, it goes on to the closing scene. */
#define EDITOR_LEVELS 42
static int editable(int level) {
    return level >= 0 && level < EDITOR_LEVELS && level != 39;
}
static int editable_count(void) {
    int i, n = 0;
    for (i = 0; i < EDITOR_LEVELS; i++)
        n += editable(i);
    return n;
}

/* The packs of EDIT PACK (all of them) or MY LEVELS (the Forge's saves). Returns how many; with list, their numbers
   in packList. */
static int editor_packs(int page, int *list) {
    int i, n = 0;
    for (i = 0; i < packCount; i++)
        if (page == PAGE_PACKS || packList[i].from == FROM_SAVE) {
            if (list)
                list[n] = i;
            n++;
        }
    return n;
}

/* The open games that the join page shows at once, below the code and Join. */
#define ROOMS_SHOWN (G64_TITLE_ROWS - 2)
/* The number of rows of the long pages, before the page is built: when the page was built last, the build counts
   them (top_max). TITLE is there only while LISTED is YES, and the pack's SOLO only with a pack. */
static int page_rows(int page) {
    if (page == PAGE_HOST)
        return 8 + (netplay_public() ? 1 : 0) + (packChoice >= 0 ? 1 : 0);
    if (page == PAGE_MODS)
        return packCount + 1;
    if (page == PAGE_LEVELS || page == PAGE_PLAY)
        return editable_count();
    if (page == PAGE_LOAD)
        return packCount > 0 ? packCount : 1;
    if (page == PAGE_PACKS || page == PAGE_SAVES)
        return editor_packs(page, NULL) > 0 ? editor_packs(page, NULL) : 1;
    return 0;
}

/* The last first row of the window: the window's last row is the page's last. */
static int top_max(int page) {
    int n = page == builtPage ? rowAll : page_rows(page);
    return n > G64_TITLE_ROWS ? n - G64_TITLE_ROWS : 0;
}

/* A page with more rows than the window scrolls. JOIN GAME keeps CODE and JOIN at the top and scrolls its open games
   (roomTop). */
static int scrolls(int page) {
    return page != PAGE_JOIN && top_max(page) > 0;
}

/* The start screen's state. */
typedef struct {
    int page, back, selected;
    int connecting, hosting, copied;
    int wanted;
    int roomTop; /* the first open game that the join page shows */
    int optTop;  /* the first row that the options page shows */
    int selectWhat; /* when not -1: the row that is chosen when the page is next built (a row's what) */
    int roomsSeen;  /* the number of open games when the join page was last built */
    int trying;     /* the wait is for a game alone: a pack's test (R_TRY) or the level editor */
    int backWhat;   /* the row chosen on the page that B goes back to from the wait */
    int leaveAsk;   /* the host asked to leave the HOSTING page: it asks once more */
    int file;       /* the save file chosen on SAVE FILE, 0 to 5 */
    char modDir[1024]; /* the pack whose page shows (PAGE_MOD), by its folder */
    int deleteAsk;     /* the pack's page asks whether to delete it */
    netplay_save_file files[NETPLAY_SAVE_FILES]; /* solo's save files, read when SINGLEPLAYER or SAVE FILE shows */
    char code[NETPLAY_ROOM_CODE + 1];
    char title[33];
    char error[320];
    const char *relay;
} launcher;

/* The players of the last online game, shown as friends. They're kept in friends.txt in the program's folder for
   settings, one name a line. */
#define FRIENDS_MAX 8
static char friends[FRIENDS_MAX][64];
static int friendCount;

static void friends_path(char *out, size_t size) {
    char *pref = SDL_GetPrefPath(PORT_PREF_ORG, PORT_PREF_APP);
    snprintf(out, size, "%sfriends.txt", pref ? pref : "");
    if (pref)
        SDL_free(pref);
}

/* After a game, its players. Else the list in the file. */
static void load_friends(void) {
    char path[1024], line[64];
    FILE *f;
    int i;
    friends_path(path, sizeof path);
    if (netplay_last_count() > 0) {
        friendCount = 0;
        for (i = 0; i < netplay_last_count() && friendCount < FRIENDS_MAX; i++)
            snprintf(friends[friendCount++], sizeof friends[0], "%s", netplay_last_name(i));
        f = u8_fopen(path, "w");
        if (f) {
            for (i = 0; i < friendCount; i++)
                fprintf(f, "%s\n", friends[i]);
            fclose(f);
        }
        return;
    }
    if (friendCount > 0)
        return;
    f = u8_fopen(path, "r");
    if (!f)
        return;
    while (friendCount < FRIENDS_MAX && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (line[0])
            snprintf(friends[friendCount++], sizeof friends[0], "%s", line);
    }
    fclose(f);
}

/* A text in capitals, as the menu writes its words. */
static const char *upper(const char *text) {
    static char out[4][64];
    static int at;
    char *o = out[at++ & 3];
    size_t i;
    for (i = 0; text[i] && i + 1 < sizeof out[0]; i++)
        o[i] = text[i] >= 'a' && text[i] <= 'z' ? (char)(text[i] - 'a' + 'A') : text[i];
    o[i] = 0;
    return o;
}

/* A panel row's mark in a chosen color, or none for the color of the player's number. */
static unsigned mark_of(unsigned word) {
    return (word & G64_COLOR_SET) ? G64_TITLE_COLOR_SET | (word & 0xFFFFFF) : 0;
}

/* The panel with the player: the name and the palette, the glove's and the ball's models. Then the friends. */
static void player_panels(void) {
    unsigned g = color_word(G64_MODEL_GLOVE), b = color_word(G64_MODEL_BALL);
    int i;
    /* The glove and the ball stand above the panels when there's room: with one panel. */
    G64TitleGlove(friendCount == 0);
    G64TitlePanel("PLAYER");
    G64TitlePanelRow(nameText[0] ? nameText : netplay_name()[0] ? netplay_name() : "-", choice == CUSTOM ? "CUSTOM" : palettes[choice].name, mark_of(g));
    G64TitlePanelRow("GLOVE", upper(G64ModelLabel(G64_MODEL_GLOVE, model_of(G64_MODEL_GLOVE))), mark_of(g));
    G64TitlePanelRow("BALL", upper(G64ModelLabel(G64_MODEL_BALL, model_of(G64_MODEL_BALL))), mark_of(b));
    if (friendCount > 0) {
        G64TitlePanel("FRIENDS");
        for (i = 0; i < friendCount; i++)
            G64TitlePanelRow(friends[i], "", 0);
    }
}

static const char *origin_of(int from) {
    return from == FROM_SAVE ? "SAVED" : from == FROM_DOWNLOAD ? "DOWNLOADED" : "FOLDER";
}

#define GREEN_MARK (G64_TITLE_COLOR_SET | 0x50E050u)
#define GRAY_MARK (G64_TITLE_COLOR_SET | 0x606060u)
#define RED_MARK (G64_TITLE_COLOR_SET | 0xE05050u)

/* A pack's level as its rows show it. */
static const char *pack_level_label(int level) {
    if (level == PACK_ALL_LEVELS)
        return "ALL LEVELS";
    return level >= 0 ? upper(g64_level_name(level)) : "";
}

/* The packs, the chosen one with a green mark, and the pack of the chosen bar (-1: none). */
static void pack_panels(int shown) {
    int i;
    if (packCount == 0)
        return;
    G64TitlePanel("LEVEL PACKS");
    for (i = 0; i < packCount; i++)
        G64TitlePanelRow(packList[i].name, pack_level_label(packList[i].level),
                         i == packChoice ? GREEN_MARK : GRAY_MARK);
    if (shown >= 0 && shown < packCount) {
        G64TitlePanel(packList[shown].name);
        G64TitlePanelRow("FROM", origin_of(packList[shown].from), 0);
        if (packList[shown].level >= 0 || packList[shown].level == PACK_ALL_LEVELS)
            G64TitlePanelRow("LEVEL", pack_level_label(packList[shown].level), 0);
        if (packList[shown].checked)
            G64TitlePanelRow("CHECK", packList[shown].check, packList[shown].checked > 0 ? GREEN_MARK : RED_MARK);
    }
}

/* The pack whose page shows, as its number in packList, or -1 when it's gone. */
static int mod_index(const launcher *L) {
    int i;
    for (i = 0; i < packCount; i++)
        if (!strcmp(packList[i].dir, L->modDir))
            return i;
    return -1;
}

/* The facts on a pack's page: where it comes from, its level, whether it holds game data, and its check. */
static void mod_panel(int i) {
    const pack_entry *e = &packList[i];
    G64TitlePanel(e->name);
    G64TitlePanelRow("FROM", origin_of(e->from), 0);
    if (e->level >= 0 || e->level == PACK_ALL_LEVELS)
        G64TitlePanelRow("LEVEL", pack_level_label(e->level), 0);
    if (e->gameData >= 0)
        G64TitlePanelRow("GAME DATA", e->gameData ? "YES" : "NO", 0);
    if (e->checked)
        G64TitlePanelRow("CHECK", e->check, e->checked > 0 ? GREEN_MARK : RED_MARK);
    if (i == packChoice)
        G64TitlePanelRow("CHOSEN", "", GREEN_MARK);
}

/* Builds the page's rows and text for the game to draw. With adjust, it returns 0 when the window of rows had to
   move: the page is then built again. The rows' words are in capitals, as the game writes its own menu items. The
   page has no help lines: only the rows, their values, the room code while hosting, how the wait goes, an error,
   and the facts about a level pack that the player is asked to take. */
static int build_once(launcher *L, int adjust) {
    const char *room = netplay_room_code();
    int i, samePage;

    if (L->connecting)
        L->page = PAGE_WAIT;
    samePage = L->page == builtPage;
    if (L->page == PAGE_JOIN)
        L->optTop = 0;
    rowCount = 0;
    rowAll = 0;
    rowFirst = L->optTop;
    rowWhat = L->selectWhat;
    rowWhatAt = -1;
    G64TitleLayout(1);
    switch (L->page) {
        case PAGE_MAIN:
            G64TitlePage("");
            add_row(R_SINGLE_PAGE, "SINGLEPLAYER", "", 0);
            add_row(R_MULTI_PAGE, "MULTIPLAYER", "", 0);
            add_row(R_EDITOR_PAGE, "LEVEL EDITOR", "", 0);
            add_row(R_SETTINGS_PAGE, "SETTINGS", "", 0);
            add_row(R_MODS_PAGE, "MODS", "", 0);
            add_row(R_QUIT, "EXIT", "", 0);
            player_panels();
            break;
        case PAGE_SINGLE: {
            /* CONTINUE: solo goes on at once with the file it played last. NEW GAME: solo's file select with its
               NEW GAME pressed, where the player picks the file and types the name. Both are the game as it is.
               LEVEL SELECT and CHEATS play a save file alone with the online game's rules, LOAD PACK a pack. */
            int last = solo_last();
            G64TitlePage("SINGLEPLAYER");
            add_row(R_CONTINUE, "CONTINUE", last >= 0 && L->files[last].used ? L->files[last].name : "",
                    last >= 0 && L->files[last].used ? G64_TITLE_CUT : G64_TITLE_OFF);
            add_row(R_NEW_GAME, "NEW GAME", "", 0);
            add_row(R_LEVEL_SELECT, "LEVEL SELECT", "", 0);
            add_row(R_CHEATS, "CHEATS", "", 0);
            add_row(R_LOAD_PAGE, "LOAD PACK", "", packCount > 0 ? 0 : G64_TITLE_OFF);
            player_panels();
            break;
        }
        case PAGE_FILES:
            /* The six files with their levels done. An empty file is gray. The row's room is the file's number. */
            G64TitlePage("SAVE FILE");
            for (i = 0; i < NETPLAY_SAVE_FILES; i++) {
                char done[8];
                snprintf(done, sizeof done, "%d/30", L->files[i].levels);
                add_row(R_FILE, L->files[i].used ? L->files[i].name : "EMPTY", L->files[i].used ? done : "",
                        L->files[i].used ? 0 : G64_TITLE_OFF, i);
            }
            break;
        case PAGE_PLAY: {
            /* The levels as on EDIT LEVEL. The row's room is the level's number. */
            G64TitlePage(singleTool == NETPLAY_SINGLE_CHEATS ? "CHEATS" : "LEVEL SELECT");
            for (i = 0; i < EDITOR_LEVELS; i++)
                if (editable(i))
                    add_row(R_PLAY_LEVEL, upper(netplay_level_name(i)), "", G64_TITLE_CUT, i);
            break;
        }
        case PAGE_LOAD: {
            /* Every pack, with its level. The row's room is the pack's number in packList. */
            G64TitlePage("LOAD PACK");
            if (packCount == 0)
                add_row(R_GRAY, "NONE", "", G64_TITLE_OFF);
            for (i = 0; i < packCount; i++) {
                int lv = packList[i].level;
                add_row(R_LOAD_PACK, packList[i].name,
                        lv == PACK_ALL_LEVELS ? "ALL LEVELS" : lv >= 0 ? upper(netplay_level_name(lv)) : "",
                        G64_TITLE_CUT | (lv >= 0 || lv == PACK_ALL_LEVELS ? 0 : G64_TITLE_OFF), i);
            }
            break;
        }
        case PAGE_MULTI:
            G64TitlePage("MULTIPLAYER");
            add_row(R_HOST_PAGE, "HOST GAME", "", 0);
            add_row(R_JOIN_PAGE, "JOIN GAME", "", 0);
            player_panels();
            break;
        case PAGE_EDITOR:
            G64TitlePage("LEVEL EDITOR");
            add_row(R_CANVAS, "CANVAS", "", 0);
            add_row(R_LEVELS_PAGE, "EDIT LEVEL", "", 0);
            add_row(R_PACKS_PAGE, "EDIT PACK", "", packCount > 0 ? 0 : G64_TITLE_OFF);
            add_row(R_SAVES_PAGE, "MY LEVELS", "", editor_packs(PAGE_SAVES, NULL) > 0 ? 0 : G64_TITLE_OFF);
            break;
        case PAGE_LEVELS: {
            /* The levels by their names. The row's room is the level's number. */
            G64TitlePage("EDIT LEVEL");
            for (i = 0; i < EDITOR_LEVELS; i++)
                if (editable(i))
                    add_row(R_EDIT_LEVEL, upper(netplay_level_name(i)), "", G64_TITLE_CUT, i);
            break;
        }
        case PAGE_PACKS:
        case PAGE_SAVES: {
            /* The packs, with their levels. The row's room is the pack's number in packList. A pack of a level the
               editor doesn't open is gray. */
            int list[PACKS_MAX], n = editor_packs(L->page, list);
            G64TitlePage(L->page == PAGE_PACKS ? "EDIT PACK" : "MY LEVELS");
            if (n == 0)
                add_row(R_GRAY, "NONE", "", G64_TITLE_OFF);
            for (i = 0; i < n; i++) {
                int lv = packList[list[i]].level;
                add_row(R_EDIT_PACK, packList[list[i]].name, lv >= 0 ? upper(netplay_level_name(lv)) : "",
                        G64_TITLE_CUT | ((lv < 0 && lv != PACK_ALL_LEVELS) || editable(lv) ? 0 : G64_TITLE_OFF),
                        list[i]);
            }
            break;
        }
        case PAGE_SETTINGS:
            G64TitlePage("SETTINGS");
            add_row(R_PLAYER_PAGE, "PLAYER", "", 0);
            add_row(R_CAMERA_PAGE, "CAMERA", "", 0);
            add_row(R_ONLINE_PAGE, "ONLINE", "", 0);
            add_row(R_CONTROLS, "CONTROLS", "", 0);
            add_row(R_PICTURE, "PICTURE", "", 0);
            add_row(R_SOUND, "SOUND", "", 0);
            break;
        case PAGE_MODS: {
            G64TitlePage("MODS");
            /* NONE and each pack. The row's room is the pack's number, -1 for none. */
            add_row(R_MOD, "NONE", "", 0, -1);
            for (i = 0; i < packCount; i++)
                /* A checked pack's row keeps its result: the letters get smaller instead of the cut. */
                add_row(R_MOD, packList[i].name, packList[i].check, packList[i].check[0] ? 0 : G64_TITLE_CUT, i);
            {
                /* A test: G64_LAUNCHER_LOG=1 prints the list of packs when it changes. */
                static char said[1200];
                char line[1200];
                int n = snprintf(line, sizeof line, "start screen mods:");
                for (i = 0; i < packCount && n > 0 && (size_t)n < sizeof line; i++)
                    n += snprintf(line + n, sizeof line - (size_t)n, " %s%s%s%s;", packList[i].name,
                                  packList[i].check[0] ? " (" : "", packList[i].check, packList[i].check[0] ? ")" : "");
                if (getenv("G64_LAUNCHER_LOG") && strcmp(said, line) != 0) {
                    snprintf(said, sizeof said, "%s", line);
                    printf("%s\n", line);
                    fflush(stdout);
                }
            }
            break;
        }
        case PAGE_MOD: {
            /* A pack's page: CHOOSE (for HOST GAME), PLAY (alone, as LOAD PACK), EDIT (as EDIT PACK), CHECK and
               DELETE. Only a pack the player owns can be deleted. DELETE asks first, with NO chosen. */
            int m = mod_index(L);
            if (m < 0) {
                L->page = PAGE_MODS;
                L->deleteAsk = 0;
                G64TitlePage("MODS");
                break;
            }
            if (L->deleteAsk) {
                G64TitlePage("DELETE?");
                add_row(R_DELETE_YES, "YES", "", 0);
                add_row(R_DELETE_NO, "NO", "", 0);
            } else {
                int lv = packList[m].level;
                G64TitlePage(packList[m].name);
                add_row(R_MOD_CHOOSE, "CHOOSE", m == packChoice ? "CHOSEN" : "", 0, m);
                add_row(R_MOD_PLAY, "PLAY", "", lv >= 0 || lv == PACK_ALL_LEVELS ? 0 : G64_TITLE_OFF, m);
                add_row(R_MOD_EDIT, "EDIT", "", lv >= 0 && editable(lv) ? 0 : G64_TITLE_OFF, m);
                add_row(R_MOD_CHECK, "CHECK", packList[m].check, 0, m);
                add_row(R_MOD_DELETE, "DELETE", "", packList[m].owned ? 0 : G64_TITLE_OFF, m);
            }
            {
                /* A test: G64_LAUNCHER_LOG=1 prints the pack's page when it changes: its facts and its gray bars. */
                static char said[1200];
                char line[1200];
                snprintf(line, sizeof line, "start screen pack: %s, %s, game data %s, gray:%s%s%s", packList[m].name,
                         origin_of(packList[m].from),
                         packList[m].gameData > 0 ? "YES" : packList[m].gameData == 0 ? "NO" : "-",
                         packList[m].level >= 0 || packList[m].level == PACK_ALL_LEVELS ? "" : " PLAY",
                         packList[m].level >= 0 && editable(packList[m].level) ? "" : " EDIT",
                         packList[m].owned ? "" : " DELETE");
                if (getenv("G64_LAUNCHER_LOG") && strcmp(said, line) != 0) {
                    snprintf(said, sizeof said, "%s", line);
                    printf("%s\n", line);
                    fflush(stdout);
                }
            }
            break;
        }
        case PAGE_HOST: {
            char n[8];
            snprintf(n, sizeof n, "%d", L->wanted);
            G64TitlePage("HOST GAME");
#define ROW(...) add_row(__VA_ARGS__)
            /* The bars in the order of their use: what most hosts set, START, then the game's rules. */
            ROW(R_PLAYERS, "PLAYERS", n, G64_TITLE_ARROWS);
            /* The level the game starts in, by the names of the list of players. */
            ROW(R_LEVEL, "LEVEL", netplay_level_name(netplay_host_level()), G64_TITLE_ARROWS | G64_TITLE_VALUE);
            /* A pack made from a level of the game stays on this machine: its name is orange, and START is gray.
               SOLO plays it. */
            ROW(R_PACK, "PACK", packChoice >= 0 ? packList[packChoice].name : "-",
                (packCount > 0 ? G64_TITLE_ARROWS : G64_TITLE_OFF) | (packLocal ? G64_TITLE_HERE : 0));
            {
                /* A test: G64_LAUNCHER_LOG=1 prints whether the chosen pack stays on this machine, when it changes. */
                static int said = -1;
                if (getenv("G64_LAUNCHER_LOG") && packChoice >= 0 && said != packLocal) {
                    said = packLocal;
                    printf("start screen: the pack %s\n", packLocal ? "stays on this machine" : "can be sent");
                    fflush(stdout);
                }
            }
            ROW(R_HOST, "START", "", packLocal ? G64_TITLE_OFF : 0);
            /* With a pack: the pack's level alone, at once (--try-pack). */
            if (packChoice >= 0)
                ROW(R_TRY, "SOLO", "", 0);
            ROW(R_BALL_CONTROLS, "BALL CONTROLS", netplay_host_normal_ball() ? "NORMAL" : "EASY", G64_TITLE_ARROWS);
            ROW(R_ANY_BALL, "BALLS", netplay_host_any_ball() ? "SHARED" : "OWN", G64_TITLE_ARROWS);
            ROW(R_ANY_WORLD, "WORLDS", netplay_host_any_world() ? "ANY" : "TOGETHER", G64_TITLE_ARROWS);
            ROW(R_LISTED, "LISTED", netplay_public() ? "YES" : "NO", G64_TITLE_ARROWS);
            if (netplay_public())
                ROW(R_TITLE, "TITLE", L->title, G64_TITLE_TEXT);
#undef ROW
            break;
        }
        case PAGE_JOIN: {
            /* The open games below the code: as many as fit, from roomTop on. Moving past the last one shows the
               next. */
            int n = netplay_rooms_count();
            if (L->roomTop > n - ROOMS_SHOWN)
                L->roomTop = n - ROOMS_SHOWN;
            if (L->roomTop < 0)
                L->roomTop = 0;
            G64TitlePage("JOIN GAME");
            add_row(R_CODE, "CODE", L->code, G64_TITLE_TEXT);
            add_row(R_JOIN, "JOIN", "", strlen(L->code) == NETPLAY_ROOM_CODE ? 0 : G64_TITLE_OFF);
            for (i = L->roomTop; i < n && rowCount < G64_TITLE_ROWS; i++) {
                /* The players in it and wanted, a star when its game has started, and its ping. A long title is
                   cut at a word. */
                const net_room *r = netplay_room(i);
                char who[24];
                int n = snprintf(who, sizeof who, "%d/%d%s", r->joined, r->wanted,
                                 (r->flags & NET_ROOM_STARTED) ? "*" : "");
                if (netplay_room_ping(i) > 0 && n > 0 && (size_t)n < sizeof who)
                    snprintf(who + n, sizeof who - (size_t)n, " %dMS", netplay_room_ping(i) > 999 ? 999
                                                                                            : netplay_room_ping(i));
                add_row(R_ROOM, who, r->title, G64_TITLE_CUT, i);
            }
            break;
        }
        case PAGE_PLAYER: {
            int own = choice == CUSTOM;
            int fixed = choice < CUSTOM && palettes[choice].model != NULL;
            int g = shade_of(custom[0]), b = shade_of(custom[1]);
            G64TitlePage("PLAYER");
            add_row(R_NAME, "NAME", nameText, G64_TITLE_TEXT);
            add_row(R_GLOVE_MODEL, "GLOVE MODEL", G64ModelLabel(G64_MODEL_GLOVE, model_of(G64_MODEL_GLOVE)),
                    fixed ? G64_TITLE_OFF : G64_TITLE_ARROWS);
            add_row(R_BALL_MODEL, "BALL MODEL", G64ModelLabel(G64_MODEL_BALL, model_of(G64_MODEL_BALL)), G64_TITLE_ARROWS);
            add_row(R_COLORS, "COLORS", own ? "CUSTOM" : palettes[choice].name, G64_TITLE_ARROWS);
            if (own) {
                add_row(R_GLOVE, "GLOVE COLOR", g >= 0 ? shades[g].name : "SAVED", G64_TITLE_ARROWS);
                add_row(R_BALL, "BALL COLOR", b >= 0 ? shades[b].name : "SAVED", G64_TITLE_ARROWS);
            }
            player_panels();
            break;
        }
        case PAGE_CAMERA: {
            char m[8];
            snprintf(m, sizeof m, "%d", port_mouse_sensitivity());
            G64TitlePage("CAMERA");
            add_row(R_SENSITIVITY, "SENSITIVITY", m, G64_TITLE_ARROWS);
            add_row(R_FREE_CAMERA, "FREE CAMERA", port_free_camera() ? "YES" : "NO", G64_TITLE_ARROWS);
            add_row(R_INVERT_Y, "INVERT Y", port_invert_y() ? "YES" : "NO", G64_TITLE_ARROWS);
            break;
        }
        case PAGE_ONLINE: {
            char d[8];
            snprintf(d, sizeof d, "%d", netplay_input_delay());
            G64TitlePage("ONLINE");
            add_row(R_DELAY, "INPUT DELAY", d, G64_TITLE_ARROWS);
            add_row(R_TAGS, "NAME TAGS", netplay_name_tags() ? "YES" : "NO", G64_TITLE_ARROWS);
            break;
        }
        case PAGE_WAIT:
            G64TitlePage(L->hosting ? "HOSTING" : "JOINING");
            if (L->leaveAsk) {
                /* Before the room goes: the same question as the pause menu's Leave. */
                add_row(R_LEAVE_YES, "YES", "", 0);
                add_row(R_LEAVE_NO, "NO", "", 0);
            } else if (netplay_pack_asking()) {
                add_row(R_PACK_YES, netplay_pack_kept() ? "PLAY WITH THE PACK" : "DOWNLOAD AND PLAY", "", 0);
                add_row(R_PACK_NO, "LEAVE", "", 0);
            } else {
                if (L->hosting && room[0])
                    add_row(R_COPY, L->copied ? "COPIED" : "COPY CODE", "", 0);
                if (L->hosting && (room[0] || !L->relay[0]))
                    add_row(R_START_NOW, "START NOW", "", 0);
                add_row(R_CANCEL, "CANCEL", "", 0);
            }
            break;
    }
    builtPage = L->page;

    /* The window stays inside the page. The row that selectWhat asks for comes into it when it's outside. */
    if (adjust) {
        int top = rowFirst, seen = 0;
        for (i = 0; i < rowCount && L->selectWhat >= 0; i++)
            seen |= rows[i].what == L->selectWhat;
        if (L->selectWhat >= 0 && !seen && rowWhatAt >= 0)
            top = rowWhatAt < rowFirst ? rowWhatAt : rowWhatAt - (G64_TITLE_ROWS - 1);
        if (top > top_max(L->page))
            top = top_max(L->page);
        if (top < 0)
            top = 0;
        if (top != rowFirst) {
            /* On the same page, the choice stays on its row when the window moves: a row came or went. */
            if (samePage)
                L->selected += rowFirst - top;
            L->optTop = top;
            return 0;
        }
    }

    if (L->selectWhat >= 0) {
        for (i = 0; i < rowCount; i++)
            if (rows[i].what == L->selectWhat)
                L->selected = i;
        L->selectWhat = -1;
    }
    /* The chosen row is one that isn't grayed out. */
    if (L->selected >= rowCount)
        L->selected = rowCount - 1;
    if (L->selected < 0)
        L->selected = 0;
    if (rowCount > 0 && (rows[L->selected].flags & G64_TITLE_OFF)) {
        for (i = 0; i < rowCount; i++)
            if (!(rows[i].flags & G64_TITLE_OFF)) {
                L->selected = i;
                break;
            }
    }
    G64TitleSelect(L->selected);

    /* The room code that the host sends to the other players, and the level pack that the host offers: its name,
       its size and the warning are what the player decides on. */
    /* The panels at the right: the packs, the room and who is in it. */
    if (L->page == PAGE_MODS)
        pack_panels(rowCount > 0 && rows[L->selected].what == R_MOD ? rows[L->selected].room : -1);
    if (L->page == PAGE_MOD && mod_index(L) >= 0) {
        mod_panel(mod_index(L));
        /* Why the check failed, in red as a start's error is shown. */
        if (packList[mod_index(L)].checked < 0 && !L->deleteAsk)
            note(packList[mod_index(L)].checkWhy, RED);
    }
    if (L->page == PAGE_WAIT) {
        const char *names[PANEL_NAMES];
        int got = netplay_wait_roster(names, PANEL_NAMES), n = 0;
        /* A player with no name yet gets one at the start: such a name isn't shown. */
        for (i = 0; i < got; i++)
            if (names[i][0])
                names[n++] = names[i];
        if (L->hosting && room[0]) {
            G64TitlePanel("ROOM");
            G64TitlePanelBig(room);
        }
        if (n > 0) {
            char count[16];
            if (L->hosting)
                snprintf(count, sizeof count, "PLAYERS %d/%d", n, L->wanted);
            else
                snprintf(count, sizeof count, "PLAYERS");
            G64TitlePanel(count);
            for (i = 0; i < n; i++)
                G64TitlePanelRow(names[i], i == 0 && L->hosting ? "HOST" : "", 0);
        }
    }
    {
        /* A test: G64_LAUNCHER_LOG=1 prints the page's heading when the page changes. */
        static int shownPage = -1;
        static const char *const pageNames[] = {"MAIN",         "HOST GAME", "JOIN GAME", "WAIT",  "SINGLEPLAYER",
                                                "MULTIPLAYER",  "LEVEL EDITOR", "SETTINGS", "MODS", "PLAYER",
                                                "CAMERA",       "ONLINE",       "EDIT LEVEL", "EDIT PACK",
                                                "MY LEVELS",    "SAVE FILE",    "LEVEL SELECT", "LOAD PACK",
                                                "PACK"};
        if (getenv("G64_LAUNCHER_LOG") && L->page != shownPage) {
            shownPage = L->page;
            printf("start screen page: %s\n", L->page == PAGE_PLAY && singleTool == NETPLAY_SINGLE_CHEATS
                                                       ? "CHEATS"
                                                       : pageNames[L->page]);
            fflush(stdout);
        }
    }
    /* The level behind the page, and its name at the top right. */
    g64_backdrop(backdrop_of(L->page));
    G64TitleTag(upper(g64_level_name(backdrop_of(L->page))));
    if (L->page == PAGE_WAIT) {
        if (L->leaveAsk)
            note(netplay_leave_question(), YELLOW);
        /* How the wait goes: the relay, the players who are in, the download of a pack. */
        else if (!netplay_pack_asking() && netplay_wait_status()[0])
            note(netplay_wait_status(), 0xFFFFFF);
        if (netplay_pack_asking()) {
            char line[200], models[48] = "";
            /* A pack's models are most of its size: up to 4 MB, about 16 seconds of download. */
            if (netplay_offer_models() > 0) {
                snprintf(models, sizeof models, ", models: %u KB", (unsigned)((netplay_offer_models() + 1023) / 1024));
            }
            snprintf(line, sizeof line, "Level pack: %s (%u KB%s%s)", netplay_offer_name(),
                     (unsigned)((netplay_offer_size() + 1023) / 1024), netplay_offer_script() ? ", with a script" : "",
                     models);
            note(line, 0xFFFFFF);
            note("A pack changes the game on your computer. The program checks it before use, but the check does "
                 "not catch everything. Take a pack only from a host you trust.",
                 YELLOW);
        }
    }
    if (L->error[0])
        note(L->error, RED);
    G64TitleColors(color_word(G64_MODEL_GLOVE), color_word(G64_MODEL_BALL));
    return 1;
}

/* Builds the page. When its window of rows moves, the page is built again. */
static void build_page(launcher *L) {
    if (!build_once(L, 1))
        build_once(L, 0);
}

/* Chooses the page's row at (counted among all its rows), with the window around it. */
static void show_row(launcher *L, int at) {
    L->optTop = at > G64_TITLE_ROWS - 1 ? at - (G64_TITLE_ROWS - 1) : 0;
    L->selected = at - L->optTop;
}

/* Chooses a pack (-1: none) for HOST GAME. The pack is read at once: a pack that doesn't load says why, and isn't
   chosen. The choice is kept for the next start. */
static void choose_pack(launcher *L, int next, const unsigned char *rom, unsigned long romSize) {
    char err[300];
    if (next >= 0 && netplay_set_pack(packList[next].dir, err, sizeof err) != 0) {
        snprintf(L->error, sizeof L->error, "%s", err);
        netplay_set_pack(NULL, err, sizeof err);
        next = -1;
    } else if (next < 0) {
        netplay_set_pack(NULL, err, sizeof err);
    }
    packChoice = next;
    packLocal = next >= 0 && netplay_pack_local(rom, romSize);
    snprintf(savedPack, sizeof savedPack, "%s", next >= 0 ? packList[next].dir : "");
    save_options(L->wanted);
    /* A test: G64_LAUNCHER_LOG=1 prints the choice. */
    if (getenv("G64_LAUNCHER_LOG")) {
        printf("start screen choice: %s\n", next >= 0 ? packList[next].name : "NONE");
        fflush(stdout);
    }
}

/* MODS, with pack i's row chosen (-1: NONE). */
static void mods_show(launcher *L, int i) {
    L->page = PAGE_MODS;
    L->deleteAsk = 0;
    show_row(L, i + 1);
}

/* MODS's CHECK on pack i: the checks a host runs before it offers a pack. */
static void check_pack(int i, const unsigned char *rom, unsigned long romSize) {
    pack_entry *e = &packList[i];
    e->checked = netplay_check_pack(e->dir, rom, romSize, e->check, sizeof e->check, e->checkWhy,
                                    sizeof e->checkWhy) == 0 ? 1 : -1;
    if (getenv("G64_LAUNCHER_LOG")) {
        printf("start screen check: %s: %s%s%s\n", e->name, e->check, e->checked < 0 ? ": " : "",
               e->checked < 0 ? e->checkWhy : "");
        fflush(stdout);
    }
}

/* DELETE's YES on pack i: removes its folder, when the player owns it (packdir.h). The chosen pack's deletion sets the
   choice to NONE. Then the list is read again. */
static void delete_pack(launcher *L, int i, const unsigned char *rom, unsigned long romSize) {
    char err[200], name[40];
    const char *folder = g64_pack_owned_name(packsOwned, packList[i].dir);
    int gone;
    snprintf(name, sizeof name, "%s", packList[i].name);
    if (!packList[i].owned || !folder) {
        snprintf(L->error, sizeof L->error, "this pack can't be deleted");
        return;
    }
    if (i == packChoice)
        choose_pack(L, -1, rom, romSize);
    gone = g64_pack_delete(packsOwned, folder, err, sizeof err) == 0;
    if (!gone)
        snprintf(L->error, sizeof L->error, "%s", err);
    if (getenv("G64_LAUNCHER_LOG")) {
        printf("start screen delete: %s: %s\n", name, gone ? "deleted" : err);
        fflush(stdout);
    }
    refresh_packs();
    if (gone)
        mods_show(L, -1);
    else
        L->deleteAsk = 0;
}

/* The file that CONTINUE goes on with, for the next solo start, or -1 for the file select. */
static int soloContinueSlot = -1;
/* 1: the next solo start presses the file select's NEW GAME (G64SoloNewGame). */
static int soloNewGame;

/* The reason the last game didn't start (g64_launcher_error), shown once by the next start screen. */
static char startError[320];

void g64_launcher_error(const char *text) {
    snprintf(startError, sizeof startError, "%s", text ? text : "");
}

void g64_launcher_solo(void) {
    G64SoloModels(color_word(G64_MODEL_GLOVE), color_word(G64_MODEL_BALL));
    G64SoloStart();
    G64SoloContinue(soloContinueSlot);
    if (soloNewGame)
        G64SoloNewGame();
    soloContinueSlot = -1;
    soloNewGame = 0;
}

/* After a game alone that never began: the start screen's own choices come back (the start, the pack). */
static void editor_gone(launcher *L, const unsigned char *rom, unsigned long romSize) {
    netplay_set_start_alone(0);
    netplay_set_start_level(-1);
    L->trying = 0;
    choose_pack(L, packChoice, rom, romSize);
}

/* Starts hosting, or joining the room code. Returns 1 when it started. */
static int start(launcher *L, const unsigned char *rom, unsigned long romSize, const char *joinCode, int back) {
    char err[160];
    L->error[0] = 0;
    if (netplay_start(NULL, 0, L->relay, joinCode, joinCode ? 0 : L->wanted, 0, rom, romSize, err, sizeof err) != 0) {
        snprintf(L->error, sizeof L->error, "%s", err);
        return 0;
    }
    L->connecting = 1;
    L->hosting = joinCode == NULL;
    /* A join from the list keeps its code: the JOIN page shows it after a failure. */
    if (joinCode && joinCode != L->code)
        snprintf(L->code, sizeof L->code, "%s", joinCode);
    L->copied = 0;
    L->back = back;
    L->backWhat = joinCode ? R_JOIN : R_HOST;
    L->selected = 0;
    return 1;
}

/* Starts the level editor alone, at once: the canvas, a level of the game, or a pack (netplay_start_editor). Nobody
   else is in it until the player invites friends from the pause menu. B goes back to the row that started it.
   Returns 1 when it started. */
static int start_editor(launcher *L, const unsigned char *rom, unsigned long romSize, int level, int canvas,
                        const char *packDir) {
    char err[200];
    L->error[0] = 0;
    if (netplay_start_editor(level, canvas, packDir, L->relay, rom, romSize, err, sizeof err) != 0) {
        editor_gone(L, rom, romSize);
        snprintf(L->error, sizeof L->error, "%s", err);
        return 0;
    }
    L->connecting = 1;
    L->hosting = 1;
    L->trying = 1;
    L->copied = 0;
    L->back = L->page;
    L->backWhat = L->selected < rowCount ? rows[L->selected].what : -1;
    L->selected = 0;
    return 1;
}

/* Starts one of Singleplayer's tools alone, at once (netplay_start_single): LEVEL SELECT or CHEATS with save file
   L->file at level, or LOAD PACK with a pack. B on the wait goes back to the row that started it. Returns 1 when it
   started. */
static int start_single(launcher *L, const unsigned char *rom, unsigned long romSize, int mode, int level,
                        const char *packDir) {
    char err[200];
    L->error[0] = 0;
    if (netplay_start_single(mode, L->file, level, packDir, rom, romSize, err, sizeof err) != 0) {
        editor_gone(L, rom, romSize);
        snprintf(L->error, sizeof L->error, "%s", err);
        return 0;
    }
    if (mode != NETPLAY_SINGLE_PACK)
        g64_solo_file_played(L->file);
    L->connecting = 1;
    L->hosting = 1;
    L->trying = 1;
    L->copied = 0;
    L->back = L->page;
    L->backWhat = L->selected < rowCount ? rows[L->selected].what : -1;
    L->selected = 0;
    return 1;
}

/* The start screen's music (soundout.h): the mode that plays, -1 for none yet, and the volumes it plays at. */
static int menuMusicOn, menuMusicMode = -1, menuVolumes[2] = {-1, -1};

/* Once a frame: the music follows the player's choice (OPTIONS or the menu's Audio window) and the volumes. */
static void menu_music_tick(void) {
    int master, music;
    if (!menuMusicOn)
        return;
    port_menu_sound(&master, &music);
    if (master != menuVolumes[0] || music != menuVolumes[1]) {
        menuVolumes[0] = master;
        menuVolumes[1] = music;
        soundout_volumes(master, music, 100);
    }
    if (port_menu_music() != menuMusicMode) {
        menuMusicMode = port_menu_music();
        soundout_menu_music(menuMusicMode);
    }
    soundout_tick();
}

static int launcher_run(SDL_Window *window, const unsigned char *rom, unsigned long romSize, const char *relay,
                        int *level, int *players);

int g64_launcher(SDL_Window *window, const unsigned char *rom, unsigned long romSize, const char *relay, int *level,
                 int *players) {
    int master, music, r;
    /* The start screen plays the menu theme through the online game's sound player (soundout.h). Nothing of it
       reaches a game's state. */
    menuMusicOn = port_menu_sound(&master, &music) && soundout_open(rom, romSize) == 0;
    menuMusicMode = -1;
    menuVolumes[0] = menuVolumes[1] = -1;
    menu_music_tick();
    r = launcher_run(window, rom, romSize, relay, level, players);
    /* The start screen hid the system's cursor: the game's pointer stood in for it. */
    SDL_ShowCursor(SDL_ENABLE);
    /* A game or SOLO comes next: the song stops, and songs from now on play as the game's. */
    if (menuMusicOn)
        soundout_menu_music(G64_MENU_OFF);
    menuMusicOn = 0;
    return r;
}

/* The mouse's place in the game's 320x240 picture, from its place in the window. Returns 0 before the first picture. */
static int mouse_picture(SDL_Window *window, int wx, int wy, float *x, float *y) {
    GfxSceneView v;
    int w = 0, h = 0;
    gfx_scene_view(&v);
    SDL_GetWindowSize(window, &w, &h);
    if (w <= 0 || h <= 0 || v.frameW <= 0.0f || v.frameH <= 0.0f)
        return 0;
    *x = ((float)wx / (float)w - v.frameX) / v.frameW * 320.0f;
    *y = ((float)wy / (float)h - v.frameY) / v.frameH * 240.0f;
    return 1;
}

static int launcher_run(SDL_Window *window, const unsigned char *rom, unsigned long romSize, const char *relay,
                        int *level, int *players) {
    static launcher L;
    /* The mouse: in use since it last moved (the pointer stands at it), until a key or the controller is used. */
    int mouseOn = 0;
    float mouseX = 160.0f, mouseY = 120.0f;
    int printed = 0;
    /* A test: G64_LAUNCHER_AUTO=host or join:CODE presses Host or Join at once, list joins the first open game and
       start presses Start now. G64_LAUNCHER_PACK=yes or no answers the host's level pack. */
    const char *autoPress = getenv("G64_LAUNCHER_AUTO");
    const char *accept = getenv("G64_LAUNCHER_PACK");
    /* A test: G64_LAUNCHER_START=N presses START NOW once N players are in a hosted game. */
    int startAt = getenv("G64_LAUNCHER_START") ? atoi(getenv("G64_LAUNCHER_START")) : 0;
    /* A test: G64_LAUNCHER_ROUNDS lists what each visit of the start screen does, one after another and round again,
       split by commas: alone (host, and start at once), solo, host2 (host, and start with 2 players), list (join the
       first open game), canvas (the level editor's CANVAS), levels (LEVEL SELECT with CHOSIS at Atlantis 1), cheats
       (CHEATS with CHOSIS in the hub), pack (LOAD PACK with the first pack), editlevel (EDIT LEVEL's Atlantis 1) or
       editpack (EDIT PACK with the first pack) (tests/rom/menu.py). */
    static int round;
    int soloNow = 0;
    if (getenv("G64_LAUNCHER_ROUNDS")) {
        static char what[16];
        const char *r = getenv("G64_LAUNCHER_ROUNDS");
        int n = 0, i;
        for (i = 0; r[i]; i++)
            n += r[i] == ',';
        n++;
        {
            int k = round % n;
            const char *at = r;
            size_t len;
            while (k-- > 0)
                at = strchr(at, ',') + 1;
            len = strchr(at, ',') ? (size_t)(strchr(at, ',') - at) : strlen(at);
            snprintf(what, sizeof what, "%.*s", (int)len, at);
        }
        printf("start screen round %d: %s\n", round + 1, what);
        fflush(stdout);
        round++;
        autoPress = NULL;
        startAt = 0;
        if (!strcmp(what, "alone")) {
            autoPress = "host";
            startAt = 1;
        } else if (!strcmp(what, "host2")) {
            autoPress = "host";
            startAt = 2;
        } else if (!strcmp(what, "list")) {
            autoPress = "list";
        } else if (!strcmp(what, "solo")) {
            soloNow = 30;
        } else if (!strcmp(what, "canvas")) {
            autoPress = "canvas";
        } else if (!strcmp(what, "levels") || !strcmp(what, "cheats") || !strcmp(what, "pack") ||
                   !strcmp(what, "editlevel") || !strcmp(what, "editpack")) {
            autoPress = what;
        }
    }
    /* A test: G64_LAUNCHER_KEYS lists keys that the start screen gets one after another, four a second: up,
       down, left, right, a, b, back (backspace), a word to type (t:WORD), or the controller's A, left, right and Z
       (pa, pl, pr, pz). */
    const char *keys = getenv("G64_LAUNCHER_KEYS");
    int keyFrame = 0;
    Uint32 padAt = 0;
    int padHeld = 0;

    if (!colorsLoaded)
        load_colors();
    if (!nameLoaded)
        load_name();
    g64_load_options(1);
    find_packs();
    load_friends();
    packLocal = packChoice >= 0 && netplay_pack_local(rom, romSize);
    if (L.wanted == 0) {
        L.wanted = *players >= 2 && *players <= 16 ? *players : savedWanted ? savedWanted : 2;
        snprintf(L.title, sizeof L.title, "%s", netplay_public_title());
    }
    L.selectWhat = -1;
    L.roomsSeen = -1;
    netplay_save_files(L.files);
    L.relay = relay;
    L.page = PAGE_MAIN;
    L.selected = 0;
    L.optTop = 0;
    L.trying = 0;
    L.deleteAsk = 0;
    L.leaveAsk = 0;
    L.copied = 0;
    L.connecting = 0;
    snprintf(L.error, sizeof L.error, "%s", startError);
    startError[0] = 0;
    if (autoPress && !strncmp(autoPress, "join:", 5))
        snprintf(L.code, sizeof L.code, "%s", autoPress + 5);
    G64TitleOn(1);
    /* A test: G64_LAUNCHER_TURN=ANGLE holds the glove and the ball still at that turn, in radians. */
    if (getenv("G64_LAUNCHER_TURN"))
        G64TitleTurn(1, (float)atof(getenv("G64_LAUNCHER_TURN")));
    SDL_StartTextInput();

    for (;;) {
        SDL_Event e;
        /* The player's input in this frame: a move up or down, left or right, a press of A or B, typed text. */
        int move = 0, change = 0, pressA = 0, pressB = 0, erase = 0, what;
        /* The controller's own left, right and A: on a text row they step through letters and add one. */
        int padChange = 0, padA = 0, padErase = 0;
        /* A key or the controller was used: the pointer goes back to the chosen bar. The mouse wheel's notches. */
        int keysUsed = 0, wheel = 0, mouseMoved = 0;
        char typed[64] = "";
        const char *room;

        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) {
                netplay_cancel();
                G64TitleOn(0);
                SDL_StopTextInput();
                return -1;
            }
            /* F11 and Alt+Enter switch full screen, as in the game (platform.c). Alt+Enter presses no row. */
            if (e.type == SDL_KEYDOWN && !e.key.repeat &&
                (e.key.keysym.sym == SDLK_F11 ||
                 ((e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_KP_ENTER) &&
                  (e.key.keysym.mod & KMOD_ALT)))) {
                port_set_fullscreen(!port_fullscreen());
                continue;
            }
            /* Escape on the first page opens the menu with the player's settings (the picture, the sound, the
               controls), as it does in the game. While it's open, the start screen takes no input. */
            if (menu_is_open() || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE && L.page == PAGE_MAIN &&
                                   !L.connecting)) {
                if (menu_handle_event(&e) || e.type == SDL_KEYDOWN || e.type == SDL_KEYUP || e.type == SDL_TEXTINPUT)
                    continue;
            }
            /* The mouse: moving it over a bar chooses the bar, a left click presses it (or its minus or plus), a
               right click goes back, and the wheel scrolls a long list. A click on nothing or on a gray bar does
               nothing. While the Esc menu is open, the mouse is its own. */
            if (menu_is_open() && (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN ||
                                   e.type == SDL_MOUSEBUTTONUP || e.type == SDL_MOUSEWHEEL))
                continue;
            if (e.type == SDL_MOUSEMOTION) {
                if (mouse_picture(window, e.motion.x, e.motion.y, &mouseX, &mouseY)) {
                    mouseOn = 1;
                    mouseMoved = 1;
                }
                continue;
            }
            if (e.type == SDL_MOUSEBUTTONDOWN) {
                if (e.button.button == SDL_BUTTON_RIGHT) {
                    pressB = 1;
                } else if (e.button.button == SDL_BUTTON_LEFT &&
                           mouse_picture(window, e.button.x, e.button.y, &mouseX, &mouseY)) {
                    int part, r = G64TitleHit(mouseX, mouseY, &part);
                    mouseOn = 1;
                    if (r >= 0 && r < rowCount && !(rows[r].flags & G64_TITLE_OFF)) {
                        L.selected = r;
                        if (part != 0)
                            change = part;
                        else
                            pressA = 1;
                    }
                }
                continue;
            }
            if (e.type == SDL_MOUSEWHEEL) {
                wheel += e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
                continue;
            }
            if (e.type == SDL_KEYDOWN || e.type == SDL_TEXTINPUT)
                keysUsed = 1;
            if (e.type == SDL_KEYDOWN) {
                SDL_Keycode k = e.key.keysym.sym;
                if (k == SDLK_UP)
                    move = -1;
                else if (k == SDLK_DOWN || k == SDLK_TAB)
                    move = 1;
                else if (k == SDLK_LEFT)
                    change = -1;
                else if (k == SDLK_RIGHT)
                    change = 1;
                else if (k == SDLK_RETURN || k == SDLK_KP_ENTER)
                    pressA = 1;
                else if (k == SDLK_ESCAPE)
                    pressB = 1;
                else if (k == SDLK_BACKSPACE)
                    erase = 1;
                else if (k == SDLK_v && (e.key.keysym.mod & KMOD_CTRL)) {
                    char *clip = SDL_GetClipboardText();
                    if (clip) {
                        snprintf(typed, sizeof typed, "%s", clip);
                        SDL_free(clip);
                    }
                }
            } else if (e.type == SDL_TEXTINPUT) {
                size_t n = strlen(typed);
                snprintf(typed + n, sizeof typed - n, "%s", e.text.text);
            }
        }
        if (keys && *keys && ++keyFrame % 15 == 0) {
            const char *end = strchr(keys, ',');
            size_t n = end ? (size_t)(end - keys) : strlen(keys);
            if (n == 2 && !strncmp(keys, "up", 2))
                move = -1;
            else if (n == 4 && !strncmp(keys, "down", 4))
                move = 1;
            else if (n == 4 && !strncmp(keys, "left", 4))
                change = -1;
            else if (n == 5 && !strncmp(keys, "right", 5))
                change = 1;
            else if (n == 1 && keys[0] == 'a')
                pressA = 1;
            else if (n == 1 && keys[0] == 'b')
                pressB = 1;
            else if (n == 4 && !strncmp(keys, "back", 4))
                erase = 1;
            else if (n == 2 && !strncmp(keys, "pa", 2))
                pressA = padA = 1;
            else if (n == 2 && !strncmp(keys, "pl", 2))
                change = padChange = -1;
            else if (n == 2 && !strncmp(keys, "pr", 2))
                change = padChange = 1;
            else if (n == 2 && !strncmp(keys, "pz", 2))
                padErase = 1;
            else if (n > 2 && !strncmp(keys, "t:", 2))
                snprintf(typed, sizeof typed, "%.*s", (int)(n - 2), keys + 2);
            keys = end ? end + 1 : keys + n;
        }
        /* The controller, as the game reads it. A move repeats every quarter second while it's held; A, B and Z act
           once for each press. */
        {
            int held = menu_is_open() ? 0 : g64_title_pad();
            int dir = held & (G64_PAD_UP | G64_PAD_DOWN | G64_PAD_LEFT | G64_PAD_RIGHT);
            int now = held & ~padHeld;
            if (dir != 0 && ((now & dir) || SDL_GetTicks() - padAt > 250)) {
                if (dir & G64_PAD_UP)
                    move = -1;
                else if (dir & G64_PAD_DOWN)
                    move = 1;
                else
                    change = padChange = (dir & G64_PAD_LEFT) ? -1 : 1;
                padAt = SDL_GetTicks();
            }
            if (now & G64_PAD_A)
                pressA = padA = 1;
            if (now & G64_PAD_B)
                pressB = 1;
            if (now & G64_PAD_Z)
                padErase = 1;
            if (now)
                keysUsed = 1;
            padHeld = held;
        }
        if (keysUsed)
            mouseOn = 0;
        /* The wheel scrolls a long list: up shows the rows before. It stops at the list's ends. */
        if (wheel != 0 && !L.connecting) {
            if (scrolls(L.page)) {
                L.optTop -= wheel;
                if (L.optTop > top_max(L.page))
                    L.optTop = top_max(L.page);
                if (L.optTop < 0)
                    L.optTop = 0;
            } else if (L.page == PAGE_JOIN) {
                int n = netplay_rooms_count();
                L.roomTop -= wheel;
                if (L.roomTop > n - ROOMS_SHOWN)
                    L.roomTop = n - ROOMS_SHOWN;
                if (L.roomTop < 0)
                    L.roomTop = 0;
            }
            mouseMoved = 1;
        }

        if (L.connecting) {
            int r = netplay_poll();
            if (r > 0) {
                *level = netplay_level();
                *players = netplay_players();
                G64TitleOn(0);
                SDL_StopTextInput();
                return 1;
            }
            if (r < 0) {
                snprintf(L.error, sizeof L.error, "%s", netplay_error());
                L.roomsSeen = -1;
                L.leaveAsk = 0;
                netplay_cancel();
                L.connecting = 0;
                L.page = L.back;
                L.selectWhat = L.backWhat;
                L.optTop = top_max(L.page);
                if (L.trying)
                    editor_gone(&L, rom, romSize);
                /* A download may have come in before the game failed. */
                refresh_packs();
            }
        }
        room = netplay_room_code();
        if (L.connecting && L.hosting && room[0] && !printed) {
            printf("g64coopdx: Room code: %s\n", room);
            fflush(stdout);
            printed = 1;
        }
        /* The open games that hosts have listed, for this build. The titles are other players' text. */
        if (!L.connecting && (L.page == PAGE_JOIN || (autoPress && !strcmp(autoPress, "list"))))
            netplay_rooms_refresh(relay);

        /* An error from before goes when the list of open games changes. The first list after the error only
           counts the games. */
        if (!L.connecting && L.page == PAGE_JOIN && netplay_rooms_count() >= 0) {
            if (L.roomsSeen >= 0 && netplay_rooms_count() != L.roomsSeen)
                L.error[0] = 0;
            L.roomsSeen = netplay_rooms_count();
        }

        build_page(&L);

        /* The mouse over a bar chooses it. Only a move counts (or the wheel, which moves the rows under it): a mouse
           that rests leaves the keys' choice alone. */
        if (mouseOn && mouseMoved && !menu_is_open()) {
            int part, r = G64TitleHit(mouseX, mouseY, &part);
            if (r >= 0 && r < rowCount && !(rows[r].flags & G64_TITLE_OFF))
                L.selected = r;
        }

        /* The tests' presses. */
        if (soloNow > 0 && --soloNow == 0) {
            netplay_rooms_close();
            G64TitleOn(0);
            SDL_StopTextInput();
            return 0;
        }
        if (autoPress && !L.connecting) {
            if (!strcmp(autoPress, "host")) {
                if (start(&L, rom, romSize, NULL, PAGE_HOST)) {
                    printed = 0;
                }
                autoPress = NULL;
            } else if (!strncmp(autoPress, "join:", 5)) {
                start(&L, rom, romSize, L.code, PAGE_JOIN);
                autoPress = NULL;
            } else if (!strcmp(autoPress, "canvas")) {
                start_editor(&L, rom, romSize, -1, 1, NULL);
                autoPress = NULL;
            } else if (!strcmp(autoPress, "levels")) {
                L.file = 1;
                start_single(&L, rom, romSize, NETPLAY_SINGLE_LEVELS, 10, NULL);
                autoPress = NULL;
            } else if (!strcmp(autoPress, "cheats")) {
                L.file = 1;
                start_single(&L, rom, romSize, NETPLAY_SINGLE_CHEATS, 0, NULL);
                autoPress = NULL;
            } else if (!strcmp(autoPress, "pack") && packCount > 0) {
                start_single(&L, rom, romSize, NETPLAY_SINGLE_PACK, 0, packList[0].dir);
                autoPress = NULL;
            } else if (!strcmp(autoPress, "editlevel")) {
                start_editor(&L, rom, romSize, 10, 0, NULL);
                autoPress = NULL;
            } else if (!strcmp(autoPress, "editpack") && packCount > 0) {
                start_editor(&L, rom, romSize, -1, 0, packList[0].dir);
                autoPress = NULL;
            } else if (!strcmp(autoPress, "list") && netplay_rooms_count() > 0) {
                const net_room *r = netplay_room(0);
                char c[NETPLAY_ROOM_CODE + 1];
                snprintf(c, sizeof c, "%s", r->code);
                start(&L, rom, romSize, c, PAGE_JOIN);
                autoPress = NULL;
            }
        } else if (autoPress && L.connecting && L.hosting && !strcmp(autoPress, "start")) {
            netplay_start_now();
            autoPress = NULL;
        }
        if (startAt > 0 && L.connecting && L.hosting && netplay_joined() >= startAt) {
            netplay_start_now();
            startAt = 0;
        }
        if (accept && netplay_pack_asking()) {
            netplay_pack_answer(!strcmp(accept, "yes"));
            accept = NULL;
        }

        /* On the list of open games, moving past its first or last shown game shows the one before or after. */
        if (move != 0 && L.page == PAGE_JOIN && rowCount > 2 && rows[L.selected].what == R_ROOM) {
            int n = netplay_rooms_count();
            if (move > 0 && L.selected == rowCount - 1 && L.roomTop + ROOMS_SHOWN < n) {
                L.roomTop++;
                move = 0;
            } else if (move < 0 && L.selected == 2 && L.roomTop > 0) {
                L.roomTop--;
                move = 0;
            }
        }
        /* Up and down go to the next row that isn't grayed out. Past the first or last row, the choice goes round to
           the other end. The window of rows follows the choice. */
        if (move != 0 && rowCount > 0 && rowAll > 0) {
            int i, s = rowFirst + L.selected;
            for (i = 0; i < rowAll; i++) {
                s = (s + move + rowAll) % rowAll;
                if (s >= ROWS_ALL || !(rowFlagsAll[s] & G64_TITLE_OFF))
                    break;
            }
            if (s < L.optTop)
                L.optTop = s;
            else if (s >= L.optTop + G64_TITLE_ROWS)
                L.optTop = s - (G64_TITLE_ROWS - 1);
            L.selected = s - L.optTop;
            build_page(&L);
        }
        what = rowCount > 0 ? rows[L.selected].what : -1;

        /* Typing goes into the chosen row when it holds text: the name, the title or the room code. Backspace
           takes a character away there; elsewhere it goes back, as B does. */
        if (what == R_NAME || what == R_TITLE || what == R_CODE) {
            char *buf = what == R_NAME ? nameText : what == R_TITLE ? L.title : L.code;
            size_t size = what == R_NAME ? sizeof nameText : what == R_TITLE ? sizeof L.title : sizeof L.code;
            size_t n = strlen(buf);
            int changed = 0;
            const char *t;
            /* The controller's Z takes the last letter away, as Backspace does. */
            if ((erase || padErase) && n > 0) {
                buf[--n] = 0;
                changed = 1;
            }
            for (t = typed; *t; t++) {
                /* A name or a title takes only what the game's fonts draw: other players see it in them. */
                char c = what == R_CODE ? code_char(*t) : G64TitleDrawable(*t) ? *t : 0;
                if (c && n + 1 < size) {
                    buf[n++] = c;
                    buf[n] = 0;
                    changed = 1;
                }
            }
            /* The controller: left and right step the last letter through the letters a row takes, and past the
               first one take it away; A adds a letter. A complete room code joins on A instead. */
            if (padChange || (padA && !(what == R_CODE && n == NETPLAY_ROOM_CODE))) {
                const char *set = what == R_CODE ? codeChars : textChars;
                int count = (int)strlen(set);
                if (padA && n + 1 < size) {
                    buf[n++] = set[0];
                    buf[n] = 0;
                    changed = 1;
                } else if (padChange && n > 0) {
                    const char *at = strchr(set, buf[n - 1] >= 'a' && buf[n - 1] <= 'z' ? buf[n - 1] - 'a' + 'A'
                                                                                        : buf[n - 1]);
                    int i = at ? (int)(at - set) + padChange : 0;
                    if (i < 0) {
                        buf[--n] = 0;
                    } else {
                        buf[n - 1] = set[i % count];
                    }
                    changed = 1;
                } else if (padChange > 0 && n + 1 < size) {
                    buf[n++] = set[0];
                    buf[n] = 0;
                    changed = 1;
                }
                if (padA)
                    pressA = 0;
            }
            if (changed && what == R_NAME)
                save_name();
            if (changed && what == R_TITLE) {
                netplay_set_public(netplay_public(), L.title);
                save_options(L.wanted);
            }
        } else if (erase && !L.connecting) {
            /* Backspace doesn't cancel a wait: on that page only B, Escape and CANCEL do. */
            pressB = 1;
        }
        /* A NAME left empty is the name that the program uses: it shows once the row isn't chosen. */
        if (what != R_NAME && !nameText[0])
            snprintf(nameText, sizeof nameText, "%s", netplay_name());
        /* A move to another row takes an old error away. */
        if ((move != 0 || change != 0) && !L.connecting)
            L.error[0] = 0;

        /* Left and right change a value. */
        if (change != 0) {
            switch (what) {
                case R_PLAYERS:
                    L.wanted += change;
                    L.wanted = L.wanted < 2 ? 16 : L.wanted > 16 ? 2 : L.wanted;
                    save_options(L.wanted);
                    break;
                case R_BALL_CONTROLS:
                    netplay_set_normal_ball(!netplay_host_normal_ball());
                    save_options(L.wanted);
                    break;
                case R_ANY_BALL:
                    netplay_set_any_ball(!netplay_host_any_ball());
                    save_options(L.wanted);
                    break;
                case R_ANY_WORLD:
                    netplay_set_any_world(!netplay_host_any_world());
                    save_options(L.wanted);
                    break;
                case R_LISTED:
                    netplay_set_public(!netplay_public(), L.title);
                    save_options(L.wanted);
                    break;
                case R_LEVEL:
                    netplay_set_host_level((netplay_host_level() + change + NETPLAY_HOST_LEVELS) % NETPLAY_HOST_LEVELS);
                    save_options(L.wanted);
                    break;
                case R_COLORS:
                    choice = (choice + change + CUSTOM + 1) % (CUSTOM + 1);
                    apply_colors();
                    save_colors();
                    break;
                case R_GLOVE_MODEL:
                case R_BALL_MODEL: {
                    int kind = what == R_GLOVE_MODEL ? G64_MODEL_GLOVE : G64_MODEL_BALL, n = G64ModelCount(kind);
                    models[kind] = (model_of(kind) + change + n) % n;
                    apply_colors();
                    save_colors();
                    break;
                }
                case R_GLOVE:
                case R_BALL:
                    step_shade(&custom[what == R_GLOVE ? 0 : 1], change);
                    apply_colors();
                    save_colors();
                    break;
                case R_DELAY: {
                    int d = netplay_input_delay() + change;
                    netplay_set_input_delay(d < 0 ? 0 : d > 8 ? 8 : d);
                    save_options(L.wanted);
                    break;
                }
                case R_SENSITIVITY:
                    port_set_mouse_sensitivity(port_mouse_sensitivity() + change);
                    break;
                case R_FREE_CAMERA:
                    port_set_free_camera(!port_free_camera());
                    break;
                case R_INVERT_Y:
                    port_set_invert_y(!port_invert_y());
                    break;
                case R_TAGS:
                    netplay_set_name_tags(!netplay_name_tags());
                    save_options(L.wanted);
                    break;
                case R_PACK:
                    /* The packs and none, one after another. */
                    choose_pack(&L, packChoice + change < -1 ? packCount - 1 : packChoice + change >= packCount ? -1
                                                                                                : packChoice + change,
                                rom, romSize);
                    change = 0;
                    break;
                default:
                    break;
            }
        }

        /* A presses the chosen row. */
        if (pressA) {
            switch (what) {
                case R_HOST_PAGE:
                case R_JOIN_PAGE:
                case R_SINGLE_PAGE:
                case R_MULTI_PAGE:
                case R_EDITOR_PAGE:
                case R_SETTINGS_PAGE:
                case R_MODS_PAGE:
                case R_PLAYER_PAGE:
                case R_CAMERA_PAGE:
                case R_ONLINE_PAGE:
                case R_LEVELS_PAGE:
                case R_PACKS_PAGE:
                case R_SAVES_PAGE:
                    L.page = what == R_HOST_PAGE       ? PAGE_HOST
                             : what == R_JOIN_PAGE     ? PAGE_JOIN
                             : what == R_SINGLE_PAGE   ? PAGE_SINGLE
                             : what == R_MULTI_PAGE    ? PAGE_MULTI
                             : what == R_EDITOR_PAGE   ? PAGE_EDITOR
                             : what == R_SETTINGS_PAGE ? PAGE_SETTINGS
                             : what == R_MODS_PAGE     ? PAGE_MODS
                             : what == R_PLAYER_PAGE   ? PAGE_PLAYER
                             : what == R_CAMERA_PAGE   ? PAGE_CAMERA
                             : what == R_LEVELS_PAGE   ? PAGE_LEVELS
                             : what == R_PACKS_PAGE    ? PAGE_PACKS
                             : what == R_SAVES_PAGE    ? PAGE_SAVES
                                                       : PAGE_ONLINE;
                    L.selected = 0;
                    L.optTop = 0;
                    L.error[0] = 0;
                    if (L.page == PAGE_SINGLE)
                        netplay_save_files(L.files);
                    /* The pages with packs read the list again: a pack may have come or gone. */
                    if (L.page == PAGE_MODS || L.page == PAGE_PACKS || L.page == PAGE_SAVES || L.page == PAGE_EDITOR ||
                        L.page == PAGE_SINGLE)
                        refresh_packs();
                    /* MODS opens on the chosen pack. */
                    if (L.page == PAGE_MODS && packChoice >= 0)
                        mods_show(&L, packChoice);
                    break;
                case R_CONTROLS:
                case R_PICTURE:
                case R_SOUND:
                    menu_open_window(what == R_CONTROLS ? MENU_WINDOW_CONTROLS
                                     : what == R_PICTURE ? MENU_WINDOW_GRAPHICS
                                                         : MENU_WINDOW_AUDIO);
                    /* A test: G64_LAUNCHER_LOG=1 prints the window that opens. */
                    if (getenv("G64_LAUNCHER_LOG")) {
                        printf("start screen window: %s\n", what == R_CONTROLS ? "CONTROLS"
                                                         : what == R_PICTURE ? "PICTURE"
                                                                             : "SOUND");
                        fflush(stdout);
                    }
                    break;
                case R_MOD:
                    /* NONE is chosen at once. A pack opens its page. */
                    if (rows[L.selected].room < 0) {
                        choose_pack(&L, -1, rom, romSize);
                    } else {
                        int m = rows[L.selected].room;
                        snprintf(L.modDir, sizeof L.modDir, "%s", packList[m].dir);
                        if (packList[m].gameData == -2)
                            packList[m].gameData = netplay_pack_game_data(packList[m].dir, rom, romSize);
                        L.page = PAGE_MOD;
                        L.deleteAsk = 0;
                        L.selected = 0;
                        L.optTop = 0;
                        L.error[0] = 0;
                    }
                    break;
                case R_MOD_CHOOSE:
                    choose_pack(&L, rows[L.selected].room, rom, romSize);
                    if (!L.error[0])
                        mods_show(&L, packChoice);
                    break;
                case R_MOD_PLAY:
                    start_single(&L, rom, romSize, NETPLAY_SINGLE_PACK, -1, packList[rows[L.selected].room].dir);
                    break;
                case R_MOD_EDIT:
                    start_editor(&L, rom, romSize, -1, 0, packList[rows[L.selected].room].dir);
                    break;
                case R_MOD_CHECK:
                    check_pack(rows[L.selected].room, rom, romSize);
                    break;
                case R_MOD_DELETE:
                    L.deleteAsk = 1;
                    L.selected = 1;
                    break;
                case R_DELETE_YES:
                    if (mod_index(&L) >= 0)
                        delete_pack(&L, mod_index(&L), rom, romSize);
                    break;
                case R_DELETE_NO:
                    L.deleteAsk = 0;
                    L.selectWhat = R_MOD_DELETE;
                    break;
                case R_CANVAS:
                    start_editor(&L, rom, romSize, -1, 1, NULL);
                    break;
                case R_EDIT_LEVEL:
                    start_editor(&L, rom, romSize, rows[L.selected].room, 0, NULL);
                    break;
                case R_EDIT_PACK:
                    start_editor(&L, rom, romSize, -1, 0, packList[rows[L.selected].room].dir);
                    break;
                case R_CONTINUE:
                    soloContinueSlot = solo_last();
                    soloNewGame = 0;
                    netplay_rooms_close();
                    G64TitleOn(0);
                    SDL_StopTextInput();
                    return 0;
                case R_NEW_GAME:
                    soloContinueSlot = -1;
                    soloNewGame = 1;
                    netplay_rooms_close();
                    G64TitleOn(0);
                    SDL_StopTextInput();
                    return 0;
                case R_LEVEL_SELECT:
                case R_CHEATS: {
                    /* SAVE FILE opens on the file played last. */
                    int last = solo_last();
                    singleTool = what == R_CHEATS ? NETPLAY_SINGLE_CHEATS : NETPLAY_SINGLE_LEVELS;
                    netplay_save_files(L.files);
                    L.page = PAGE_FILES;
                    show_row(&L, last >= 0 && L.files[last].used ? last : 0);
                    L.error[0] = 0;
                    break;
                }
                case R_FILE:
                    L.file = rows[L.selected].room;
                    L.page = PAGE_PLAY;
                    L.optTop = 0;
                    L.selected = 0;
                    L.error[0] = 0;
                    break;
                case R_LOAD_PAGE:
                    refresh_packs();
                    L.page = PAGE_LOAD;
                    L.optTop = 0;
                    L.selected = 0;
                    L.error[0] = 0;
                    break;
                case R_PLAY_LEVEL:
                    start_single(&L, rom, romSize, singleTool, rows[L.selected].room, NULL);
                    break;
                case R_LOAD_PACK:
                    start_single(&L, rom, romSize, NETPLAY_SINGLE_PACK, -1, packList[rows[L.selected].room].dir);
                    break;
                case R_ALONE:
                    netplay_rooms_close();
                    G64TitleOn(0);
                    SDL_StopTextInput();
                    return 0;
                case R_QUIT:
                    netplay_cancel();
                    G64TitleOn(0);
                    SDL_StopTextInput();
                    return -1;
                case R_TRY: {
                    /* The pack's level alone: a game hosted on this machine, with no relay, that starts at once in
                       the pack's level. Nobody else can join it. */
                    char err[160];
                    netplay_set_start_alone(1);
                    netplay_set_start_level(netplay_pack_level());
                    L.error[0] = 0;
                    if (netplay_start(NULL, 0, NULL, NULL, 2, 0, rom, romSize, err, sizeof err) != 0) {
                        snprintf(L.error, sizeof L.error, "%s", err);
                        netplay_set_start_alone(0);
                        netplay_set_start_level(-1);
                    } else {
                        L.connecting = 1;
                        L.hosting = 1;
                        L.trying = 1;
                        L.copied = 0;
                        L.back = PAGE_HOST;
                        L.backWhat = R_TRY;
                        L.selected = 0;
                    }
                    break;
                }
                case R_HOST:
                    if (packLocal)
                        break;
                    if (start(&L, rom, romSize, NULL, PAGE_HOST))
                        printed = 0;
                    break;
                case R_CODE:
                case R_JOIN:
                    if (strlen(L.code) == NETPLAY_ROOM_CODE)
                        start(&L, rom, romSize, L.code, PAGE_JOIN);
                    break;
                case R_ROOM: {
                    const net_room *r = netplay_room(rows[L.selected].room);
                    char c[NETPLAY_ROOM_CODE + 1];
                    if (r != NULL) {
                        snprintf(c, sizeof c, "%s", r->code);
                        start(&L, rom, romSize, c, PAGE_JOIN);
                    }
                    break;
                }
                case R_COPY:
                    SDL_SetClipboardText(room);
                    L.copied = 1;
                    break;
                case R_START_NOW:
                    netplay_start_now();
                    break;
                case R_CANCEL:
                    pressB = 1;
                    break;
                case R_PACK_YES:
                case R_PACK_NO:
                    netplay_pack_answer(what == R_PACK_YES);
                    break;
                case R_LEAVE_YES:
                    L.leaveAsk = 0;
                    pressB = 2; /* the answer: leave */
                    break;
                case R_LEAVE_NO:
                    L.leaveAsk = 0;
                    L.selected = 0;
                    break;
                default:
                    break;
            }
        }
        /* B goes back to the first page. On a waiting page it cancels. */
        /* A host leaving the HOSTING page is asked once more: the room goes for everyone in it. B again keeps it. */
        if (pressB == 1 && L.connecting && L.hosting && !L.trying) {
            L.leaveAsk = !L.leaveAsk;
            L.selected = 1;
            pressB = 0;
        }
        /* B on a pack's page: from DELETE? back to the page, from the page back to MODS on the pack's row. */
        if (pressB && !L.connecting && L.page == PAGE_MOD) {
            if (L.deleteAsk) {
                L.deleteAsk = 0;
                L.selectWhat = R_MOD_DELETE;
            } else {
                mods_show(&L, mod_index(&L));
            }
            L.error[0] = 0;
            pressB = 0;
        }
        if (pressB) {
            if (L.connecting) {
                netplay_cancel();
                L.connecting = 0;
                L.page = L.back;
                L.selectWhat = L.backWhat;
                L.optTop = top_max(L.page);
                if (L.trying)
                    editor_gone(&L, rom, romSize);
                refresh_packs();
            } else if (L.page != PAGE_MAIN) {
                int from;
                L.page = parent_of(L.page, &from);
                L.selectWhat = from;
                L.optTop = 0;
            }
            L.error[0] = 0;
        }

        /* The page with this frame's changes, then the game's frame. The game's pointer stands at the mouse while
           the mouse is in use. The system's cursor shows only while the Esc menu is open (its windows show it). */
        build_page(&L);
        G64TitlePointer(mouseOn && !menu_is_open(), mouseX, mouseY);
        if (!menu_is_open())
            SDL_ShowCursor(SDL_DISABLE);
        g64_title_frame(window);
        menu_music_tick();
        menu_draw(window);
        SDL_GL_SwapWindow(window);
        SDL_Delay(10);
    }
}


/* The online game's pause menu, its chat lines over the picture and a script's line are drawn by the game itself,
   in the game's own style (netplay.c calls G64MenuView, G64ChatView and G64LineView before each picture). Nothing
   of them is drawn here. */
void g64_pause_draw(SDL_Window *window) {
    (void)window;
}
