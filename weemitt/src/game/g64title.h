/* g64coopdx: the start screen of the online program, drawn by the game's title screen (g64title.c). */
#ifndef G64TITLE_H
#define G64TITLE_H

#ifdef __cplusplus
extern "C" {
#endif

/* The most rows the start screen draws at once. A page with more rows shows a window of them, which the launcher
   moves (g64launcher.cpp). */
#define G64_TITLE_ROWS 5
/* A row's flags: grayed out, a value that left and right change, and a value that the player types (the chosen
   one shows a blinking mark). */
#define G64_TITLE_OFF 1
#define G64_TITLE_ARROWS 2
#define G64_TITLE_TEXT 4
/* A value that doesn't fit is cut at a word, with "..." after it, and the row keeps its letters' size. */
#define G64_TITLE_CUT 8
/* A value in the Forge's orange: a level pack that stays on this machine. */
#define G64_TITLE_HERE 16
/* A long value shows alone, without the row's label, when both together would get small letters. */
#define G64_TITLE_VALUE 32
/* A color that the player chose: this bit plus 0xRRGGBB (the session's G64_COLOR_SET). */
#define G64_TITLE_COLOR_SET 0x1000000u

/* Turns the start screen on or off. While it's on, the title screen shows the page and ignores the controller. */
void G64TitleOn(int on);
/* 1 once the title screen shows the start screen's page. */
int G64TitleReady(void);
/* Starts a new page with a heading (empty for none). The rows, notes and big text that follow belong to it. */
void G64TitlePage(const char *heading);
void G64TitleRow(const char *label, const char *value, int flags);
void G64TitleSelect(int row);
/* A line of small text below the rows, in the color 0xRRGGBB. */
void G64TitleNote(const char *text, unsigned rgb);
/* Large text below the rows, such as a room code. */
void G64TitleBig(const char *text);
/* The menu's layout (1): the page's name at the top left, the bars below it at the left, panels at the right and a
   tag at the top right, over a level that the program draws first. 0 is the first start screen's layout. */
void G64TitleLayout(int menu);
/* A panel at the right, with a heading. The large text and the rows that follow belong to it. A row has a text, a tag
   at its right ("" for none) and a mark: 0, or G64_TITLE_COLOR_SET plus 0xRRGGBB for a colored mark at its left.
   G64TitlePage takes the panels away. */
void G64TitlePanel(const char *heading);
void G64TitlePanelBig(const char *text);
void G64TitlePanelRow(const char *text, const char *tag, unsigned mark);
/* The menu's layout shows the glove and the ball at the right (1), or not (0). G64TitlePage hides them. */
void G64TitleGlove(int on);
/* The small tag at the top right: the name of the level behind the page. */
void G64TitleTag(const char *text);
/* The mouse. G64TitleHit gives the row whose bar is at (x, y) in the 320x240 picture, as the frame drawn last showed
   it, or -1. On a row whose value left and right change, *part is -1 left of the text (the minus), 1 right of it (the
   plus), and 0 on the text. G64TitlePointer makes the pointer (the glove beside the chosen bar) stand at (x, y), or
   (on 0) glide back to the chosen bar. */
int G64TitleHit(float x, float y, int *part);
void G64TitlePointer(int on, float x, float y);
/* A test: on, the glove and the ball stand still, turned by angle (radians); 0 at the start. */
void G64TitleTurn(int on, float angle);
/* The player's glove and ball colors (0, or G64_TITLE_COLOR_SET plus 0xRRGGBB), each with the number of the model
   the player chose for it (g64models.h). */
void G64TitleColors(unsigned glove, unsigned ball);
/* 1 when both of the game's fonts draw the character (a lowercase letter counts as its capital). The start screen
   takes only these in a name or a title: other players see them in the large and the small font. */
int G64TitleDrawable(char c);

#ifdef __cplusplus
}
#endif

#endif
