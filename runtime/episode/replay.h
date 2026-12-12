#pragma once
#include "game.h"

// Same controller commands in host tests and both PPSSPP capture builds.
// Match the three opening shots, alternating button bursts and delayed
// third effort. No state writes or aim overrides.
static inline Command encounter_input(const Game *g) {
    if (g->stage==GRABBED) {
        static const uint8_t presses[][40]={
#include "grab_inputs.inc"
        };
        unsigned tick=1+GRAB_TICKS-g->timer;
        if (g->grab_no && g->grab_no<=sizeof presses/sizeof presses[0]) {
            const uint8_t *edges=presses[g->grab_no-1];
            for (unsigned i=0;i<sizeof presses[0] && edges[i];i++)
                if (edges[i]==tick) return (Command){.use=true};
        }
        return (Command){0};
    }
    if (!fighting(g) || paired(g->stage)) return (Command){0};
    static const uint16_t actions[]={
#include "action_inputs.inc"
    };
    unsigned t=g->fight-REVEAL_TICKS;
    if (t<actions[0]) return (Command){.focus=true,.fire=g->shots<3};
    for (unsigned i=0;i<sizeof actions/sizeof actions[0] && actions[i]<=t;i++)
        if (actions[i]==t) return (Command){.use=true};
    return (Command){0};
}
