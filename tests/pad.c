// Synthetic controller history at the actual live tick boundary.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../runtime/episode/game.h"

enum {
    PSP_CTRL_SELECT=1,PSP_CTRL_START=8,PSP_CTRL_UP=16,PSP_CTRL_RIGHT=32,PSP_CTRL_DOWN=64,PSP_CTRL_LEFT=128,
    PSP_CTRL_LTRIGGER=256,PSP_CTRL_RTRIGGER=512,PSP_CTRL_TRIANGLE=4096,PSP_CTRL_CIRCLE=8192,
    PSP_CTRL_CROSS=16384,PSP_CTRL_SQUARE=32768,
    PSP_POWER_CB_RESUMING=1, PSP_POWER_CB_RESUME_COMPLETE=2, PSP_POWER_CB_SUSPENDING=4
};
typedef struct { uint32_t TimeStamp,Buttons; uint8_t Lx,Ly; } SceCtrlData;
static SceCtrlData samples[32];
static unsigned filled;
static unsigned sceKernelGetSystemTimeLow(void) { return samples[filled-1].TimeStamp; }
static int sceCtrlPeekBufferPositive(SceCtrlData *out,unsigned n) {
    if (n>filled) n=filled;
    memcpy(out,samples+filled-n,n*sizeof(*out));
    return (int)n;
}
#include "../runtime/episode/controls.h"

static void device(unsigned stamp,unsigned buttons) {
    assert(filled<32);
    samples[filled++]=(SceCtrlData){stamp,buttons,128,128};
}
static Command read_tick(unsigned stamp) {
    collect_controls();
    unsigned edge=pad_consume(&pads,stamp);
    return input(pads.held,edge);
}
int main(void) {
    (void)advance;
    unsigned shortcuts=PSP_CTRL_UP|PSP_CTRL_SQUARE|PSP_CTRL_TRIANGLE;
    device(100,shortcuts);
    reset_input(true);
    assert(sim.anchor==100 && !sim.debt);
    device(110,shortcuts);
    Command c=read_tick(110);
    assert(c.edge_input && !c.focus && !c.fire && c.forward==0);
    reset_input(false);
    c=read_tick(115);
    assert(!c.fire && !c.focus && c.forward==0);
    device(120,0);
    device(126,shortcuts);
    device(144,PSP_CTRL_SQUARE);
    c=read_tick(128);
    assert(c.fire && c.focus && c.forward==1);
    c=read_tick(146);
    assert(c.fire && !c.focus && c.forward==0);
    device(155,0);
    device(156,PSP_CTRL_CROSS|PSP_CTRL_SQUARE);
    device(157,0);
    c=read_tick(161);
    assert(c.use && c.fire);
    c=read_tick(162);
    assert(!c.use && !c.fire);
    device(174,PSP_CTRL_CROSS);
    assert(read_tick(174).use);
    assert(!read_tick(176).use);
    assert(!read_tick(189).use);
    device(190,0);
    device(195,PSP_CTRL_CROSS);
    assert(read_tick(212).use && !pads.dropped);
    c=input((PadSample){213,PSP_CTRL_LTRIGGER|PSP_CTRL_RTRIGGER,255,0},0);
    assert(c.run && c.strafe && fabsf(squared(c.forward,c.horizontal)-1)<1.e-5f);
    c=input((PadSample){214,0,127,130},0);
    assert(!c.forward && !c.horizontal);
    c=input((PadSample){215,PSP_CTRL_LEFT|PSP_CTRL_DOWN,128,128},PSP_CTRL_START|PSP_CTRL_SELECT|PSP_CTRL_CIRCLE);
    assert(c.horizontal==-1 && c.forward==-1 && c.pause && c.map && c.reverse);
    power_event(0,PSP_POWER_CB_SUSPENDING,NULL);
    power_event(0,PSP_POWER_CB_RESUMING|PSP_POWER_CB_RESUME_COMPLETE,NULL);
    assert(active_epoch!=resume_epoch);
    device(90000000,PSP_CTRL_CROSS|PSP_CTRL_SQUARE);
    sim.debt=100000000;
    reset_input(true);
    c=read_tick(90000008);
    assert(active_epoch==resume_epoch && sim.anchor==90000000 && !sim.debt && !c.use && !c.fire);
    puts("Live pad history, shortcut release, tap edges, stick and resume passed");
    return 0;
}
