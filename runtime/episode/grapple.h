#pragma once
// UZf.3 reaches frame 24 as the prompt appears. The 46, 77 and 101 tick
// tracks put the two release opportunities 99 and 200 ticks after it.
// Tap thresholds and damage are PSP tuning, not recovered game constants.
enum { LATCH_TICKS=24, EARLY_RELEASE=99, LATE_RELEASE=200, GRAB_TICKS=227,
       EARLY_TAPS=18, ESCAPE_TAPS=23, BREAK_TICKS=79, DEATH_TICKS=215 };

static inline bool paired(unsigned stage) {
    return stage==CATCHING || stage==GRABBED || stage==RELEASING ||
           stage==DYING || stage==LOST;
}

static inline unsigned tap_target(const Game *g) {
    return GRAB_TICKS-g->timer<EARLY_RELEASE?EARLY_TAPS:ESCAPE_TAPS;
}

static inline Pose paired_pose(const Game *g) {
    if (g->stage==RELEASING) return (Pose){MOTION_BREAK,BREAK_TICKS-g->timer};
    if (g->stage==DYING || g->stage==LOST) return (Pose){MOTION_OVERCOME,242-g->timer};
    if (g->stage==CATCHING) return (Pose){MOTION_CATCH,LATCH_TICKS-g->timer};
    unsigned age=GRAB_TICKS-g->timer;
    if (age<22) return (Pose){MOTION_CATCH,age+LATCH_TICKS};
    if (age<EARLY_RELEASE) return (Pose){MOTION_STRUGGLE,age-22};
    if (age<LATE_RELEASE) return (Pose){MOTION_SINK,age-EARLY_RELEASE};
    return (Pose){MOTION_OVERCOME,age-LATE_RELEASE};
}

// The two tracks use the same origin. Keep both within the walkable room,
// including the long recoil on the escape. Small sweeps stop at scenery.
static void sweep_actor(const Pack *p,float *x,float *z,float *y,Point2 goal) {
    float dx=goal.x-*x,dz=goal.z-*z;
    float distance=sqrtf(squared(dx,dz));
    if (distance<.00001f) return;
    float k=fminf(1.f,.17f/distance);
    int steps=1+(int)(distance*k/.06f);
    dx*=k/steps; dz*=k/steps;
    for (int i=0;i<steps;i++) {
        float h;
        Progress next={*x+dx,*z+dz,0,6,0};
        if (!legal(p,next,&h) || fabsf(h-*y)>.36f) return;
        *x=next.x; *z=next.z; *y=h;
    }
}

static Point2 pair_point(const Game *g,Point2 path) {
    float s=sinf(g->pos.yaw),c=cosf(g->pos.yaw);
    return (Point2){g->pair_anchor.x+c*path.x-s*path.z,
                    g->pair_anchor.z+s*path.x+c*path.z};
}

static void pose_pair(Game *g,const Pack *p,bool reset) {
    Pose t=paired_pose(g);
    if (reset) g->pair_anchor=(Point2){g->pos.x,g->pos.z};
    Point2 player=motion_offset(p,p->actor,t.id,t.frame);
    Point2 foe=motion_offset(p,p->enemy,t.id,t.frame);
    if (t.id==MOTION_BREAK) {
        // Limit the backward landing step once per kick. Reserve space behind
        // Jill for the camera and transfer excess travel to the separated foe.
        if (reset) {
            float clear=0;
            for (float d=.05f;d<3.f;d+=.05f) {
                Point2 b=pair_point(g,(Point2){0,d});
                if (blocked(p,area(p,6),b.x,b.z,g->y+.6f,g->y+1.7f,.28f)) break;
                clear=d;
            }
            g->backstep=fmaxf(0,clear-1.35f);
        }
        if (player.z>g->backstep) {
            foe.z-=player.z-g->backstep;
            player.z=g->backstep;
        }
    }
    Point2 j=pair_point(g,player), e=pair_point(g,foe);
    sweep_actor(p,&g->pos.x,&g->pos.z,&g->y,j);
    sweep_actor(p,&g->ooze.x,&g->ooze.z,&g->ooze.y,e);
}

static void latch(Game *g,const Pack *p,Command cmd) {
    g->stage=CATCHING;
    g->timer=LATCH_TICKS;
    g->taps=g->contact=g->blade=g->queued=g->recoil=g->action=g->raise=0;
    g->tap_down=cmd.use;
    g->motion=0;
    g->aimed=g->focused=false;
    g->ooze.moving=false;
    g->pos.yaw=atan2f(g->ooze.x-g->pos.x,g->pos.z-g->ooze.z);
    g->ooze.yaw=g->pos.yaw+(g->pos.yaw>0?-pi:pi);
    ++g->grab_no;
    pose_pair(g,p,true);
}

static void take_damage(Game *g,unsigned damage) {
    g->hp=g->hp>damage?g->hp-damage:0;
    g->damaged=true;
    g->hurt=13;
}

// Called only on live simulation ticks, after decrementing the phase timer.
static void grapple(Game *g,const Pack *p,Command cmd) {
    bool reset=false;
    if (g->stage==CATCHING) {
        g->tap_down=cmd.use;
        if (!g->timer) {
            g->stage=GRABBED;
            g->timer=GRAB_TICKS;
            ++g->blows;
        }
    } else if (g->stage==GRABBED) {
        unsigned age=GRAB_TICKS-g->timer;
        if (cmd.use && (cmd.edge_input || !g->tap_down)) {
            ++g->taps;
            g->contact=3;
        }
        g->tap_down=cmd.use;
        if (age==46 || age==166) take_damage(g,12);
        if (!g->hp || !g->timer) {
            if (g->hp) take_damage(g,g->hp);
            g->stage=DYING;
            g->timer=DEATH_TICKS;
            // The failure motion begins with the fall, already 27 ticks in at timeout.
            if (age<LATE_RELEASE) { g->timer+=27; reset=true; }
        } else if ((age==EARLY_RELEASE && g->taps>=EARLY_TAPS) ||
                   (age>=LATE_RELEASE && g->taps>=ESCAPE_TAPS)) {
            g->stage=RELEASING;
            g->timer=BREAK_TICKS;
            g->late_escape=age>=LATE_RELEASE;
            ++g->escapes;
            reset=true;
        } else if (age==EARLY_RELEASE || age==LATE_RELEASE) reset=true;
    } else if (g->stage==RELEASING) {
        if (g->timer==BREAK_TICKS-30) g->kicked=true;
        if (!g->timer) {
            pose_pair(g,p,false);
            g->stage=PURSUE;
            // Allow a recovery before another approach, even when the kick
            // is shortened by a wall. Jill regains control immediately.
            g->alert=g->late_escape?62:40;
            g->grab_delay=159;
            g->support=2;
            g->next_move=g->escapes%2;
            g->cooldown=0;
            return;
        }
    } else if (g->stage==DYING && !g->timer) g->stage=LOST;
    pose_pair(g,p,reset);
}
