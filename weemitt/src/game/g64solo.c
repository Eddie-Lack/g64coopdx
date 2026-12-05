/* g64coopdx: playing alone from the start screen (g64models.h). The game starts at the file select, with no title
   menu before it. The save's second file is CHOSIS, a complete game: every level done, every garib, every crystal in
   the cave. It's the only file whose name has more than 3 letters. The save keeps 3 letters of a name: the file holds
   CHO, and the file select draws the whole name (G64SlotName).

   Solo keeps its save in a file of its own, eeprom-solo.bin in the program's folder (platform.c, load_solo_save).
   The game writes it as it writes its EEPROM. The second file becomes CHOSIS again at each start, whatever the file
   holds; the other five files keep their games. Online, the save stays in memory.

   Solo has no title menu after the start either. When the game would show it again (B on the file select, or a quit
   from the game's pause menu), solo goes back to the start screen (G64SoloBack). */
PORT_C_BEGIN
#include "common.h"
#include "libc.h"
#include "save.h"
#include "enums.h"
#include "game.h"
#include "g64players.h"
#include "g64models.h"

extern SaveSlot blankSlot;
extern s32 curSoundFXVol;
extern s32 curSoundMUSVol;
extern s16 currentSaveSlot;
extern s16 musVol;
extern s16 sfxVol;
void MusSetMasterVolume(s32 flags, s32 volume);

static s32 soloSave;
static s32 soloSkip;
static s32 soloArrived;
/* The title menu came back after the start (G64SoloBack). */
static s32 soloBack;
/* The file that Singleplayer's CONTINUE goes on with, or -1 (G64SoloContinue). */
static s32 soloContinue = -1;
/* CONTINUE's presses: 0 before the first, 1 between them, with the ticks since the first. */
static s32 continueStep, continueTicks;
/* Singleplayer's NEW GAME: the file select's NEW GAME is still to be pressed (G64SoloNewGame). */
static s32 soloNew;

#define CHOSIS_SLOT 1
/* Five bits a world for the six worlds: three levels, the boss and the bonus level. */
#define ALL_LEVELS 0x3FFFFFFF

void G64SoloStart(void) {
    soloSave = 1;
    soloSkip = 1;
    soloArrived = 0;
    soloBack = 0;
    soloContinue = -1;
    continueStep = 0;
    soloNew = 0;
}

/* Singleplayer's NEW GAME: as soon as the file select takes input, it presses the file select's NEW GAME for the
   player (G64SoloNewGameNow). The game then puts the glove on the first empty file. The player picks the file and
   types the name. */
void G64SoloNewGame(void) {
    soloNew = 1;
}

/* SlotSelRun, in a tick of its own step, before it reads the player's press: 1 once, when NEW GAME is pressed now. */
s32 G64SoloNewGameNow(void) {
    extern s32 inputOK;
    extern s32 fadeDone;
    if (!soloNew || !soloSave || !inputOK || !fadeDone) {
        return 0;
    }
    soloNew = 0;
    return 1;
}

/* Singleplayer's CONTINUE: solo goes on with file slot at once. The file select comes up, and as soon as it takes
   input it picks the file as the player would with its first row and A (G64SoloContinueNow). */
void G64SoloContinue(s32 slot) {
    soloContinue = slot >= 0 && slot < 6 ? slot : -1;
    continueStep = 0;
}

/* SlotSelRun, in a tick of its own step, before it reads the player's press: what CONTINUE presses now. First A on
   the file select's first row (spot is the chosen row, 1 for CONTINUE): G64_SOLO_PRESS. The game then chooses among
   the files. A few frames later the file and A: its number. An empty file is not picked: the file select then stays
   for the player. -1 for nothing. */
#define CONTINUE_WAIT 10

s32 G64SoloContinueNow(s32 spot) {
    s32 slot = soloContinue;
    extern s32 inputOK;
    extern s32 fadeDone;
    if (slot < 0 || !soloSave || !inputOK || !fadeDone) {
        return -1;
    }
    if (saveSlot[slot].name[0] == 13) {
        soloContinue = -1;
        return -1;
    }
    if (continueStep == 0) {
        if (spot != 1) {
            soloContinue = -1;
            return -1;
        }
        continueStep = 1;
        continueTicks = 0;
        return G64_SOLO_PRESS;
    }
    if (spot != 0 || ++continueTicks < CONTINUE_WAIT) {
        return -1;
    }
    continueStep = 0;
    soloContinue = -1;
    return slot;
}

