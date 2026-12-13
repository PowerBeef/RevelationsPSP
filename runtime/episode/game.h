#pragma once
#include "spatial.h"
#include <stddef.h>

enum { WORLD_SKY=1<<12, WORLD_INDEXED=1<<16, WORLD_DECAL=1<<17 };
typedef struct {
    unsigned vertices,indices,tex,nv,ni,w,h,max_level;
    union { unsigned first,remap; };
    union { unsigned total,rigid; };
    unsigned bounds;
} Batch;
typedef struct {
    unsigned count, floors, nf, walls, nw, bins, chart_count;
    union { unsigned rig,lighting; };
    Batch batch[];
} Scene;
typedef struct { char magic[4]; unsigned rooms[7], actor, partner, enemy, audio, samples, size, effects, props,
    resident, arena, pages, directory, lettering, lock_clip, fans, inspection; } Pack;
typedef struct { uint8_t x,y,w,advance; } Glyph;
typedef struct { Glyph glyphs[96]; uint32_t colors[16]; uint8_t sheet[16384]; } Typeface;
_Static_assert(sizeof(Typeface)==16832 && offsetof(Typeface,sheet)%16==0,"T4 interface atlas");
typedef struct { unsigned object,portal,offset,count; float x,y,z,yaw; } Prop;
typedef struct { Prop cover; char line[2][48]; } Inspection;
_Static_assert(sizeof(Inspection)==128,"EP16 inspection layout");
enum {
#define CUE(symbol,name,peak) SOUND_##symbol,
#include "sounds.inc"
#undef CUE
    SOUND_COUNT
};
typedef struct { unsigned data,count,step; } Clip;
_Static_assert(sizeof(Pack)==96 && sizeof(Prop)==32,"EP16 portal layout");
_Static_assert(sizeof(Batch)==44 && sizeof(Bounds)==24,"EP16 cell layout");
typedef struct { Vec position; float radians; } Rotor;
typedef struct {
    unsigned count,duration,room,reserved;
    Rotor rotors[3];
    Batch batch;
} FanBank;
_Static_assert(sizeof(FanBank)==108 && offsetof(FanBank,batch)==64,"EP16 fan layout");
static inline float fan_angle(const FanBank *bank,unsigned i,unsigned tick) {
    return bank->rotors[i].radians*(tick%bank->duration)/(bank->duration-1);
}
typedef struct { Vec a, b, c; } Floor;
typedef struct { float x, z, x2, z2, bottom, top; } Wall;
typedef struct { float x, z, yaw; unsigned room, done; } Progress;
enum { QUIET, REVEAL, PURSUE, WINDUP, CATCHING, GRABBED, RELEASING, RECOVER,
       STAGGER, FALL, CLEAR, DYING, LOST };
typedef struct { float x,z,y,yaw,stride; bool moving; } Agent;
typedef struct {
    Progress pos;
    Agent parker, ooze;
    Point2 trail[48];
    unsigned head, length, stage, timer, fight, hp, life, cooldown, support, hurt, hit;
    unsigned ammo, reserve, reload;
    unsigned shots, assists, hits, blows;
    Progress retry;
    unsigned retry_ammo, retry_reserve, taps;
    bool unlocked, tap_down;
    Point2 pair_anchor, flank;
    unsigned escapes, grab_no, strikes, next_move, action, blade, queued, recoil, raise, grab_delay;
    unsigned partner_aim, partner_recoil, burst_delay, replanning, alert, contact, gait;
    bool followup, slash, overhead, focused, partner_clear, flanking, kicked, close_hit, fell, late_escape;
    bool running, aimed, fired, assisted, damaged;

    float y, stride, motion, backstep;
    unsigned fade, target, tick, arrived, saved, failed, release, read_error, movie_error;
    bool paused, map, step, door, save, lock_focus;
} Game;
typedef struct {
    float horizontal, forward;
    bool run, strafe, use, reverse, pause, map, fire, focus;
    // Hardware samples already preserve rising edges between ticks. Scripted
    // tests can also supply a held level to exercise failure and retry.
    bool edge_input;
} Command;

