#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psppower.h>
#include <stdio.h>
#include "controls.h"
#include "hud.h"

PSP_MODULE_INFO("Deck Study", 0, 0, 1);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(1024);

#include "platform.h"
typedef struct { unsigned vertices, indices, texture, nv, ni, w, h, reserved; } Batch;
typedef struct { char magic[4]; unsigned count, bytes, triangles; Batch batch[]; } Scene;
_Static_assert(sizeof(Batch)==32 && sizeof(Scene)==16, "incompatible pack layout");
extern const Scene scene;
static void draw(View v) {
    sceGuStart(GU_DIRECT, list);
    sceGuClearColor(0xff322316);
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_DEPTH_TEST);
    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    if (v.plan) sceGumOrtho(-18,18,-10.2f,10.2f,.2f,100);
    else sceGumPerspective(v.inspect ? 25.f : 48.f, (float)W/H, .2f, 100);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    float r = v.radius*cosf(v.pitch);
    ScePspFVector3 eye = {v.x+r*sinf(v.yaw), v.radius*sinf(v.pitch), v.z+r*cosf(v.yaw)};
    ScePspFVector3 target = {v.x,0,v.z}, up = {0,1,0};
    if (v.plan) {
        eye = (ScePspFVector3){0,30,0};
        target = (ScePspFVector3){0,0,0};
        up = (ScePspFVector3){0,0,-1};
    }
    sceGumLookAt(&eye,&target,&up);
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    const unsigned char *data = (const unsigned char *)&scene;
    for (unsigned i=0; i<scene.count; ++i) {
        const Batch *b = &scene.batch[i];
        unsigned offset = b->texture;
        for (int mip=0; mip<3; mip++) {
            int w=b->w >> mip, h=b->h >> mip;
            sceGuTexImage(mip,w,h,w,data+offset);
            offset += 2*w*h;
        }
        sceGumDrawArray(GU_TRIANGLE_STRIP, GU_TEXTURE_32BITF | GU_COLOR_8888 |
            GU_VERTEX_32BITF | GU_INDEX_16BIT | GU_TRANSFORM_3D,
            b->ni, data+b->indices, data+b->vertices);
    }
    overlay(v);
    sceGuFinish();
    sceGuSync(0,0);
}

int main(void) {
    int thread = sceKernelCreateThread("Exit thread", callbacks, 0x11, 4096, 0, NULL);
    if (thread >= 0) sceKernelStartThread(thread,0,NULL);
    scePowerSetClockFrequency(333,333,166);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    sceKernelDcacheWritebackAll();
    graphics();
    View view = initial();
    unsigned last = 0, previous = sceKernelGetSystemTimeLow(), tick = sceDisplayGetVcount();
#ifdef CAPTURE
    unsigned frame = 0;
#endif
    while (!quit) {
        SceCtrlData pad = {0};
        sceCtrlPeekBufferPositive(&pad, 1);
        unsigned held = pad.Buttons, edge = held & ~last;
        last = held;
        Input in = {
            .lx=pad.Lx, .ly=pad.Ly,
            .dx=!!(held & PSP_CTRL_RIGHT)-!!(held & PSP_CTRL_LEFT),
            .dz=!!(held & PSP_CTRL_DOWN)-!!(held & PSP_CTRL_UP),
            .map=edge & PSP_CTRL_SELECT, .pause=edge & PSP_CTRL_START,
            .hud=edge & PSP_CTRL_TRIANGLE, .reset=edge & PSP_CTRL_CIRCLE,
            .zoom=held & PSP_CTRL_RTRIGGER, .pan=held & PSP_CTRL_LTRIGGER
        };
        unsigned now = sceKernelGetSystemTimeLow();
        update(&view, in, (now-previous)*1e-6f);
        previous = now;
        draw(view);
        do { sceDisplayWaitVblankStart(); } while (sceDisplayGetVcount()-tick < 2);
        tick = sceDisplayGetVcount();
        sceGuSwapBuffers();
#ifdef CAPTURE
        if (++frame == 15) { capture("ms0:/deck.raw"); view.plan = true; }
        if (frame == 30) { capture("ms0:/plan.raw"); view.help = true; }
        if (frame == 45) { capture("ms0:/help.raw"); quit = 1; }
#endif
    }
    sceGuTerm();
    sceKernelExitGame();
    return 0;
}