/* The file that solo plays now, 0 to 5, or -1 outside a game (the file select, the title, the demo). The program
   keeps it as the file that CONTINUE goes on with. */
s32 G64SoloSlot(void) {
    s32 GameBeingPlayed(void);
    if (!soloSave || currentSaveSlot < 0 || currentSaveSlot > 5 || !GameBeingPlayed()) {
        return -1;
    }
    return currentSaveSlot;
}

/* The game's cartridge id: the first 4 bytes of a save file that the game takes as its own (EepromValid). */
void G64SoloCartId(char out[4]) {
    extern PTR32(char) cartID;
    s32 i;
    for (i = 0; i < 4; i++) {
        out[i] = cartID[i];
    }
}

void G64SoloModels(unsigned glove, unsigned ball) {
    g64PlayerColor[0][0] = glove & G64_MODEL_MASK;
    g64PlayerColor[0][1] = ball & G64_MODEL_MASK;
}

/* RunGameInit, after the game has read the save: the second file becomes CHOSIS. The game writes it to disk with
   the other files at its next save. */
void G64SoloFillSave(void) {
    SaveSlot *s = &saveSlot[CHOSIS_SLOT];
    s32 i;
    if (!soloSave) {
        return;
    }
    memcpy(s, &blankSlot, sizeof(SaveSlot));
    s->name[0] = 'C';
    s->name[1] = 'H';
    s->name[2] = 'O';
    /* The byte after the name ends it where the file select draws it. */
    s->unk03 = 0;
    s->levels = ALL_LEVELS;
    s->allGaribs = ALL_LEVELS;
    s->score = 250000;
    s->lives = 9;
    s->difficultyLevel = DIFFICULTY_MEDIUM;
    /* The cave has all seven crystals: one for the first visit, and one for each world. */
    s->hubTarget = 7;
    s->hubLevel = 7;
    s->visited = 0;
    for (i = 0; i < PRESENT; i++) {
        if (levelInfo[i].bit >= 0 && levelInfo[i].bit < 32) {
            s->visited |= 1 << levelInfo[i].bit;
        }
    }
    s->sfxVolume = curSoundFXVol;
    s->musicVolume = curSoundMUSVol;
}

/* The name the file select draws for a file. */
const char *G64SlotName(s32 slot) {
    const SaveSlot *s = &saveSlot[slot];
    if (soloSave && slot == CHOSIS_SLOT && s->name[0] == 'C' && s->name[1] == 'H' && s->name[2] == 'O' &&
        s->levels == ALL_LEVELS && s->allGaribs == ALL_LEVELS) {
        return "CHOSIS";
    }
    return (const char *)s->name;
}

/* DrawScreen, at the title menu's start: 1 once, when the game should go to the file select in its place. Each later
   start of the title menu in solo marks the way back to the start screen (G64SoloBack). */
s32 G64SoloSkipTitle(void) {
    if (!soloSkip) {
        if (soloSave && soloArrived) {
            soloBack = 1;
        }
        return 0;
    }
    soloSkip = 0;
    soloArrived = 1;
    /* The logos and the fly-through leave the game's master volumes at 0. The title menu raises them to the player's
       volumes (UpdatePause), and the file select keeps them. Solo skips the title menu: they go where it takes
       them. */
    musVol = (curSoundMUSVol * 0x7FFF) / 160;
    sfxVol = (curSoundFXVol * 0x7FFF) / 160;
    MusSetMasterVolume(2, musVol);
    MusSetMasterVolume(1, sfxVol);
    return 1;
}

/* 1 once the game has gone to the file select in place of the title menu. */
s32 G64SoloArrived(void) {
    return soloArrived;
}

/* 1 once the game has started its title menu again after solo's start: the player pressed B on the file select, or
   quit a game from the game's pause menu. The program then goes back to the start screen (platform.c). */
s32 G64SoloBack(void) {
    return soloBack;
}

PORT_C_END
