#pragma once
#include <math.h>
#include <stdbool.h>

typedef struct {
    float yaw, pitch, radius, x, z;
    bool plan, help, hide, inspect;
} View;

typedef struct {
    int lx, ly, dx, dz;
    bool map, pause, hud, reset, zoom, pan;
} Input;

static View initial(void) {
    return (View){.yaw = -0.32f, .pitch = 0.56f, .radius = 28.f, .x = -2.5f, .z = 0.8f};
}

static float clamp(float v, float lo, float hi) {
    return fmaxf(lo, fminf(hi, v));
}

static void update(View *v, Input in, float dt) {
    if (in.pause) v->help = !v->help;
    if (v->help) return;
    if (in.reset) { *v = initial(); return; }
    if (in.map) v->plan = !v->plan;
    if (in.hud) v->hide = !v->hide;
    v->inspect = !v->plan && in.zoom;
    if (v->plan) return;
    dt = clamp(dt, 0.f, .067f);
    float x = (in.lx-128)/127.f, y = (in.ly-128)/127.f;
    float magnitude = sqrtf(x*x + y*y);
    float gain = magnitude > .18f ? (fminf(1.f, magnitude)-.18f)/(.82f*magnitude) : 0.f;
    x *= gain;
    y *= gain;
    if (in.pan) {
        float s = sinf(v->yaw), c = cosf(v->yaw);
        v->x = clamp(v->x + (c*x + s*y)*dt*8.f, -15, 15);
        v->z = clamp(v->z + (c*y - s*x)*dt*8.f, -7, 7);
    } else {
        float speed = v->inspect ? .65f : 2.f;
        v->yaw += (x + in.dx)*dt*speed;
        v->pitch = clamp(v->pitch + y*dt*speed, -.12f, 1.52f);
    }
    v->radius = clamp(v->radius + in.dz*dt*12.f, 2.f, 48.f);
}
