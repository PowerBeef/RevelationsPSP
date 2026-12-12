#include "../runtime/episode/step.h"
#include <assert.h>
#include <stdio.h>

// Replay a 60 Hz digital pad timeline through stalls at several presentation
// rates. Deliberate short taps occur entirely between two 30 Hz boundaries.
static void run(unsigned hz,unsigned stall,uint32_t start) {
    FixedClock clock={0};
    PadStream pads={0};
    clock_reset(&clock,start);
    pad_reset(&pads,(PadSample){start,0,128,128});
    unsigned tick=0,read=0,presses=0;
    for (unsigned f=1;tick<300;f++) {
        unsigned elapsed=(1000000*f)/hz+(f>=hz?stall:0);
        if (elapsed>10000000) elapsed=10000000;
        while ((read+1)*1000000/60<=elapsed && read<600) {
            read++;
            PadSample p={start+read*1000000/60,(read%2==1 && read<121) || (read>=131 && read<300),128,128};
            pad_push(&pads,p);
            pad_push(&pads,p);
        }
        unsigned due;
        while ((due=clock_add(&clock,start+elapsed))) {
            assert(due<=2);
            while (due--) {
                unsigned edge=pad_consume(&pads,clock_step(&clock));
                ++tick;
                assert(edge==(tick<=60 || tick==66));
                presses+=edge;
            }
        }
        assert(f<=hz*10);
    }
    assert(!clock.debt && !pads.dropped && presses==61 && pads.sequence==600);
    if (stall>=100000) assert(clock.overloads);
}
int main(void) {
    for (unsigned i=0;i<3;i++) for (unsigned j=0;j<4;j++) {
        run((unsigned[]){20,30,60}[i],(unsigned[]){0,50000,100000,250000}[j],0xfffff000u);
    }
    PadStream s={0};
    pad_reset(&s,(PadSample){1,0,128,128});
    for (unsigned i=2;i<=70;i++) pad_push(&s,(PadSample){i,4,128,128});
    assert(s.dropped==5 && s.count==PAD_CAPACITY);
    pad_reset(&s,(PadSample){100,4,128,128});
    assert(!pad_consume(&s,111));
    puts("Fixed-clock and ordered press tests passed at 20, 30 and 60 Hz with 0–250 ms stalls");
}
