/* The Forge's edit camera (editcam.h). */
#include "editcam.h"

#include <math.h>
#include <string.h>

#define PI_F 3.14159265f

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* The direction the camera looks in. */
static void forward(const g64_editcam *c, float out[3]) {
    float flat = cosf(c->pitch);
    out[0] = sinf(c->yaw) * flat;
    out[1] = sinf(c->pitch);
    out[2] = cosf(c->yaw) * flat;
}

/* The angles of the direction d. A direction with no length keeps the angles. */
static void look_along(g64_editcam *c, const float d[3]) {
    float flat = sqrtf(d[0] * d[0] + d[2] * d[2]);
    if (flat < 0.001f && fabsf(d[1]) < 0.001f)
        return;
    if (flat >= 0.001f)
        c->yaw = atan2f(d[0], d[2]);
    c->pitch = clampf(atan2f(d[1], flat), -G64_EC_PITCH, G64_EC_PITCH);
}

/* An orbiting eye stands dist behind the target, by the angles. */
static void place_eye(g64_editcam *c) {
    float f[3];
    int k;
    forward(c, f);
    for (k = 0; k < 3; k++)
        c->eye[k] = c->target[k] - f[k] * c->dist;
}

void g64_editcam_start(g64_editcam *c, const float eye[3], const float look[3]) {
    float d[3] = {look[0] - eye[0], look[1] - eye[1], look[2] - eye[2]};
    int speed = c->speed;
    memset(c, 0, sizeof *c);
    c->speed = speed >= 0 && speed < G64_EC_SPEEDS ? speed : 2;
    memcpy(c->eye, eye, sizeof c->eye);
    look_along(c, d);
}

float g64_editcam_speed(const g64_editcam *c) {
    static const float steps[G64_EC_SPEEDS] = {0.25f, 0.5f, 1.0f, 2.0f, 4.0f};
    return steps[c->speed >= 0 && c->speed < G64_EC_SPEEDS ? c->speed : 2];
}

void g64_editcam_next_speed(g64_editcam *c, int by) {
    c->speed = ((c->speed + by) % G64_EC_SPEEDS + G64_EC_SPEEDS) % G64_EC_SPEEDS;
}

void g64_editcam_turn(g64_editcam *c, float yaw, float pitch) {
    c->yaw = fmodf(c->yaw + yaw, 2.0f * PI_F);
    c->pitch = clampf(c->pitch + pitch, -G64_EC_PITCH, G64_EC_PITCH);
    if (c->orbit)
        place_eye(c);
}

void g64_editcam_ground(const g64_editcam *c, float right, float ahead, float out[3]) {
    /* To the right of the yaw is a quarter turn less. */
    out[0] = sinf(c->yaw) * ahead - cosf(c->yaw) * right;
    out[1] = 0.0f;
    out[2] = cosf(c->yaw) * ahead + sinf(c->yaw) * right;
}

void g64_editcam_fly(g64_editcam *c, float right, float ahead, float up) {
    float d[3], step = G64_EC_FLY * g64_editcam_speed(c);
    if (c->orbit)
        return;
    g64_editcam_ground(c, clampf(right, -1, 1), clampf(ahead, -1, 1), d);
    c->eye[0] += d[0] * step;
    c->eye[1] += clampf(up, -1, 1) * step;
    c->eye[2] += d[2] * step;
}

void g64_editcam_pick(g64_editcam *c, const float target[3]) {
    float d[3] = {target[0] - c->eye[0], target[1] - c->eye[1], target[2] - c->eye[2]}, eye[3];
    /* The view turns from where it looks now. */
    g64_editcam_view(c, eye, c->look);
    c->ease = G64_EC_EASE;
    c->goal = 0.0f;
    c->nearest = 0.0f;
    c->orbit = 1;
    memcpy(c->target, target, sizeof c->target);
    c->dist = clampf(sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), G64_EC_DIST_MIN, G64_EC_DIST_MAX);
    look_along(c, d);
    place_eye(c);
}

void g64_editcam_approach(g64_editcam *c, float dist, float nearest) {
    c->nearest = clampf(nearest, 0.0f, G64_EC_DIST_MAX);
    c->goal = clampf(dist, c->nearest > G64_EC_DIST_MIN ? c->nearest : G64_EC_DIST_MIN, G64_EC_DIST_MAX);
}

void g64_editcam_orbit(g64_editcam *c, const float target[3], float zoom) {
    float least = c->nearest > G64_EC_DIST_MIN ? c->nearest : G64_EC_DIST_MIN;
    int k;
    if (!c->orbit)
        return;
    memcpy(c->target, target, sizeof c->target);
    if (zoom != 0.0f)
        c->goal = 0.0f;
    if (c->goal > 0.0f) {
        /* A third of the way each frame. */
        c->dist += (c->goal - c->dist) * 0.35f;
        if (fabsf(c->goal - c->dist) < 1.0f) {
            c->dist = c->goal;
            c->goal = 0.0f;
        }
    }
    /* A twentieth of the distance for each frame of a full push. */
    c->dist = clampf(c->dist * (1.0f + 0.05f * clampf(zoom, -4, 4)), least, G64_EC_DIST_MAX);
    if (c->ease > 0) {
        float t = 1.0f / (float)c->ease;
        for (k = 0; k < 3; k++)
            c->look[k] += (target[k] - c->look[k]) * t;
        c->ease--;
    }
    place_eye(c);
}

void g64_editcam_drop(g64_editcam *c) {
    c->orbit = 0;
    c->ease = 0;
    c->goal = 0.0f;
    c->nearest = 0.0f;
}

void g64_editcam_view(const g64_editcam *c, float eye[3], float look[3]) {
    float f[3];
    int k;
    memcpy(eye, c->eye, sizeof c->eye);
    if (c->orbit) {
        memcpy(look, c->ease > 0 ? c->look : c->target, sizeof c->target);
        return;
    }
    forward(c, f);
    for (k = 0; k < 3; k++)
        look[k] = c->eye[k] + f[k] * G64_EC_AHEAD;
}
