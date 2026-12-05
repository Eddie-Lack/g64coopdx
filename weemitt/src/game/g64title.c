/* g64coopdx: the start screen of the online program in the style of the game's title menu. The program
   (g64launcher.cpp) runs the game's own title screen behind it, and sets the game's state back to before the title
   when the player has chosen (platform.c, g64_title_end). While the start screen is on, the title menu's own words
   and its controller input are off: the title's bars carry the start screen's rows, and its glove shows the player's
   colors. The program describes the page before each frame with the G64Title functions below. */
PORT_C_BEGIN
#include "common.h"
#include "libc.h"
#include "maths.h"
#include "overlay.h"
#include "actor.h"
#include "camera.h"
#include "delta.h"
#include "enums.h"
#include "text.h"
#include "jalloc.h"
#include "g64title.h"
#include "display.h"

struct Text *NEW_TEXT(s16 x, s16 y, u8 r, u8 g, u8 b, u8 a, f32 sx, f32 sy, u8 oneShot, char *str, u8 centre);
void SetFont(u8 type);
s16 GetStringPixelLength(char *str, f32 sx, f32 sy);
void TitleScreenCameraSpin2(void);
void LoadObjectBank(s32 num);
void LoadTextureBank(s32 num);
void GetQuaternionFromXYZRot(Quat *q, Vec3 *rot);
void InitActorStructures(Actor *actor, s32 n);
void AnimateActor(Actor *actor, s32 animNum, s32 loop, s32 queue, f32 speed);
void initFGObject(char *NameString, f32 XPos, f32 YPos, f32 ZPos, f32 XRot, f32 YRot, f32 ZRot, f32 XSize, f32 YSize,
                  f32 ZSize, s32 TL);

extern PTR32(Actor) foregroundObjects[];
extern s32 numForegroundObjects;
extern Overlay ballPicOL;
extern Overlay gloverOL[6];
extern f32 animFloat;
extern s32 demoTimer;
extern s32 cameFromTitle;
extern s32 frameCount2;
extern s32 aimBallX;
extern s32 aimBallY;

/* The page: what the program asks for. */
typedef struct {
    char label[40];
    char value[40];
    s32 flags;
} TitleRow;

#define NOTES 10

/* The panels at the right of the menu's layout (G64TitleLayout): a heading, large text such as a room code, and rows
   of small text, each with a tag at its right and a colored mark at its left. */
#define TITLE_PANELS 2
#define PANEL_ROWS 8
typedef struct {
    char text[32];
    char tag[24];
    u32 mark; /* 0, or G64_TITLE_COLOR_SET plus 0xRRGGBB */
} PanelRow;
typedef struct {
    char heading[24];
    char big[16];
    PanelRow rows[PANEL_ROWS];
    s32 count;
} TitlePanel;

static struct {
    s32 on;
    char heading[40];
    TitleRow rows[G64_TITLE_ROWS];
    s32 count;
    s32 selected;
    char notes[NOTES][64];
    u32 noteColor[NOTES];
    s32 noteCount;
    char big[16];
    u32 glove;
    u32 ball;
    s32 menu; /* the menu's layout: the bars at the left, the panels at the right, over a level */
    TitlePanel panels[TITLE_PANELS];
    s32 panelCount;
    char tag[24]; /* the small tag at the top right: the name of the level behind the page */
    s32 showGlove; /* the menu's layout shows the glove and the ball */
} page;

/* The game draws text and pictures through one buffer of about 180 letters a frame (overlay_dl, font.c). The start
   screen has more text than that: while it's on, the game draws them through two larger buffers on the game's
   heap, one for each picture buffer. */
#define TEXT_GFX 12000
static Gfx *textGfx[2];

Gfx *G64TitleTextStart(s32 buffer) {
    return page.on && textGfx[0] != NULL ? textGfx[buffer ? 0 : 1] : NULL;
}

/* 1 when the buffer has no room left for n more letters or pictures. */
s32 G64TitleTextFull(Gfx *next, s32 n) {
    Gfx *start = textGfx[0] <= next && next < textGfx[0] + TEXT_GFX ? textGfx[0] : textGfx[1];
    return next + NUM_DL(n) > start + TEXT_GFX;
}

/* What the start screen keeps from frame to frame: the bars it added to the title's, each row's spin, and the row
   that was chosen before. */
static s32 barsMade;
static f32 jog[G64_TITLE_ROWS]; /* from 6.28 down to 0 after the row is chosen */
static s32 lastSelected = -1;
static s32 lastCount = -1;
static f32 gloveTurn;
/* A test: the glove and ball stand still at a set turn (G64TitleTurn). */
static s32 turnFixed;
static f32 turnAt;

/* Where each bar of the frame drawn last lies in the 320x240 picture, for the mouse (G64TitleHit): its top and
   bottom, its ends, and the ends of its text. */
static struct {
    s32 count;
    f32 x0[G64_TITLE_ROWS], x1[G64_TITLE_ROWS], y0[G64_TITLE_ROWS], y1[G64_TITLE_ROWS];
    f32 textL[G64_TITLE_ROWS], textR[G64_TITLE_ROWS];
} hits;
/* The mouse is the pointer: the glove beside the chosen bar stands at the mouse instead (G64TitlePointer). */
static s32 pointerOn;
static f32 pointerX, pointerY;

