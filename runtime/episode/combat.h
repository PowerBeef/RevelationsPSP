#pragma once
// EP01_1_S100 drain and second enemy placement, converted to metres.
static const Point2 drain={-1.95f,137.77045f};
static const Point2 lookout={-3.85f,137.7f};
#include "grapple.h"
// 30 Hz adaptation of the grate cut and two voice onsets. Keep these
// samples out of the winning-attempt clock and resume after the cut.
enum { DRAIN_CALL=18, DRAIN_ANSWER=91, DRAIN_DIM=128, DRAIN_BLACK=166,
       REVEAL_TICKS=174, SHOT_TICKS=19, BLADE_TICKS=22, BLADE_CHAIN=17, BLADE_CUE=6, BLADE_CONTACT=9,
       RELOAD_TICKS=51, HURT_TICKS=43,
       GRAB_REACH=20, SWIPE_REACH=30, SWIPE_RECOVERY=73, FLINCH_TICKS=13, FALL_TICKS=52 };
static inline int inspection_line(unsigned elapsed) {
    if (elapsed>=DRAIN_CALL && elapsed<DRAIN_CALL+59) return 0;
    if (elapsed>=DRAIN_ANSWER && elapsed<DRAIN_DIM) return 1;
    return -1;
}
static bool at_drain(const Game *g) {
    return g->pos.room==6 && g->stage==QUIET &&
        squared(g->pos.x-drain.x,g->pos.z-drain.z)<1.55f;
}
static bool fighting(const Game *g) { return g->stage>=PURSUE && g->stage<=STAGGER; }

static void encounter(Game *g) {
    g->stage=REVEAL;
    g->timer=REVEAL_TICKS;
    g->life=100;
    g->motion=0;
    g->ooze=(Agent){-2.694511f,142.08879f,-6,0,0,false};
    g->pos.yaw=atan2f(g->ooze.x-g->pos.x,g->pos.z-g->ooze.z);
    g->retry=g->pos;
    g->retry_ammo=g->ammo;
    g->retry_reserve=g->reserve;
    g->ooze.yaw=g->pos.yaw-pi;
}

static void begin_fight(Game *g) {
    g->stage=PURSUE;
    g->fight=REVEAL_TICKS;
    g->timer=0;
    g->support=66;
}

static bool resume_fight(Game *g,const Pack *p,Progress pos,unsigned ammo,unsigned reserve) {
    if (!place(g,p,pos)) return false;
    g->ammo=ammo;
    g->reserve=reserve;
    g->parker=(Agent){lookout.x,lookout.z,g->y,0,0,false};
    encounter(g);
    begin_fight(g);
    return true;
}

static bool approach(const Pack *p, unsigned room, Agent *a, float x, float z, float speed,float cycle) {
    float dx=x-a->x,dz=z-a->z,d=sqrtf(squared(dx,dz));
    a->moving=false;
    if (d<.001f) return true;
    float k=fminf(speed/d,1);
    Progress loc={a->x+k*dx,a->z+k*dz,0,room,0};
    float y;
    if (!legal(p,loc,&y) || fabsf(y-a->y)>.36f) return false;
    a->x=loc.x; a->z=loc.z; a->y=y;
    a->yaw=atan2f(dx,-dz);
    a->stride+=d*k/cycle;
    a->stride-=floorf(a->stride);
    a->moving=true;
    return d<=speed;
}

static Point2 detour(const Pack *p,const Agent *a,Progress goal,bool partner);
// Parker retraces walkable positions until he goes ahead to the grate.
static void follow(Game *g, const Pack *p) {
    Agent *a=&g->parker;
    float cycle=cycle_metres(p,p->partner,MOTION_RUN);
    if (g->pos.room==6 && (g->stage==QUIET || g->stage==REVEAL)) {
        if (!approach(p,6,a,lookout.x,lookout.z,.095f,cycle) && !a->moving) {
            Point2 b=detour(p,a,(Progress){.x=lookout.x,.z=lookout.z,.room=6},true);
            approach(p,6,a,b.x,b.z,.095f,cycle);
        }
        if (!a->moving) a->yaw=atan2f(drain.x-a->x,a->z-drain.z);
        return;
    }
    Point2 last=g->trail[g->head];
    if (squared(last.x-g->pos.x,last.z-g->pos.z)>.0225f) {
        g->head=(g->head+1)%48;
        g->trail[g->head]=(Point2){g->pos.x,g->pos.z};
        ++g->length;
    }
    if (g->length>=48) {
        Point2 b=g->trail[(g->head+34)%48];
        float y;
        if (legal(p,(Progress){b.x,b.z,0,g->pos.room,0},&y)) {
            *a=(Agent){b.x,b.z,y,g->pos.yaw,0,false};
            g->length=14;
        }
    }
    a->moving=false;
    if (g->length>13) {
        Point2 b=g->trail[(g->head+49-g->length)%48];
        if (approach(p,g->pos.room,a,b.x,b.z,.13f,cycle)) --g->length;
    }
    if (!a->moving) a->yaw=g->pos.yaw;
}

