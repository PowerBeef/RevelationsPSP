#pragma once
#include "game.h"
#include <string.h>

enum { JILL, PARKER, FOE, VOICE, IMPACT, CHANNELS };
typedef struct { unsigned command,position; } Voice;

typedef struct {
    Voice voices[CHANNELS];
    unsigned noise, cursor, age, beat, latch, ping, tone, bass, burst, alarm, crack, rumble;
    int air, low;
} Mixer;

typedef struct {
    volatile unsigned cue[CHANNELS];
    volatile unsigned step, door, saved, room, muted, burst, alarm;
} Sounds;

// A single aligned word publishes a new cue and a sequence number. Each
// independent voice can restart without interrupting the other actors.
static inline void trigger(Sounds *sounds,unsigned channel,unsigned id) {
    sounds->cue[channel]=((sounds->cue[channel]&~255u)+256u)|id;
}

static inline void combat_audio(Sounds *sounds,const Game *g) {
    if (g->stage==REVEAL) {
        if (g->fight==DRAIN_CALL) trigger(sounds,VOICE,SOUND_INSPECT);
        if (g->fight==DRAIN_ANSWER) trigger(sounds,VOICE,SOUND_REPLY);
        return;
    }
    if (g->fired) trigger(sounds,JILL,SOUND_SHOT);
    if (g->assisted) trigger(sounds,PARKER,SOUND_SHOT);
    if (g->blade==BLADE_TICKS-BLADE_CUE) trigger(sounds,JILL,SOUND_SWING);
    if (g->close_hit) trigger(sounds,IMPACT,SOUND_CONTACT);
    if (g->stage==WINDUP && g->timer==(g->slash?SWIPE_REACH:GRAB_REACH))
        trigger(sounds,FOE,SOUND_THREAT);
    if (g->stage==CATCHING && g->timer==LATCH_TICKS) trigger(sounds,FOE,SOUND_LATCH);
    if (g->damaged) {
        trigger(sounds,VOICE,g->blows%2?SOUND_PAIN_ALT:SOUND_PAIN);
        if (g->stage==GRABBED) trigger(sounds,IMPACT,SOUND_BITE);
    }
    if (g->stage==RELEASING && g->timer==BREAK_TICKS-25)
        trigger(sounds,VOICE,SOUND_EFFORT);
    if (g->kicked) trigger(sounds,IMPACT,SOUND_KICK);
    if (g->stage==FALL && g->timer==FALL_TICKS) trigger(sounds,FOE,SOUND_FALL);
}

static void mix(Mixer *m, const Sounds *sounds, const Pack *pack, int16_t *dst, unsigned frames) {
    // Keep the hardware queue full while freezing every voice and envelope.
    if (sounds->muted) {
        memset(dst,0,frames*2*sizeof(*dst));
        return;
    }
    const Clip *clips=(const Clip *)(bytes(pack)+pack->effects);
    for (unsigned k=0;k<CHANNELS;k++) {
        unsigned cmd=sounds->cue[k];
        if (cmd!=m->voices[k].command) m->voices[k]=(Voice){cmd,0};
    }
    const int16_t *hinge=(const int16_t *)(bytes(pack)+pack->audio);
    if (m->beat!=sounds->step) { m->beat=sounds->step; m->age=5400; }
    if (m->latch!=sounds->door) { m->latch=sounds->door; m->cursor=0; }
    if (m->ping!=sounds->saved) { m->ping=sounds->saved; m->tone=11500; }
    if (m->burst!=sounds->burst) { m->burst=sounds->burst; m->crack=8200; }
    if (m->alarm!=sounds->alarm) { m->alarm=sounds->alarm; m->rumble=22050; }
    bool deck=sounds->room==0;
    for (unsigned i=0; i<frames; ++i) {
        m->noise=m->noise*1664525u+1013904223u;
        int white=(int)(m->noise>>16)-32768;
        m->air+=(white-m->air)/5;
        m->low+=(white-m->low)/128;
        m->bass+=5660000u;
        int hum=(int)(m->bass>>16)-32768;
        hum=(hum<0?-hum:hum)-16384;
        int value=m->low/3+hum/(deck?96:54)+m->air/(deck?15:58);
        if (m->age) {
            int env=(int)m->age--;
            int step=m->low*3 + m->air/(env>4850?2:8);
            value+=step*env/5500;
        }
        if (m->cursor/441 < pack->samples) {
            value+=hinge[m->cursor/441]/2;
            m->cursor+=160;
        }
        if (m->tone) {
            int t=(int)m->tone--;
            int period=t>7100?74:49;
            int tri=2*(t%period)-period;
            value+=((tri<0?-tri:tri)-period/2)*t/155;
        }
        if (m->crack) {
            int t=m->crack--;
            value+=(m->air+white/(t>7100?3:12))*t/8500;
        }
        if (m->rumble) {
            int t=m->rumble--;
            value+=(3*m->low+hum/5)*t/23000;
        }
        for (unsigned k=0;k<CHANNELS;k++) {
            Voice *v=m->voices+k;
            if (!v->command || v->position==UINT32_MAX) continue;
            const Clip *clip=clips+(v->command&255);
            unsigned index=v->position>>16;
            if (index>=clip->count) { v->position=UINT32_MAX; continue; }
            const int16_t *pcm=(const int16_t *)(bytes(pack)+clip->data);
            int a=pcm[index],b=index+1<clip->count?pcm[index+1]:a;
            int gain=k==PARKER?105:224;
            int sample=a+(b-a)*(int)((v->position>>8)&255)/256;
            value+=sample*gain/256;
            v->position+=clip->step;
        }
        int16_t sample=value>32767?32767:value< -32768?-32768:value;
        *dst++=sample;
        *dst++=sample;
    }
}