static const unsigned char *bytes(const Pack *p) { return (const unsigned char *)p; }
static inline const Inspection *inspection(const Pack *p) {
    return (const Inspection *)(bytes(p)+p->inspection);
}
static const Scene *area(const Pack *p, unsigned room) {
    return (const Scene *)(bytes(p)+p->rooms[room]);
}
static const Wall *walls(const Pack *p, const Scene *s) {
    return (const Wall *)(bytes(p)+s->walls);
}
static float limit(float x, float a, float b) { return x<a?a:x>b?b:x; }
static float squared(float x, float z) { return x*x + z*z; }

#include "rig.h"
#include "lighting.h"

static bool floor_at(const Pack *p, const Scene *s, float x, float z, float *height) {
    const Floor *f = (const Floor *)(bytes(p)+s->floors);
    bool valid = false;
    float best = -100;
    for (unsigned i=0; i<s->nf; ++i) {
        Vec a=f[i].a, b=f[i].b, c=f[i].c;
        float ax=b.x-a.x, az=b.z-a.z, bx=c.x-a.x, bz=c.z-a.z;
        float det=ax*bz-az*bx;
        if (fabsf(det)<.00001f) continue;
        float u=((x-a.x)*bz-(z-a.z)*bx)/det;
        float v=((z-a.z)*ax-(x-a.x)*az)/det;
        if (u<-.0001f || v<-.0001f || u+v>1.0001f) continue;
        float y=a.y+u*(b.y-a.y)+v*(c.y-a.y);
        if (y>best) best=y;
        valid=true;
    }
    *height=best;
    return valid;
}

static bool blocked(const Pack *p, const Scene *s, float x, float z,
                    float low, float high, float radius) {
    const uint16_t *index=(const uint16_t *)(bytes(p)+s->bins);
    unsigned cell=((unsigned)(int)floorf(x*.5f)&15)+16*((unsigned)(int)floorf(z*.5f)&15);
    const Wall *base=walls(p,s);
    for (unsigned i=index[cell];i<index[cell+1];++i) {
        const Wall *w=base+index[i];
        if (w->x>x+radius) break; // Buckets are sorted by their left extent.
        if (w->bottom>high || w->top<low || w->x2<x-radius) continue;
        float dx=w->x2-w->x, dz=w->z2-w->z;
        float t=limit(((x-w->x)*dx+(z-w->z)*dz)/squared(dx,dz),0,1);
        if (squared(x-w->x-t*dx,z-w->z-t*dz)<radius*radius) return true;
    }
    return false;
}

// Each side has its own landing so that turning around never retriggers a portal.
typedef struct { unsigned room; float x, z; bool side; Progress landing; } Door;
static const Door doors[] = {
    {0,4.88f,168.32f,false,{4.88f,166.75f,0,1,0}},
    {1,4.88f,168.08f,false,{4.88f,169.65f,3.141593f,0,0}},
    {1,-5.11f,157.5f,true,{-6.6f,157.5f,-1.570796f,2,0}},
    {2,-5.35f,157.5f,true,{-3.85f,157.5f,1.570796f,1,0}},
    {2,-16.97f,140.92f,false,{-16.97f,139.3f,0,3,0}},
    {3,-16.97f,140.58f,false,{-16.97f,142.2f,3.141593f,2,0}},
    {3,-16.24f,130.55f,false,{-16.24f,129,0,4,0}},
    {4,-16.24f,130.22f,false,{-16.24f,131.8f,3.141593f,3,0}},
    {4,-4.22f,122.03f,true,{-2.9f,122.03f,1.570796f,5,0}},
    {5,-4.08f,122.03f,true,{-5.6f,122.03f,-1.570796f,4,0}},
    {5,-3.11f,130.62f,false,{-3.11f,132.1f,3.141593f,6,0}},
    {6,-3.11f,130.94f,false,{-3.11f,129.4f,0,5,0}}
};
#define DOOR_COUNT (sizeof doors/sizeof doors[0])
static const Progress start = {-4.35f,181.04f,-1.570796f,0,0};

