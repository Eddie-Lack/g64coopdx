/* g64coopdx: the free camera's hold on a player's view (src/client/freecam.h). The game's camera keeps running as it
   is: the logic reads it, and every machine has the same. Only the picture of a player's view comes from another
   place. The client calls these after G64SwapPlayer and before it draws the view, and loads the game's state again
   after the view. What G64SetViewCamera writes therefore never reaches the game. */
PORT_C_BEGIN
#include "common.h"
#include "actor.h"
#include "camera.h"
#include "collect.h"
#include "maths.h"
#include "enums.h"
#include "game.h"
#include "g64players.h"
#include "overlay.h"
#include "text.h"

extern s32 controlMethod;
extern u8 pauseMode;

/* The game's camera of the view about to be drawn: its place and the point it looks at. Returns 1 when a free camera
   may stand in for it: in a level that is played, with the game's pause menu closed, while the player steers the
   glove or the ball and the game's camera follows them. In the look-around mode (C-up), in the menus, in the game's
   scenes (cameraInfo.mode other than 1) and while a level holds the camera on something (overrideTimer) the game's
   camera stays. */
s32 G64ViewCamera(f32 pos[3], f32 target[3]) {
    pos[0] = camera.pos.x;
    pos[1] = camera.pos.y;
    pos[2] = camera.pos.z;
    target[0] = cameraInfo.actor.pos.x;
    target[1] = cameraInfo.actor.pos.y;
    target[2] = cameraInfo.actor.pos.z;
    return G64MouseInPlay() && (controlMethod == CONTROL_HAND || controlMethod == CONTROL_BALL) &&
           cameraInfo.mode == 1 && cameraInfo.overrideTimer == 0 && !gameInfo.cameoActive;
}

/* The view's camera stands at pos and looks at the game camera's point. GraphicsStep makes the view from the two, and
   the camera's angles from them (CalcCameraRot). For the view only. */
void G64SetViewCamera(const f32 pos[3]) {
    camera.pos.x = pos[0];
    camera.pos.y = pos[1];
    camera.pos.z = pos[2];
}

/* The Forge's edit camera (src/client/editcam.h): the view's camera stands at pos and looks at target. Garibs keep
   the distance from the camera that their logic measured (collect.c): it is measured again from here, for the draw.
   For the view only. */
void G64SetViewCameraAt(const f32 pos[3], const f32 target[3]) {
    GaribGroup *group;
    Garib *garib;
    camera.pos.x = pos[0];
    camera.pos.y = pos[1];
    camera.pos.z = pos[2];
    camera.prevPos = camera.pos;
    cameraInfo.actor.pos.x = target[0];
    cameraInfo.actor.pos.y = target[1];
    cameraInfo.actor.pos.z = target[2];
    cameraInfo.actor.prevPos = cameraInfo.actor.pos;
    for (group = garibGroupList.head.prev; group != &garibGroupList.head && group != NULL; group = group->prev)
        for (garib = group->garibs.head.prev; garib != &group->garibs.head && garib != NULL; garib = garib->prev)
            if (garib->active)
                garib->distSq = DistanceBetweenPointsSquared(&garib->sprite.pos, &camera.pos);
}

/* Set in the Forge's edit view alone. It lies with the game's variables in a savestate: the state that is loaded
   again after the draw has it at 0. */
static s32 forgeViewNoHud;

/* The Forge's edit view: the fog begins near the far end of the view, as on the front end's screens (frontend.c). It
   is called on a view's copy of the state, which is loaded again after the draw. */
void G64ForgeViewFog(void) {
    if (fog.min < 990)
        fog.min = 990;
    fog.max = 1000;
    /* The game's counts: their pictures are drawn by PrintStats (overlay.c), their numbers are texts. */
    forgeViewNoHud = 1;
    {
        s32 i;
        for (i = 0; i < MAX_STATS; i++)
            if (stats[i].text)
                stats[i].text->a = 0;
    }
}

/* The start screen's live background (platform.c): a level seen from a scripted camera, with no glove, no ball and
   no counts. The glove and the ball move far away. It is called on a copy of the state, which is loaded again after
   the draw. */
void G64MenuBackdropView(void) {
    s32 i;
    forgeViewNoHud = 1;
    for (i = 0; i < MAX_STATS; i++)
        if (stats[i].text)
            stats[i].text->a = 0;
    hand.pos.x += 1000000.0f;
    hand.prevPos.x += 1000000.0f;
    ball.pos.x += 1000000.0f;
    ball.prevPos.x += 1000000.0f;
}

/* 1 in the Forge's edit view: the game's own counts (health, lives, garibs) aren't drawn (overlay.c). */
s32 G64ForgeViewNoHud(void) {
    return forgeViewNoHud;
}

PORT_C_END
