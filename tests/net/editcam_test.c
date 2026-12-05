/* Tests of the Forge's edit camera (src/client/editcam.c), without the game.
 *
 * Usage: editcam_test. Exits with 1 if a test fails. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../src/client/editcam.h"

static int failures;

static void check(int ok, const char *what) {
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok)
        failures++;
}

static int near(float a, float b) { return fabsf(a - b) < 0.01f; }
static int near3(const float a[3], float x, float y, float z) { return near(a[0], x) && near(a[1], y) && near(a[2], z); }

int main(void) {
    g64_editcam c;
    float eye[3] = {10, 20, 30}, look[3] = {10, 20, 130}, e[3], l[3], d[3], target[3] = {10, 20, 530};
    int i;
    memset(&c, 0, sizeof c);
    c.speed = 2;
    g64_editcam_start(&c, eye, look);
    g64_editcam_view(&c, e, l);
    check(near3(e, 10, 20, 30) && near3(l, 10, 20, 30 + G64_EC_AHEAD) && near(c.yaw, 0) && near(c.pitch, 0),
          "the fly camera starts at the eye and looks the same way");
    g64_editcam_fly(&c, 0, 1, 0);
    check(near3(c.eye, 10, 20, 30 + G64_EC_FLY), "ahead moves along the look, a step");
    g64_editcam_fly(&c, 1, 0, 0);
    g64_editcam_ground(&c, 1, 0, d);
    check(near3(c.eye, 10 + d[0] * G64_EC_FLY, 20, 30 + G64_EC_FLY) && near(fabsf(d[0]), 1) && near(d[2], 0),
          "right moves across the look, level");
    g64_editcam_fly(&c, 0, 0, -1);
    check(near(c.eye[1], 20 - G64_EC_FLY), "down lowers the eye");
    /* A look up doesn't lift a move ahead. */
    g64_editcam_turn(&c, 0, 1.0f);
    memcpy(e, c.eye, sizeof e);
    g64_editcam_fly(&c, 0, 1, 0);
    check(near(c.eye[1], e[1]) && near(c.eye[2], e[2] + G64_EC_FLY), "ahead stays level when the camera looks up");
    for (i = 0; i < 100; i++)
        g64_editcam_turn(&c, 0, 0.1f);
    check(near(c.pitch, G64_EC_PITCH), "the look stops short of straight up");
    for (i = 0; i < 100; i++)
        g64_editcam_turn(&c, 0, -0.1f);
    check(near(c.pitch, -G64_EC_PITCH), "and short of straight down");
    /* A turn to the right lowers the yaw, as in the game, and the move to the right follows it. */
    g64_editcam_start(&c, eye, look);
    g64_editcam_turn(&c, -1.5707963f, 0);
    g64_editcam_ground(&c, 0, 1, d);
    g64_editcam_start(&c, eye, look);
    g64_editcam_ground(&c, 1, 0, l);
    check(near3(d, l[0], 0, l[2]), "after a quarter turn to the right, ahead is where right was");
    c.speed = 2;
    g64_editcam_next_speed(&c, 1);
    check(near(g64_editcam_speed(&c), 2), "the next speed step is twice as fast");
    g64_editcam_next_speed(&c, 1);
    g64_editcam_next_speed(&c, 1);
    check(near(g64_editcam_speed(&c), 0.25f), "after the fastest step comes the slowest");
    /* Picking keeps the eye and looks at the object. */
    g64_editcam_start(&c, eye, look);
    g64_editcam_pick(&c, target);
    g64_editcam_view(&c, e, l);
    check(c.orbit && near3(e, 10, 20, 30) && near(c.dist, 500) && l[2] < 530.0f,
          "picking keeps the eye; the view turns to the object over a few frames");
    for (i = 0; i < G64_EC_EASE; i++)
        g64_editcam_orbit(&c, target, 0);
    g64_editcam_view(&c, e, l);
    check(near3(e, 10, 20, 30) && near3(l, 10, 20, 530), "then it looks at the object");
    g64_editcam_fly(&c, 1, 1, 1);
    check(near3(c.eye, 10, 20, 30), "the orbit camera doesn't fly");
    g64_editcam_turn(&c, 3.14159265f, 0);
    check(near3(c.eye, 10, 20, 1030), "half a turn puts the eye on the other side of the object");
    target[0] = 110;
    g64_editcam_orbit(&c, target, 0);
    check(near3(c.eye, 110, 20, 1030), "the eye follows the object");
    for (i = 0; i < 200; i++)
        g64_editcam_orbit(&c, target, -1);
    check(near(c.dist, G64_EC_DIST_MIN), "the orbit comes no nearer than the least distance");
    for (i = 0; i < 400; i++)
        g64_editcam_orbit(&c, target, 1);
    check(near(c.dist, G64_EC_DIST_MAX), "and goes no farther than the greatest");
    memcpy(e, c.eye, sizeof e);
    g64_editcam_drop(&c);
    g64_editcam_view(&c, d, l);
    check(!c.orbit && near3(d, e[0], e[1], e[2]), "dropping keeps the eye and flies again");
    /* Approaching a picked object: the orbit comes to the distance asked, and no nearer than its least. */
    target[0] = 10, target[1] = 20, target[2] = 530;
    g64_editcam_start(&c, eye, look);
    g64_editcam_pick(&c, target);
    g64_editcam_approach(&c, 200, 120);
    for (i = 0; i < 40; i++)
        g64_editcam_orbit(&c, target, 0);
    check(near(c.dist, 200), "the orbit approaches a picked object");
    for (i = 0; i < 200; i++)
        g64_editcam_orbit(&c, target, -1);
    check(near(c.dist, 120), "and zooms in no nearer than the object's own least distance");
    g64_editcam_drop(&c);
    /* An object far away: the eye comes to the greatest distance. */
    target[2] = 100000;
    g64_editcam_pick(&c, target);
    check(near(c.dist, G64_EC_DIST_MAX), "an object too far away is orbited from the greatest distance");
    printf("%s the edit camera\n", failures ? "FAIL" : "ok  ");
    return failures != 0;
}