/* The glove stands, then shows one of these moves, then stands again, a few seconds each, as a character does on a
   fighting game's character screen. Each move plays at its own speed. A move that loops plays for SHOW_TIME; a move
   that doesn't plays once. The game's own queue starts the next move when the one before has ended (AnimateActor),
   as the title's glove does. None of them needs the ball. */
typedef struct {
    s32 anim;
    s32 loop;
} ShowMove;
static const ShowMove showMoves[] = {
    {HANDANIM_WAVE, 0},  {HANDANIM_TIPTOE, 1},    {HANDANIM_THUMBSUP, 0}, {HANDANIM_CARTWHEEL, 0},
    {HANDANIM_OKAY, 0},  {HANDANIM_DENIS, 1},     {HANDANIM_POINTCYCLE, 1}, {HANDANIM_RUN, 1},
};
#define SHOW_MOVES ((s32)(sizeof showMoves / sizeof showMoves[0]))
/* Original frames that the glove stands between two moves, and that a looping move lasts. */
#define SHOW_TIME 90
static s32 showMove;
static s32 showTime;
static s32 showing; /* 1 while a move plays, 0 while the glove stands */

/* The name at the left, where the title has its Glover logo: one letter above the other. */
static const char logoName[] = "G64COOPDX";

/* The title's four bars are foreground objects 0 to 3, and 4 is its logo. The start screen adds three more bars
   (5 to 7), the player's glove (8) and ball (9). The game's list holds 10 objects. */
#define PLAYER_GLOVE 8
#define PLAYER_BALL 9
/* The bars: the title's four and the three more. A page draws up to G64_TITLE_ROWS of them; the others are parked
   below the picture. */
#define TITLE_BARS 7
/* Where the bars stand, in the title screen's world: their middle is at x 185 (MID) of the picture. The player's
   glove and ball turn at the right of them. */
#define BAR_X -31.0f
#define MID 185
/* In the menu's layout (G64TitleLayout) the bars' middle is at x MENU_MID, at the left, and they are a little
   narrower. One point of the picture is BAR_STEP of the title's world at the bars' depth. */
#define MENU_MID 80
/* The pointer's place in the menu's layout: right of the bars. */
#define MENU_POINTER_X 148
/* The bars turn around a point left of their middle: in the menu's layout they move right by this much, and their
   middle meets the text's. */
#define MENU_BAR_SHIFT 9.0f
/* The fingertip of the pointer's glove, from the pointer's place (ballPicOL). */
#define POINTER_TIP_X 15.0f
#define POINTER_TIP_Y (-6.0f)
/* The glove's place in the menu's layout, at the right above the panels. */
#define MENU_GLOVE_X -110.0f
#define MENU_GLOVE_Y 62.0f
#define MENU_BAR_SCALE 1.0f
/* The rows in the menu's layout, as row_layout gives them: the first row's place, the distance from one row's middle
   to the next, the bars' height and the letters' size. Five rows (G64_TITLE_ROWS) leave a clear gap between two bars
   and end above the notes. */
#define MENU_TOP 54.0f
#define MENU_STEP 31.0f
#define MENU_SIZE 0.62f
#define MENU_TEXT 0.66f
/* The first note's place below the last row's: the bar's lower half and a little room. */
#define MENU_NOTE_GAP 15.0f
#define BAR_STEP (1.0f / 0.687f)
/* The panels at the right: their left and right ends, and the bottom of the last one. */
#define PANEL_X0 166
#define PANEL_X1 312
#define PANEL_BOTTOM 228
/* The bars' width: the red tile is TILE_WIDTH points wide at a scale of 1. A row's text keeps TILE_MARGIN from the
   tile's ends, and a row with a minus and a plus keeps ARROW_ROOM more on each side for them. */
#define BAR_SCALE 1.1f
#define TILE_WIDTH 126.0f
#define TILE_MARGIN 8.0f
#define ARROW_ROOM 14.0f
/* The tint of a row's value. The large font's own letters are yellow with a red edge: the tint makes them green. */
#define HERE_TINT 0xFFA01E
static Actor *bar(s32 i) {
    return foregroundObjects[i < 4 ? i : i + 1];
}

/* The characters of the game's two fonts (text.c): the large font (0) of the rows and the small font (1) of the
   notes. The game reads them from the ROM at power-on. */
extern char letters_index[];
extern char help_letters_index[];
char *my_strchr(char *s, char c);

/* 1 when the font draws c, a printable ASCII character that isn't the percent sign. The game draws a character
   that its font lacks with whatever picture was in that place before (text_sprite), so such a character must not
   reach the game. */
static s32 drawable(char c, s32 font) {
    char *index = font ? help_letters_index : letters_index;
    if (c < 32 || c >= 127 || c == '%')
        return 0;
    if (index[0] == 0)
        return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ';
    return my_strchr(index, c) != NULL;
}

int G64FontDraws(char c, s32 font) {
    return drawable(c, font);
}

int G64TitleDrawable(char c) {
    if (c >= 'a' && c <= 'z')
        c = c - 'a' + 'A';
    return drawable(c, 0) && drawable(c, 1);
}

/* Copies the program's text into the page, for the font that draws it. The game's fonts have capitals, digits and a
   few marks only. A character the font lacks becomes a space; the percent sign would be read as a format. The small
   font draws the controller's buttons for the bytes from 0xA3 up, which a name or a title that another player typed
   must not have. */