// The camera must be able to retract to any legal shoulder pivot, even
// when the level geometry leaves a hole for a movable hatch.
static inline bool inside_panel(unsigned room,float x,float z) {
    for (unsigned i=0;i<DOOR_COUNT;i++) {
        const Door *d=&doors[i];
        if (d->room!=room) continue;
        float dx=fabsf(x-d->x),dz=fabsf(z-d->z);
        if (d->side?(dx<.4f && dz<.93f):(dz<.4f && dx<.93f)) return true;
    }
    return false;
}

static bool legal(const Pack *p, Progress loc, float *y) {
    if (loc.room>=7 || loc.done>1 || !isfinite(loc.x) || !isfinite(loc.z) ||
        !isfinite(loc.yaw) || fabsf(loc.yaw)>7) return false;
    // Lower passage floor triangles extend beyond the outside of the ship.
    // Reject off-deck positions, including earlier saves behind the door frame.
    if (loc.room==4 && loc.z>122.68f && loc.x> -4.59f) return false;
    const Scene *s=area(p,loc.room);
    if (!floor_at(p,s,loc.x,loc.z,y)) return false;
    if (inside_panel(loc.room,loc.x,loc.z)) return false;
    return !blocked(p,s,loc.x,loc.z,*y+.22f,*y+1.6f,.275f);
}

static int near_door(Progress pos) {
    for (unsigned i=0; i<DOOR_COUNT; ++i) {
        const Door *d=&doors[i];
        if (d->room!=pos.room) continue;
        float x=d->x-pos.x, z=d->z-pos.z;
        if (squared(x,z)<2.56f && x*sinf(pos.yaw)-z*cosf(pos.yaw)>.05f) return (int)i;
    }
    return -1;
}

static bool place(Game *g, const Pack *p, Progress pos) {
    float y;
    if (!legal(p,pos,&y)) return false;
    *g=(Game){.pos=pos,.y=y,.hp=100,.ammo=10,.reserve=15,.stage=pos.done?CLEAR:QUIET,
              .unlocked=pos.room!=0 || pos.done,.parker={pos.x,pos.z,y,pos.yaw,0,false}};
    g->trail[0]=(Point2){pos.x,pos.z};
    return true;
}

static void move(Game *g, const Pack *p, float x, float z) {
    Progress next=g->pos;
    next.x+=x;
    next.z+=z;
    float h;
    if (g->stage>=PURSUE && g->stage<=STAGGER &&
        squared(next.x-g->ooze.x,next.z-g->ooze.z)<.65f*.65f) return;
    if (legal(p,next,&h) && fabsf(g->y-h)<.36f) {
        g->pos=next;
        g->y=h;
    }
}

static inline unsigned gait_clip(const Game *g,bool lock) {
    if (lock) return g->gait;
    if (g->gait==MOTION_AIM_BACK) return MOTION_BACK;
    if (g->gait==MOTION_AIM_LEFT) return MOTION_LEFT;
    if (g->gait==MOTION_AIM_RIGHT) return MOTION_RIGHT;
    return g->running?MOTION_RUN:MOTION_WALK;
}

#include "combat.h"

