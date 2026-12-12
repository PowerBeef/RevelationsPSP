#pragma once
#include <stdint.h>
#include <stdbool.h>

// Accumulating in millionths of a tick preserves the fractional 1/30 s.
// Unsigned deltas tolerate the platform's wrapping 32-bit microsecond counter.
enum { STEP_SCALE=1000000, MAX_STEPS=2, MAX_BATCHES=4, PAD_CAPACITY=64 };
typedef struct {
    uint64_t debt;
    uint32_t anchor;
    unsigned overloads;
} FixedClock;

static inline void clock_reset(FixedClock *c,uint32_t now) {
    c->anchor=now;
    c->debt=0;
}
static inline unsigned clock_add(FixedClock *c,uint32_t now) {
    c->debt+=(uint64_t)(now-c->anchor)*30;
    c->anchor=now;
    if (c->debt>=(MAX_STEPS+1)*STEP_SCALE) ++c->overloads;
    return c->debt>=MAX_STEPS*STEP_SCALE?MAX_STEPS:(unsigned)(c->debt/STEP_SCALE);
}
static inline uint32_t clock_step(FixedClock *c) {
    c->debt-=STEP_SCALE;
    return c->anchor-(uint32_t)(c->debt/30);
}

typedef struct { uint32_t stamp,buttons; uint8_t x,y; } PadSample;
typedef struct {
    PadSample samples[PAD_CAPACITY],held;
    unsigned start,count,dropped,sequence;
    uint32_t last;
    bool initialized;
} PadStream;

static inline void pad_reset(PadStream *s,PadSample held) {
    s->held=held;
    s->last=held.stamp;
    s->initialized=true;
    s->count=s->start=0;
}
static inline void pad_push(PadStream *s,PadSample v) {
    // A nonblocking peek also returns samples seen in prior presentations.
    if (s->initialized && (int32_t)(v.stamp-s->last)<=0) return;
    s->initialized=true;
    s->last=v.stamp;
    if (s->count==PAD_CAPACITY) {
        ++s->dropped;
        s->held=s->samples[s->start];
        s->start=(s->start+1)%PAD_CAPACITY;
        --s->count;
    }
    s->samples[(s->start+s->count++)%PAD_CAPACITY]=v;
}
static inline uint32_t pad_consume(PadStream *s,uint32_t deadline) {
    uint32_t presses=0;
    while (s->count) {
        PadSample v=s->samples[s->start];
        if ((int32_t)(v.stamp-deadline)>0) break;
        presses|=v.buttons&~s->held.buttons;
        s->held=v;
        s->start=(s->start+1)%PAD_CAPACITY;
        ++s->sequence;
        --s->count;
    }
    return presses;
}