static void copy_text_in(char *out, s32 size, const char *text, s32 font) {
    s32 n = 0;
    for (; text != NULL && *text != 0 && n < size - 1; text++) {
        char c = *text;
        if (c >= 'a' && c <= 'z')
            c = c - 'a' + 'A';
        out[n++] = drawable(c, font) ? c : ' ';
    }
    out[n] = 0;
}

static void copy_text(char *out, s32 size, const char *text) {
    copy_text_in(out, size, text, 0);
}

void G64TitleOn(int on) {
    page.on = on;
}

void G64TitlePage(const char *heading) {
    copy_text(page.heading, sizeof page.heading, heading);
    page.count = 0;
    page.selected = 0;
    page.noteCount = 0;
    page.big[0] = 0;
    page.panelCount = 0;
    page.tag[0] = 0;
    page.showGlove = 0;
}

void G64TitleGlove(int on) {
    page.showGlove = on;
}

void G64TitleLayout(int menu) {
    page.menu = menu;
}

void G64TitlePanel(const char *heading) {
    TitlePanel *p;
    if (page.panelCount >= TITLE_PANELS)
        return;
    p = &page.panels[page.panelCount++];
    memset(p, 0, sizeof *p);
    copy_text(p->heading, sizeof p->heading, heading);
}

void G64TitlePanelBig(const char *text) {
    if (page.panelCount > 0)
        copy_text(page.panels[page.panelCount - 1].big, sizeof page.panels[0].big, text);
}

void G64TitlePanelRow(const char *text, const char *tag, unsigned mark) {
    TitlePanel *p;
    PanelRow *r;
    if (page.panelCount == 0)
        return;
    p = &page.panels[page.panelCount - 1];
    if (p->count >= PANEL_ROWS)
        return;
    r = &p->rows[p->count++];
    copy_text_in(r->text, sizeof r->text, text, 1);
    copy_text_in(r->tag, sizeof r->tag, tag, 1);
    r->mark = mark;
}

void G64TitleTag(const char *text) {
    copy_text_in(page.tag, sizeof page.tag, text, 1);
}

void G64TitleRow(const char *label, const char *value, int flags) {
    TitleRow *r;
    if (page.count >= G64_TITLE_ROWS)
        return;
    r = &page.rows[page.count++];
    copy_text(r->label, sizeof r->label, label);
    copy_text(r->value, sizeof r->value, value);
    r->flags = flags;
}

void G64TitleSelect(int row) {
    page.selected = row;
}

void G64TitleNote(const char *text, unsigned rgb) {
    if (page.noteCount >= NOTES)
        return;
    copy_text_in(page.notes[page.noteCount], sizeof page.notes[0], text, 1);
    page.noteColor[page.noteCount++] = rgb;
}

void G64TitleBig(const char *text) {
    copy_text(page.big, sizeof page.big, text);
}

void G64TitleTurn(int on, float angle) {
    turnFixed = on;
    turnAt = angle;
}

void G64TitleColors(unsigned glove, unsigned ball) {
    page.glove = glove;
    page.ball = ball;
}

s32 G64TitleActive(void) {
    return page.on;
}

/* The start screen over a level that another state draws first (platform.c): the title keeps that picture, and draws
   no sky and no world of its own. */
static s32 over;
void G64TitleBackdrop(int on) {
    over = on;
}

s32 G64TitleOver(void) {
    return page.on && over;
}

/* 1 once the title menu runs with the start screen's page: the program runs the game fast up to there. */
static s32 ready;
int G64TitleReady(void) {
    return ready;
}

/* The tint of the player's glove and ball: the player's colors (0 keeps the game's own colors). */
u32 G64TitleTint(Actor *a) {
    u32 c;
    if (!page.on || a == NULL || !barsMade)
        return 0;
    if (a == foregroundObjects[PLAYER_GLOVE])
        c = page.glove;
    else if (a == foregroundObjects[PLAYER_BALL])
        c = page.ball;
    else
        return 0;
    if (!(c & G64_TITLE_COLOR_SET))
        return 0;
    c &= 0xFFFFFF;
    return c ? c : 0x010101;
}

/* 1 for the first of the start screen's glove and ball: from it on, the foreground objects are drawn with the depth
   buffer (object.c). The glove's parts overlap, and without it each part covers the ones drawn before it. */
s32 G64TitleDepth(Actor *a) {
    return page.on && barsMade && a != NULL && a == foregroundObjects[PLAYER_GLOVE];
}

/* 1 for a bar of the start screen's menu: the renderer draws a black outline around it (object.c, gfx_dl.c). */
s32 G64TitleOutline(Actor *a) {
    s32 i;
    if (!page.on || a == NULL || !barsMade)
        return 0;
    for (i = 0; i < TITLE_BARS; i++)
        if (a == bar(i))
            return 1;
    return 0;
}

/* The player's chosen model for the glove or the ball on the start screen: their color word, which holds the
   model's number (g64models.h), or 0 for another actor. *kind says which. */
u32 G64TitleModelWord(Actor *a, s32 *kind) {
    if (!page.on || a == NULL || !barsMade)
        return 0;
    if (a == foregroundObjects[PLAYER_GLOVE]) {
        *kind = 0;
        return page.glove;
    }
    if (a == foregroundObjects[PLAYER_BALL]) {
        *kind = 1;
        return page.ball;
    }
    return 0;
}