static bool visible(const Pack *p,float x,float z,const Agent *b) {
    float dx=b->x-x,dz=b->z-z;
    int steps=1+(int)(sqrtf(squared(dx,dz))*7);
    for (int i=1;i<steps;++i) {
        float t=(float)i/steps;
        if (blocked(p,area(p,6),x+dx*t,z+dz*t,-5.05f,-4.55f,.09f)) return false;
    }
    return true;
}

// Small four-connected galley field. Build occupancy only on the first detour.
// Give Parker and the Ooze independent cached routes. Their goals differ.
enum { GRID=56, CELLS=GRID*GRID };
static Point2 cell(int i) { return (Point2){-7.75f+.25f*(i%GRID),130.9f+.25f*(i/GRID)}; }
static int closest(float x,float z) {
    return (int)limit((x+7.75f)*4+.5f,0,GRID-1)+GRID*(int)limit((z-130.9f)*4+.5f,0,GRID-1);
}
static Point2 detour(const Pack *p,const Agent *a,Progress goal,bool partner) {
    static unsigned char open[CELLS];
    static short paths[2][CELLS],queue[CELLS];
    static int target[2]={-1,-1};
    short *next=paths[partner];
    if (target[0]<0 && target[1]<0) {
        for (int i=0;i<CELLS;i++) {
            float y;
            Point2 b=cell(i);
            open[i]=legal(p,(Progress){b.x,b.z,0,6,0},&y);
        }
    }
    int to=closest(goal.x,goal.z);
    if (target[partner]!=to) {
        target[partner]=to;
        for (int i=0;i<CELLS;i++) next[i]=-1;
        next[to]=to;
        queue[0]=to;
        int end=1;
        for (int j=0;j<end;j++) {
            int i=queue[j];
            const int offsets[]={-GRID,GRID,-1,1};
            for (int k=0;k<4;k++) {
                int n=i+offsets[k];
                if (n<0 || n>=CELLS || (k==2 && i%GRID==0) || (k==3 && i%GRID==GRID-1)) continue;
                if (open[n] && next[n]<0) { next[n]=i; queue[end++]=n; }
            }
        }
    }
    int at=closest(a->x,a->z);
    if (next[at]>=0) return cell(next[at]);
    return (Point2){goal.x,goal.z};
}

#include "partner.h"

static void hit_ooze(Game *g,unsigned damage) {
    ++g->hits;
    g->hit=6;
    if (g->life<=damage) {
        g->stage=FALL;
        g->life=0;
        g->timer=FALL_TICKS;
        g->ooze.moving=false;
        g->motion=0;
        g->partner_aim=g->reload=g->raise=0;
        g->focused=false;
    } else {
        g->life-=damage;
        if (!(g->hits%3) && (g->stage==PURSUE || (g->fired && g->stage==WINDUP))) {
            g->stage=STAGGER;
            g->timer=FLINCH_TICKS;
        }
    }
}

// A close action has a distinct swing and contact tick. Check range and
// visibility again at contact so moving away can make it miss.
static void player_action(Game *g,Command cmd,float d,bool clear) {
    Agent *e=&g->ooze;
    Progress j=g->pos;
    float facing=(e->x-j.x)*sinf(j.yaw)-(e->z-j.z)*cosf(j.yaw);
    g->aimed=clear && facing>.964f*d;
    if (g->reload && !g->recoil && !--g->reload) {
        g->ammo=g->reserve<10?g->reserve:10;
        g->reserve-=g->ammo;
    }
    if (cmd.focus && !g->focused) g->raise=6;
    g->focused=cmd.focus;
    if (g->blade && --g->blade==BLADE_TICKS-BLADE_CONTACT && d<1.48f && clear && facing>.6f*d) {
        g->close_hit=true;
        hit_ooze(g,3);
    }
    if (g->stage==FALL || g->action || g->hurt || g->reload) return;
    // The full single motion lasts 22 ticks. Repeated swing sounds can
    // arrive 17 ticks apart. Buffer only the tail of a pending swing.
    if (g->queued) --g->queued;
    if (cmd.use && g->blade) g->queued=5;
    if (g->cooldown) return;
    if (cmd.use || g->queued) {
        g->blade=BLADE_TICKS;
        g->cooldown=BLADE_CHAIN;
        g->queued=0;
        g->raise=0;
    } else if (cmd.fire && g->ammo && !g->blade) {
        g->cooldown=g->recoil=SHOT_TICKS;
        g->raise=0;
        g->fired=true;
        ++g->shots;
        if (!--g->ammo && g->reserve) g->reload=RELOAD_TICKS;
        if (g->aimed) hit_ooze(g,14);
    }
}

