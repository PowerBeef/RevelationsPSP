#pragma once
#include "step.h"
static PadStream pads;
static FixedClock sim;
static volatile unsigned resume_epoch;
static unsigned active_epoch,masked_buttons;
static int power_event(int arg,int state,void *common) {
    (void)arg; (void)common;
    if (state&(PSP_POWER_CB_RESUME_COMPLETE|PSP_POWER_CB_RESUMING|PSP_POWER_CB_SUSPENDING))
        ++resume_epoch;
    return 0;
}
static inline PadSample from_device(SceCtrlData pad) {
    return (PadSample){pad.TimeStamp,pad.Buttons,pad.Lx,pad.Ly};
}
static void reset_input(bool mask) {
    SceCtrlData current={.Lx=128,.Ly=128};
    sceCtrlPeekBufferPositive(&current,1);
    pad_reset(&pads,from_device(current));
    // Loading with Square or using the pause shortcut must not fire a held
    // action or move the player as soon as the new location becomes active.
    masked_buttons=(mask?current.Buttons:masked_buttons)&(PSP_CTRL_SQUARE|PSP_CTRL_TRIANGLE|PSP_CTRL_UP);
    active_epoch=resume_epoch;
    clock_reset(&sim,sceKernelGetSystemTimeLow());
}
static void collect_controls(void) {
    SceCtrlData history[32];
    int n=sceCtrlPeekBufferPositive(history,32);
    for (int i=0;i<n;i++) pad_push(&pads,from_device(history[i]));
}
static Command input(PadSample pad, unsigned edge) {
    masked_buttons&=pad.buttons&~edge;
    unsigned held=pad.buttons&~masked_buttons;
    float x=(pad.x-128)/127.f, y=(128-pad.y)/127.f;
    float mag=sqrtf(x*x+y*y);
    float gain=mag>.18f?(fminf(1,mag)-.18f)/(.82f*mag):0;
    x*=gain; y*=gain;
    if (held&(PSP_CTRL_LEFT|PSP_CTRL_RIGHT)) x=!!(held&PSP_CTRL_RIGHT)-!!(held&PSP_CTRL_LEFT);
    if (held&(PSP_CTRL_UP|PSP_CTRL_DOWN)) y=!!(held&PSP_CTRL_UP)-!!(held&PSP_CTRL_DOWN);
    return (Command){x,y,held&PSP_CTRL_RTRIGGER,held&PSP_CTRL_LTRIGGER,
        edge&PSP_CTRL_CROSS,edge&PSP_CTRL_CIRCLE,edge&PSP_CTRL_START,edge&PSP_CTRL_SELECT,
        (held|edge)&PSP_CTRL_SQUARE,held&PSP_CTRL_TRIANGLE,true};
}