/* The layout of the rows: up to four as large as the title's, more as smaller bars. step is the distance from one
   row's middle to the next. size is the bars' height: a bar is about 31 points high at size 1, with a tenth less for
   a row that isn't chosen. text is the letters' size, which leaves room in the bar above and below them. Five rows
   (G64_TITLE_ROWS) end above y 226, where the notes end. The menu's layout has its own (MENU_TOP). */
static void row_layout(s32 count, f32 *top, f32 *step, f32 *size, f32 *textSize) {
    if (count <= 4) {
        *top = 58.0f;
        *step = 40.0f;
        *size = 0.95f;
        *textSize = 0.85f;
    } else {
        *step = 176.0f / count;
        *top = 40.0f + *step / 2.0f;
        *size = *step / 40.0f;
        *textSize = 136.0f / count / 42.0f;
    }
}

/* The width that a text of the large font has on the screen at a scale. The font's space between letters is below
   0, and the sprite scales it with the letters (sprite.c), so the width is the width at scale 1 times the scale.
   GetStringPixelLength adds the space unscaled: it gives more than this at a scale below 1. */
static f32 drawn_width(char *s, f32 scale) {
    SetFont(0);
    return GetStringPixelLength(s, 1.0f, 1.0f) * scale;
}

/* Draws one line of the page's text, which copy_text has already made safe. The game keeps 63 characters of a
   text. */
static struct Text *text(s32 x, s32 y, u32 rgb, s32 alpha, f32 scale, s32 font, const char *s, s32 centre) {
    char line[64];
    s32 n;
    for (n = 0; s[n] != 0 && n < 63; n++)
        line[n] = s[n];
    line[n] = 0;
    SetFont(font);
    return NEW_TEXT(x, y, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, alpha, scale, scale, 1, line, centre);
}

#define FLAT_MAX G64_TITLE_ROWS
static struct Text *flat[FLAT_MAX];
static s32 flatCount;

/* A gray bar's letters are drawn in one flat gray: a tint times the large font's yellow and red letters can't make
   gray. ShowText asks for each text (sprite.c, g64SpriteFlat). */
s32 G64TitleTextFlat(struct Text *t) {
    s32 i;
    for (i = 0; page.on && i < flatCount; i++)
        if (flat[i] == t)
            return 1;
    return 0;
}

/* A bar's text in the large font with a black outline: the text, then the black text one point to each side. The
   game draws a text added later in a frame below the ones added before it (AddText). */
static void outlined(s32 x, s32 y, u32 rgb, s32 alpha, f32 scale, const char *s, s32 gray) {
    struct Text *t = text(x, y, rgb, alpha, scale, 0, s, 0);
    if (gray && flatCount < FLAT_MAX)
        flat[flatCount++] = t;
    text(x - 1, y, 0x000000, alpha, scale, 0, s, 0);
    text(x + 1, y, 0x000000, alpha, scale, 0, s, 0);
    text(x, y - 1, 0x000000, alpha, scale, 0, s, 0);
    text(x, y + 1, 0x000000, alpha, scale, 0, s, 0);
}

/* The width of a text of either font at a scale (drawn_width). */
static f32 width_of(char *s, s32 font, f32 scale) {
    SetFont(font);
    return GetStringPixelLength(s, 1.0f, 1.0f) * scale;
}

/* Where the panels stand: each one's top and bottom, stacked up from PANEL_BOTTOM. A panel has a heading, its large
   text and its rows. */
#define PANEL_GAP 6
#define PANEL_HEAD 15
#define PANEL_BIG 20
#define PANEL_ROW 14
static void panel_places(s32 top[TITLE_PANELS], s32 bottom[TITLE_PANELS]) {
    s32 i, y = PANEL_BOTTOM;
    for (i = page.panelCount - 1; i >= 0; i--) {
        s32 h = PANEL_HEAD + (page.panels[i].big[0] ? PANEL_BIG : 0) + page.panels[i].count * PANEL_ROW + 4;
        bottom[i] = y;
        top[i] = y - h;
        y = top[i] - PANEL_GAP;
    }
}

/* The tag at the top right: its left end and its width. */
#define TAG_RIGHT 308
#define TAG_TOP 8
#define TAG_H 11
static s32 tag_width(void) {
    return (s32)width_of(page.tag, 1, 0.42f) + 12;
}

/* Gfx for a rectangle filled with the primitive color, from (x0, y0) to (x1, y1), in quarter points. */
static void fill_quarters(s32 x0, s32 y0, s32 x1, s32 y1) {
    if (x1 <= x0 || y1 <= y0)
        return;
    /* The renderer draws a 1-cycle rectangle to one point past its lower right corner (gfx_dl.c). */
    x1 -= 4;
    y1 -= 4;
    GBI_PUT(glistp++, GBI_OP(G_FILLRECT) | _SHIFTL(x1, 12, 12) | _SHIFTL(y1, 0, 12), _SHIFTL(x0, 12, 12) | _SHIFTL(y0, 0, 12));
}