static void enemy_action(Game *g,const Pack *p,Command cmd,float d,bool clear) {
    Agent *e=&g->ooze;
    Progress j=g->pos;
    float cycle=cycle_metres(p,p->enemy,MOTION_WALK);
    if (g->stage==WINDUP) {
        float dx=e->x-j.x,dz=e->z-j.z;
        float facing=-dx*sinf(e->yaw)+dz*cosf(e->yaw);
        // Commit to the direction at windup. A retreat or sidestep can evade it.
        if (g->timer && clear && facing>.74f*d && d>1.02f)
            approach(p,6,e,e->x+sinf(e->yaw),e->z-cosf(e->yaw),g->slash?.033f:.054f,cycle);
        if (g->timer) return;
        if (clear && d<(g->slash?1.62f:1.36f) && facing>(g->slash?.32f:.70f)*d) {
            if (!g->slash) { latch(g,p,cmd); return; }
            ++g->blows;
            ++g->strikes;
            take_damage(g,18);
            g->action=HURT_TICKS;
            g->motion=0;
            g->blade=g->queued=g->recoil=0;
            if (!g->hp) { g->stage=LOST; g->fell=true; return; }
        }
        g->stage=RECOVER;
        g->timer=g->slash?SWIPE_RECOVERY:52;
        g->next_move=0;
        if (g->slash) g->grab_delay=SWIPE_RECOVERY+56;
    } else if (g->stage==PURSUE) {
        e->yaw=atan2f(j.x-e->x,e->z-j.z);
        if (g->alert) return;
        if (clear && d<1.95f) {
            if (!g->next_move && g->grab_delay) return;
            g->slash=g->next_move!=0;
            g->overhead=g->slash && (g->strikes&1);
            g->stage=WINDUP;
            g->timer=g->slash?SWIPE_REACH:GRAB_REACH;
        } else {
            float speed=g->escapes?.028f:.046f;
            if (clear) approach(p,6,e,j.x,j.z,speed,cycle);
            if (!e->moving) {
                Point2 b=detour(p,e,j,false);
                approach(p,6,e,b.x,b.z,speed,cycle);
            }
        }
    } else if (!g->timer) g->stage=PURSUE;
}

static void combat(Game *g,const Pack *p,Command cmd) {
    Agent *e=&g->ooze;
    ++g->fight;
    e->moving=g->parker.moving=false;
    if (g->timer) --g->timer;
    if (g->cooldown) --g->cooldown;
    if (g->hurt) --g->hurt;
    if (g->hit) --g->hit;
    if (g->contact) --g->contact;
    if (g->action) --g->action;
    if (g->alert) --g->alert;
    if (g->grab_delay) --g->grab_delay;
    if (g->raise) --g->raise;
    if (g->recoil) --g->recoil;
    if (g->support) --g->support;
    if (g->stage==REVEAL) {
        follow(g,p);
        if (!g->timer) { begin_fight(g); g->save=true; }
        return;
    }
    if (g->stage==FALL) {
        if (g->partner_recoil) --g->partner_recoil;
        if (g->blade) --g->blade;
        if (!g->timer) { g->stage=CLEAR; g->pos.done=1; g->save=true; }
        return;
    }
    if (paired(g->stage)) {
        grapple(g,p,cmd);
        if (g->stage!=DYING && g->stage!=LOST) partner(g,p);
        return;
    }
    float d=sqrtf(squared(e->x-g->pos.x,e->z-g->pos.z));
    bool clear=visible(p,g->pos.x,g->pos.z,e);
    player_action(g,cmd,d,clear);
    if (g->stage==FALL) return;
    enemy_action(g,p,cmd,d,clear);
    if (g->stage!=LOST) partner(g,p);
}