// One 30 Hz simulation tick. Axis separation slides along obstacles.
// Max travel per tick is 11 cm, well below the capsule radius.
static void advance(Game *g, const Pack *p, Command cmd) {
    g->step=g->door=g->save=g->fired=g->assisted=g->damaged=false;
    g->kicked=g->close_hit=false;
    if (g->release && (g->fade || (!g->paused && !g->map && !cmd.pause && !cmd.map)))
        --g->release;
    if (g->fade) {
        if (--g->fade==12) {
            Progress landing=doors[g->target].landing;
            landing.done |= g->pos.done;
            unsigned tick=g->tick, ammo=g->ammo, reserve=g->reserve;
            if (place(g,p,landing)) {
                g->unlocked=true;
                g->ammo=ammo;
                g->reserve=reserve;
                g->fade=12;
                g->tick=g->arrived=tick;
                g->save=true;
            } else g->failed=120;
        }
        return;
    }
    if (cmd.pause) { g->paused=!g->paused; g->map=false; return; }
    if (g->paused) return;
    if (cmd.map) { g->map=!g->map; return; }
    if (g->map) return;
    if (g->saved) --g->saved;
    if (g->read_error) --g->read_error;
    if (g->movie_error) --g->movie_error;
    if (g->failed) --g->failed;
    ++g->tick;
    if (g->stage==LOST || g->stage==DYING) {
        bool retry=cmd.use && (cmd.edge_input || !g->tap_down) && (g->stage==LOST || g->timer<DEATH_TICKS-30);
        g->tap_down=cmd.use;
        if (retry) { resume_fight(g,p,g->retry,g->retry_ammo,g->retry_reserve); return; }
        if (g->stage==LOST) return;
    }
    if (g->stage==REVEAL || g->stage==FALL || paired(g->stage)) {
        combat(g,p,cmd);
        return;
    }
    if (cmd.use && at_drain(g)) { encounter(g); return; }
    int door=fighting(g)?-1:near_door(g->pos);
    // Holding focus through impact lets the player see the falling links.
    // Cross can still open the released hatch on the very next tick.
    g->lock_focus=false;
    // A separate interaction opens the hatch after breaking its padlock.
    if (door==0 && !g->unlocked) {
        if (cmd.fire && g->ammo) {
            --g->ammo;
            g->fired=g->unlocked=true;
            g->lock_focus=cmd.focus;
            g->release=LOCK_FRAMES;
            return;
        }
        door=-1;
    }
    if (cmd.use && door>=0) {
        g->door=true;
        g->target=door;
        g->fade=24;
        return;
    }
    if (g->action) { combat(g,p,(Command){0}); return; }
    bool lock=fighting(g) && cmd.focus;
    float turn=cmd.strafe || lock?0:cmd.horizontal;
    float yaw=g->pos.yaw+turn*.081f+(cmd.reverse?pi:0.f);
    if (lock) {
        float delta=atan2f(g->ooze.x-g->pos.x,g->pos.z-g->ooze.z)-yaw;
        yaw+=limit(atan2f(sinf(delta),cosf(delta)),-.16f,.16f);
    }
    if (yaw>pi) yaw-=2*pi;
    if (yaw<-pi) yaw+=2*pi;
    g->pos.yaw=yaw;
    g->running=cmd.run && !lock;
    float speed=(lock?1.4f:cmd.run?3.3f:1.75f)/30;
    float side=cmd.strafe || lock?cmd.horizontal:0;
    float f=cmd.forward, mag=sqrtf(squared(side,f));
    if (mag>1) speed/=mag;
    float dx=(sinf(yaw)*f+cosf(yaw)*side)*speed;
    float dz=(-cosf(yaw)*f+sinf(yaw)*side)*speed;
    float x=g->pos.x, z=g->pos.z;
    if (dx) move(g,p,dx,0);
    if (dz) move(g,p,0,dz);
    // Use the new facing for the view and pose. A quick turn can enter
    // or leave the latch's cone without taking a step.
    g->lock_focus=cmd.focus && !g->pos.room && (!g->unlocked || g->release) &&
                  near_door(g->pos)==0;
    float travel=sqrtf(squared(g->pos.x-x,g->pos.z-z));
    // Match the planted foot to the motion that survived wall sliding.
    // Retain the current gait through the last blended frames of a stop.
    if (travel>.00001f) {
        float tx=g->pos.x-x,tz=g->pos.z-z;
        float fwd=tx*sinf(yaw)-tz*cosf(yaw),right=tx*cosf(yaw)+tz*sinf(yaw);
        g->gait=right>fabsf(fwd)?MOTION_AIM_RIGHT:-right>fabsf(fwd)?MOTION_AIM_LEFT:
                fwd<0?MOTION_AIM_BACK:MOTION_AIM_WALK;
    }
    float phase=g->stride;
    if (travel>.00001f) phase+=travel/cycle_metres(p,p->actor,gait_clip(g,lock));
    g->step=(int)(phase*2)!=(int)(g->stride*2);
    g->stride=phase-floorf(phase);
    g->motion+=limit(fminf(travel*24,1)-g->motion,-.25f,.25f);
    if (fighting(g)) combat(g,p,cmd);
    else follow(g,p);
}