/* A rectangle with round corners of radius r, in points: strips of a quarter point at the corners. */
static void round_rect(f32 x0, f32 y0, f32 x1, f32 y1, f32 r) {
    s32 q, rows = (s32)(r * 4.0f);
    for (q = 0; q < rows; q++) {
        f32 dy = r - (q + 0.5f) / 4.0f;
        f32 in = r - sqrtf(r * r - dy * dy);
        s32 a = (s32)((x0 + in) * 4.0f), b = (s32)((x1 - in) * 4.0f);
        fill_quarters(a, (s32)(y0 * 4.0f) + q, b, (s32)(y0 * 4.0f) + q + 1);
        fill_quarters(a, (s32)(y1 * 4.0f) - q - 1, b, (s32)(y1 * 4.0f) - q);
    }
    fill_quarters((s32)(x0 * 4.0f), (s32)(y0 * 4.0f) + rows, (s32)(x1 * 4.0f), (s32)(y1 * 4.0f) - rows);
}

static void prim(u32 rgb, s32 alpha) {
    gDPPipeSync(glistp++);
    gDPSetPrimColor(glistp++, 0, 0, (rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, alpha);
}

/* The panels' and the tag's dark glass, drawn after the bars and before the text (object.c). */
void G64TitlePanelsDraw(void) {
    s32 top[TITLE_PANELS], bottom[TITLE_PANELS], i, k;
    if (!page.on || !page.menu || !barsMade)
        return;
    gDPPipeSync(glistp++);
    gDPSetCycleType(glistp++, G_CYC_1CYCLE);
    gDPSetRenderMode(glistp++, G_RM_XLU_SURF, G_RM_XLU_SURF2);
    gDPSetCombineMode(glistp++, G_CC_PRIMITIVE, G_CC_PRIMITIVE);
    panel_places(top, bottom);
    for (i = 0; i < page.panelCount; i++) {
        TitlePanel *p = &page.panels[i];
        s32 y = top[i] + PANEL_HEAD + (p->big[0] ? PANEL_BIG : 0);
        /* A thin light edge, then the dark glass inside it. */
        prim(0xFFFFFF, 40);
        round_rect(PANEL_X0, top[i], PANEL_X1, bottom[i], 5.0f);
        prim(0x080C20, 190);
        round_rect(PANEL_X0 + 0.5f, top[i] + 0.5f, PANEL_X1 - 0.5f, bottom[i] - 0.5f, 4.6f);
        for (k = 0; k < p->count; k++, y += PANEL_ROW) {
            PanelRow *r = &p->rows[k];
            prim(0xFFFFFF, 22);
            round_rect(PANEL_X0 + 5, y, PANEL_X1 - 5, y + PANEL_ROW - 2, 2.5f);
            if (r->tag[0]) {
                f32 w = width_of(r->tag, 1, 0.38f) + 8.0f;
                prim(0x3A3010, 200);
                round_rect(PANEL_X1 - 8 - w, y + 2, PANEL_X1 - 8, y + PANEL_ROW - 4, 3.5f);
            }
            if (r->mark & G64_TITLE_COLOR_SET) {
                prim(r->mark & 0xFFFFFF, 255);
                round_rect(PANEL_X0 + 9, y + 3.5f, PANEL_X0 + 14, y + PANEL_ROW - 5.5f, 2.5f);
            }
        }
    }
    if (page.tag[0]) {
        s32 w = tag_width();
        prim(0x080C20, 170);
        round_rect(TAG_RIGHT - w, TAG_TOP, TAG_RIGHT, TAG_TOP + TAG_H, 5.5f);
    }
    gDPPipeSync(glistp++);
}

/* The panels' and the tag's text, for the game to draw over the glass. */
static void panels_text(void) {
    s32 top[TITLE_PANELS], bottom[TITLE_PANELS], i, k;
    panel_places(top, bottom);
    for (i = 0; i < page.panelCount; i++) {
        TitlePanel *p = &page.panels[i];
        s32 y = top[i] + PANEL_HEAD;
        text(PANEL_X0 + 7, top[i] + 4, 0xFFFFFF, 255, 0.4f, 0, p->heading, 0);
        if (p->big[0]) {
            text(PANEL_X0 + 7, y + 1, 0xFFFFFF, 255, 0.75f, 0, p->big, 0);
            y += PANEL_BIG;
        }
        for (k = 0; k < p->count; k++, y += PANEL_ROW) {
            PanelRow *r = &p->rows[k];
            s32 x = PANEL_X0 + ((r->mark & G64_TITLE_COLOR_SET) ? 18 : 10);
            text(x, y + 3, 0xFFFFFF, 255, 0.42f, 1, r->text, 0);
            if (r->tag[0]) {
                f32 w = width_of(r->tag, 1, 0.38f);
                text(PANEL_X1 - 12 - (s32)w, y + 3, 0xFFD21F, 255, 0.38f, 1, r->tag, 0);
            }
        }
    }
    if (page.tag[0]) {
        text(TAG_RIGHT - tag_width() + 6, TAG_TOP + 2, 0xFFFFFF, 255, 0.42f, 1, page.tag, 0);
    }
}

u32 G64TitleTint(Actor *a);
s32 G64TitleMenu(void);

/* The title screen's frame while the start screen is on. MainTitleWait calls this instead of its own menu. */
s32 G64TitleMenu(void) {
    s32 i;
    f32 top, step, size, textSize, spinDecay;
    s32 mid = page.menu ? MENU_MID : MID;
    f32 barScale = page.menu ? MENU_BAR_SCALE : BAR_SCALE;
    f32 pulse = sinf(animFloat * 0.65) * 90.0f + 128.0f + 38.0f;

    ready = 1;
    cameFromTitle = FALSE;
    /* No attract demo while the player reads the menu. */
    demoTimer = 600;
    for (i = 0; i < 6; i++) {
        if (gloverOL[i].x < 44.0f) {
            gloverOL[i].x += 2.0f * deltaTime;
        }
    }
    if (numForegroundObjects < 5) {
        return FALSE;
    }
    if (!barsMade && numForegroundObjects == 5) {
        for (i = 0; i < 3; i++) {
            initFGObject("newwave.ndo", -15.0f, 0.0f, 400.0f, 0.0f, 0.0f, 3.14f, 1.0f, 1.0f, 1.0f, 255);
            InitActorStructures(foregroundObjects[numForegroundObjects - 1], 4);
            AnimateActor(foregroundObjects[numForegroundObjects - 1], 0, 1, 1, 0.9f + i * 0.1f);
        }
        /* The player's glove and ball: the game's own models, from its generic banks, which the title screen doesn't
           load. The textures come first: the objects find theirs when they load. */
        LoadTextureBank(GENERIC_TEX_BANK);
        LoadObjectBank(1);
        initFGObject("goodglov.ndo", 5000.0f, 0.0f, 400.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 255);
        InitActorStructures(foregroundObjects[PLAYER_GLOVE], 4);
        AnimateActor(foregroundObjects[PLAYER_GLOVE], HANDANIM_STAND, 1, 0, 0.0f);
        initFGObject("gball.ndo", 5000.0f, 0.0f, 400.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f, 255);
        textGfx[0] = (Gfx *)JallocAlloc(TEXT_GFX * sizeof(Gfx), 0, "G64Text0");
        textGfx[1] = (Gfx *)JallocAlloc(TEXT_GFX * sizeof(Gfx), 0, "G64Text1");
        barsMade = 1;
    }
    if (!barsMade) {
        return FALSE;
    }
    if (page.selected != lastSelected || page.count != lastCount) {
        if (page.selected >= 0 && page.selected < G64_TITLE_ROWS) {
            jog[page.selected] = 6.28f;
        }
        lastSelected = page.selected;
        lastCount = page.count;
    }
    /* The title's Glover logo gives way to the program's name, in the game's large letters. */
    foregroundObjects[4]->alpha = 0;
    if (page.menu) {
        /* The menu's layout: the game's name at the top left, small above the page's name, or large alone on the
           first page. The bars below it, the panels at the right. */
        if (page.heading[0]) {
            text(14, 8, 0xFFFFFF, 255, 0.4f, 0, "GLOVER", 0);
            text(14, 18, 0xFFFFFF, 255, 0.8f, 0, page.heading, 0);
        } else {
            text(14, 12, 0xFFFFFF, 255, 1.0f, 0, "GLOVER", 0);
        }
        panels_text();
        top = MENU_TOP;
        step = MENU_STEP;
        size = MENU_SIZE;
        textSize = MENU_TEXT;
    } else {
        for (i = 0; logoName[i] != 0; i++) {
            char letter[2] = {logoName[i], 0};
            text(40, 34 + i * 22, 0xFFFFFF, 255, 1.3f, 0, letter, 1);
        }
        row_layout(page.count, &top, &step, &size, &textSize);
        if (page.heading[0]) {
            text(MID, 24, 0xFFFFFF, 255, 0.8f, 0, page.heading, 1);
        }
    }
    flatCount = 0;
    for (i = 0; i < TITLE_BARS; i++) {
        Actor *b = bar(i);
        if (i >= page.count || i >= G64_TITLE_ROWS) {
            b->pos.y = -1000.0f; /* below the picture */
            /* The start screen's own bars past the window aren't drawn at all. */
            if (i >= G64_TITLE_ROWS)
                b->alpha = 0;
            continue;
        }
        {
            f32 y = top + i * step;
            s32 sel = i == page.selected;
            s32 off = page.rows[i].flags & G64_TITLE_OFF;
            char line[80];
            f32 scale = (sel ? 0.9f : 0.75f) * (textSize < 0.85f ? textSize / 0.85f : 1.0f);
            /* The chosen row's text pulses, and stays bright enough to read. */
            s32 alpha = off ? 110 : sel ? (pulse < 150.0f ? 150 : (s32)pulse) : 255;
            b->pos.x = BAR_X + (MID - mid - (page.menu ? MENU_BAR_SHIFT : 0.0f)) * BAR_STEP;
            /* A larger y is higher in the picture. The bar's middle stands 11 points above the text's place. */
            b->pos.y = (121.0f - y) / 0.77f;
            b->pos.z = 400.0f;
            b->scale.x = barScale;
            /* A newly chosen bar swells and settles. The title's bars spin instead, but these bars turn around a
               point far from their middle. */
            b->scale.y = size * (sel ? 1.0f : 0.9f) * (1.0f + jog[i] * 0.04f);
            b->scale.z = 1.0f;
            b->alpha = 255;
            b->rot.x = 0.0f;
            b->rot.y = sinf(animFloat * (0.1f + i * 0.03f)) * 0.1 + 3.14;
            b->rot.z = sinf(animFloat * 0.15) * 0.1;
            if (page.rows[i].value[0]) {
                s32 n = 0;
                const char *s;
                for (s = page.rows[i].label; *s && n < 70; s++)
                    line[n++] = *s;
                if (page.rows[i].label[0] && n < 70)
                    line[n++] = ' ';
                for (s = page.rows[i].value; *s && n < 78; s++)
                    line[n++] = *s;
                line[n] = 0;
            } else {
                copy_text(line, sizeof line, page.rows[i].label);
            }
            /* The chosen row of typed text shows a blinking mark at its end. A space holds its place while it's
               off: the row keeps its size. */
            if (sel && (page.rows[i].flags & G64_TITLE_TEXT)) {
                s32 n = strlen(line);
                if (n < 62) {
                    line[n] = (frameCount2 & 8) ? '-' : ' ';
                    line[n + 1] = 0;
                }
            }
            /* The text fits inside the tile: a long row gets smaller letters. */
            {
                f32 room = TILE_WIDTH * barScale - 2.0f * TILE_MARGIN;
                f32 width;
                s32 valueOnly = 0;
                if (sel && (page.rows[i].flags & G64_TITLE_ARROWS))
                    room -= 2.0f * ARROW_ROOM;
                /* A row whose long value shows alone: the label goes when the letters would get smaller than 85 in
                   100 of their size. */
                if ((page.rows[i].flags & G64_TITLE_VALUE) && page.rows[i].value[0] && page.rows[i].label[0] &&
                    drawn_width(line, scale) * 0.85f > room) {
                    copy_text(line, sizeof line, page.rows[i].value);
                    valueOnly = 1;
                }
                /* A row that cuts its value: whole words go from the end until the rest and "..." fit. */
                if ((page.rows[i].flags & G64_TITLE_CUT) && drawn_width(line, scale) > room) {
                    s32 n = (s32)strlen(line), head = (s32)strlen(page.rows[i].label) + 1;
                    while (n > head) {
                        s32 k = n - 1;
                        while (k > head && line[k] != ' ')
                            k--;
                        n = k > head ? k : n - 1;
                        line[n] = 0;
                        if (n + 3 < 78) {
                            line[n] = line[n + 1] = line[n + 2] = '.';
                            line[n + 3] = 0;
                        }
                        if (drawn_width(line, scale) <= room)
                            break;
                        line[n] = 0;
                    }
                }
                if (drawn_width(line, scale) > room)
                    scale = scale * room / drawn_width(line, scale);
                width = drawn_width(line, scale);
                /* The game centers a text by a width that is wrong for a scale below 1 (drawn_width), so the row is
                   placed by its left end. The game moves a centered text up by 12 points at its scale. A row's label
                   has a black outline and its value has none: the two are drawn apart. */
                {
                    s32 x0 = mid - (s32)(width / 2.0f), k = (s32)strlen(page.rows[i].label) + 1;
                    if (valueOnly && !off) {
                        text(x0, (s32)(y - scale * 12.0f), 0xFFFFFF, alpha, scale, 0, line, 0);
                    } else if (page.rows[i].value[0] && page.rows[i].label[0] && !off && k < (s32)strlen(line)) {
                        char head[80];
                        memcpy(head, line, k);
                        head[k] = 0;
                        text(x0 + (s32)drawn_width(head, scale), (s32)(y - scale * 12.0f),
                             (page.rows[i].flags & G64_TITLE_HERE) ? HERE_TINT : 0xFFFFFF, alpha, scale, 0, line + k, 0);
                        outlined(x0, (s32)(y - scale * 12.0f), 0xFFFFFF, alpha, scale, head, 0);
                    } else {
                        outlined(x0, (s32)(y - scale * 12.0f), off ? 0x9A9A9A : 0xFFFFFF, off ? 230 : alpha, scale, line, off);
                    }
                }
                /* The bar's place, for the mouse. In the picture its middle is 2 points above the text's place. */
                hits.x0[i] = mid - TILE_WIDTH * barScale / 2.0f;
                hits.x1[i] = mid + TILE_WIDTH * barScale / 2.0f;
                hits.y0[i] = y - 2.0f - step / 2.0f;
                hits.y1[i] = y - 2.0f + step / 2.0f;
                hits.textL[i] = mid - (s32)(width / 2.0f);
                hits.textR[i] = hits.textL[i] + width;
                /* A value that left and right change has a minus and a plus at its ends (the large font has no
                   plus). */
                if (sel && (page.rows[i].flags & G64_TITLE_ARROWS)) {
                    s32 half = (s32)(width / 2.0f);
                    text(mid - half - (s32)ARROW_ROOM / 2 - 2, (s32)y + 2, 0xFFFF60, 255, 0.8f, 1, "-", 1);
                    text(mid + half + (s32)ARROW_ROOM / 2 + 2, (s32)y + 2, 0xFFFF60, 255, 0.8f, 1, "+", 1);
                }
                if (sel) {
                    aimBallX = mid - (s32)(width / 2.0f) - (page.rows[i].flags & G64_TITLE_ARROWS ? 34 : 22);
                    /* In the menu's layout the bars start at the picture's left edge: the pointer stands at the
                       chosen bar's right end. */
                    if (page.menu) {
                        aimBallX = MENU_POINTER_X;
                        aimBallY = (s32)y - 4;
                    }
                    aimBallY = (s32)y - 10;
                }
            }
        }
    }
    hits.count = page.count;
    /* The pointer glides to the chosen row, as in the game's menus. While the mouse is in use it stands at the
       mouse: the glove's fingertip is the mouse's place. */
    if (pointerOn) {
        aimBallX = (s32)(pointerX - POINTER_TIP_X);
        aimBallY = (s32)(pointerY - POINTER_TIP_Y);
        ballPicOL.x = pointerX - POINTER_TIP_X;
        ballPicOL.y = pointerY - POINTER_TIP_Y;
    }
    ballPicOL.x -= (ballPicOL.x - aimBallX) / DeltaDiv(3.0f);
    ballPicOL.y -= (ballPicOL.y - aimBallY) / DeltaDiv(3.0f);
    spinDecay = DeltaPowD(0.9);
    for (i = 0; i < G64_TITLE_ROWS; i++) {
        jog[i] *= spinDecay;
    }
    /* The notes stand below the rows, across the picture: the game draws no text right of x 288. */
    {
        f32 y = page.count > 0 ? top + page.count * step - step / 2.0f + 8.0f : 60.0f;
        /* In the menu's layout the notes start just below the last bar. */
        if (page.menu && page.count > 0)
            y = top + (page.count - 1) * step + MENU_NOTE_GAP;
        f32 gap = 9.0f;
        if (page.big[0] && !page.menu) {
            text(MID, (s32)y + 12, 0xFFFF60, 255, 1.3f, 0, page.big, 1);
            y += 30.0f;
        }
        /* The lines close up when they don't fit below the rows (the small font at this size is 7 points high).
           Only when they still don't fit do they move up. */
        if (page.noteCount > 0 && page.noteCount * gap > 226.0f - y) {
            gap = (226.0f - y) / page.noteCount;
            if (gap < 7.0f) {
                gap = 7.0f;
            }
        }
        if (y > 226.0f - page.noteCount * gap) {
            y = 226.0f - page.noteCount * gap;
        }
        for (i = 0; i < page.noteCount; i++) {
            text(page.menu ? mid : 160, (s32)(y + i * gap), page.noteColor[i], 255, 0.45f, 1, page.notes[i], 1);
        }
    }
    /* The player's glove and ball turn slowly at the right, in the player's colors: the glove's middle at y 80 and the
       ball's at y 130. */
    {
        Actor *g = foregroundObjects[PLAYER_GLOVE];
        Actor *b = foregroundObjects[PLAYER_BALL];
        gloveTurn = turnFixed ? turnAt : gloveTurn + 0.02f * deltaTime;
        /* The next move, or standing again, starts at the end of the current one's cycle (the queue). The time
           counts from when the queue is empty: the move before has started. */
        if (g->anim != NULL && g->anim->queue[0] != -1) {
            showTime = 0;
        } else if (!turnFixed && deltaTick && ++showTime >= SHOW_TIME && g->anim != NULL) {
            showTime = 0;
            g->anim->loop = 0;
            if (!showing) {
                const ShowMove *m = &showMoves[showMove];
                showMove = (showMove + 1) % SHOW_MOVES;
                AnimateActor(g, m->anim, m->loop, 1, 0.0f);
                if (!m->loop) {
                    AnimateActor(g, HANDANIM_STAND, 1, 1, 0.0f);
                } else {
                    showing = 1;
                }
            } else {
                AnimateActor(g, HANDANIM_STAND, 1, 1, 0.0f);
                showing = 0;
            }
        }
        g->pos.x = -165.0f;
        g->pos.y = 51.0f;
        g->pos.z = 400.0f;
        g->scale.x = g->scale.y = g->scale.z = 0.15f;
        g->rot.x = 0.0f;
        g->rot.y = gloveTurn;
        g->rot.z = 0.0f;
        g->alpha = 255;
        b->pos.x = -165.0f;
        b->pos.y = -14.0f;
        b->pos.z = 400.0f;
        b->scale.x = b->scale.y = b->scale.z = 0.1f;
        b->rot.y = gloveTurn;
        b->alpha = 255;
        /* In the menu's layout the glove and the ball stand above the player's panel, on the pages that show it
           (G64TitleGlove). */
        if (page.menu) {
            g->pos.x = b->pos.x = page.showGlove ? MENU_GLOVE_X : 5000.0f;
            g->pos.y = MENU_GLOVE_Y;
            b->pos.y = MENU_GLOVE_Y - 65.0f;
        }
    }
    TitleScreenCameraSpin2();
    for (i = 0; i < numForegroundObjects; i++) {
        GetQuaternionFromXYZRot(&foregroundObjects[i]->rotQuat, &foregroundObjects[i]->rot);
    }
    return FALSE;
}

int G64TitleHit(float x, float y, int *part) {
    s32 i;
    *part = 0;
    if (!page.on || !barsMade)
        return -1;
    for (i = 0; i < hits.count && i < page.count; i++) {
        if (x < hits.x0[i] || x >= hits.x1[i] || y < hits.y0[i] || y >= hits.y1[i])
            continue;
        if (page.rows[i].flags & G64_TITLE_ARROWS) {
            if (x < hits.textL[i])
                *part = -1;
            else if (x >= hits.textR[i])
                *part = 1;
        }
        return i;
    }
    return -1;
}

void G64TitlePointer(int on, float x, float y) {
    pointerOn = on != 0;
    pointerX = x < 0.0f ? 0.0f : x > 320.0f ? 320.0f : x;
    pointerY = y < 0.0f ? 0.0f : y > 240.0f ? 240.0f : y;
}

PORT_C_END
