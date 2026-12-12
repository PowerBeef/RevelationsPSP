#include "../runtime/controls.h"
#include <assert.h>

int main(void) {
    View v = initial(), start = v;
    Input pad = {.lx=140,.ly=117};
    update(&v,pad,.033f);
    assert(v.pitch == start.pitch && v.yaw == start.yaw);
    pad.lx = 255;
    pad.ly = 128;
    update(&v,pad,.033f);
    float normal = v.yaw-start.yaw;
    assert(normal > 0);
    pad.zoom = true;
    v = start;
    update(&v,pad,.033f);
    assert(v.inspect && v.yaw > start.yaw && v.yaw-start.yaw < normal);
    float yaw = v.yaw;
    pad.map = true;
    update(&v,pad,.033f);
    assert(v.plan && !v.inspect && v.yaw == yaw);
    pad.pause = true;
    update(&v,pad,.033f);
    assert(v.help && v.plan && v.yaw == yaw);
    pad.reset = true;
    update(&v,pad,.033f);
    assert(!v.help && !v.plan && v.yaw == start.yaw);
    pad = (Input){.lx=255, .ly=255, .pan=true, .dz=-1};
    for (int i=0; i<500; ++i) update(&v,pad,.033f);
    assert(v.yaw == start.yaw && v.x > start.x && v.x <= 15 && v.z <= 7);
    assert(v.radius == 2);
    pad.pan = false;
    pad.dz = 1;
    for (int i=0; i<500; ++i) update(&v,pad,.033f);
    assert(v.pitch == 1.52f && v.radius == 48);
    return 0;
}
