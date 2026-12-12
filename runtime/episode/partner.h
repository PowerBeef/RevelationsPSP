#pragma once
// Distance from Jill to the finite segment between Parker and the Ooze.
static float clearance(const Agent *a,const Agent *e,Progress j) {
    float dx=e->x-a->x,dz=e->z-a->z;
    float t=limit(((j.x-a->x)*dx+(j.z-a->z)*dz)/fmaxf(.0001f,squared(dx,dz)),0,1);
    return squared(j.x-a->x-t*dx,j.z-a->z-t*dz);
}

static bool firing_lane(const Pack *p,const Agent *a,const Agent *e,Progress j) {
    float d=squared(a->x-e->x,a->z-e->z);
    return d>2.1f && d<42.25f && clearance(a,e,j)>.55f*.55f && visible(p,a->x,a->z,e);
}

// Prefer an open side of the fight with room to stand, away from Jill's
// retreat. Sample several rings to fit the narrow ends of the galley.
static Point2 flank_goal(const Game *g,const Pack *p) {
    const Agent *a=&g->parker,*e=&g->ooze;
    Progress j=g->pos;
    // During a hold move beyond the enemy's shoulder. In open play
    // keep a wider cross angle so Jill can retreat down the middle.
    bool covering=g->stage==CATCHING || g->stage==GRABBED;
    float best=-1000;
    Point2 result={a->x,a->z};
    float vx=e->x-j.x,vz=e->z-j.z;
    float mag=fmaxf(.01f,sqrtf(squared(vx,vz)));
    for (int i=0;i<12;i++) {
        float dx=cosf(i*pi/6),dz=sinf(i*pi/6);
        for (int r=0;r<3;r++) {
            float radius=2.15f+.8f*r;
            Agent b={.x=e->x+radius*dx,.z=e->z+radius*dz};
            float d=squared(b.x-j.x,b.z-j.z);
            if (d<3.25f || !legal(p,(Progress){b.x,b.z,0,6,0},&b.y) ||
                !firing_lane(p,&b,e,j)) continue;
            float along=(vx*dx+vz*dz)/mag;
            float cost=squared(a->x-b.x,a->z-b.z);
            float angle=covering?.81f:.12f;
            float score=5.4f*(1-fabsf(along-angle))-.09f*cost-.42f*fabsf(radius-2.85f);
            if (!visible(p,a->x,a->z,&b)) score-=.85f;
            if (score>best) { best=score; result=(Point2){b.x,b.z}; }
        }
    }
    return result;
}

// Prefer a direct step. Steer around the other actors before giving up
// on a route. If crowded, permit steps that increase the separation.
static bool partner_step(Game *g,const Pack *p,Point2 b) {
    Agent *a=&g->parker,*e=&g->ooze;
    float dx=b.x-a->x,dz=b.z-a->z;
    float j2=squared(a->x-g->pos.x,a->z-g->pos.z);
    float e2=squared(a->x-e->x,a->z-e->z);
    const Point2 dirs[]={{1,0},{.707f,.707f},{.707f,-.707f},{0,1},{0,-1}};
    for (unsigned i=0;i<sizeof dirs/sizeof dirs[0];i++) {
        Agent trial=*a;
        float c=dirs[i].x,s=dirs[i].z;
        approach(p,6,&trial,a->x+dx*c-dz*s,a->z+dz*c+dx*s,.071f,
                 cycle_metres(p,p->partner,MOTION_AIM_WALK));
        if (!trial.moving ||
            squared(trial.x-g->pos.x,trial.z-g->pos.z)<=fminf(j2,.70f*.70f) ||
            squared(trial.x-e->x,trial.z-e->z)<=fminf(e2,.93f*.93f)) continue;
        *a=trial;
        return true;
    }
    return false;
}

enum { AIM_TICKS=18, FOLLOWUP_TICKS=21, SUPPORT_PAUSE=84 };
static void lower_aim(Game *g) {
    g->partner_aim=0;
    if (g->followup) {
        g->followup=false;
        g->support=SUPPORT_PAUSE;
    }
}

static void partner(Game *g,const Pack *p) {
    Agent *a=&g->parker,*e=&g->ooze;
    a->moving=false;
    if (g->partner_recoil) --g->partner_recoil;
    if (g->replanning) --g->replanning;
    if (g->burst_delay) --g->burst_delay;
    g->partner_clear=firing_lane(p,a,e,g->pos);
    bool hold=paired(g->stage);
    bool turn_in=g->stage==CATCHING && g->timer==LATCH_TICKS;
    bool shift=g->stage==RELEASING && g->timer==BREAK_TICKS-42;
    if (turn_in || shift || (!g->replanning && (!g->partner_clear ||
        squared(a->x-g->pos.x,a->z-g->pos.z)<1.8f))) {
        g->flank=flank_goal(g,p);
        g->flanking=true;
        g->replanning=24;
    }
    if (g->flanking && !g->partner_recoil) {
        Point2 b=g->flank;
        if (squared(a->x-b.x,a->z-b.z)<.09f) {
            g->flanking=false;
        } else {
            if (!visible(p,a->x,a->z,&(Agent){.x=b.x,.z=b.z})) {
                b=detour(p,a,(Progress){.x=b.x,.z=b.z,.room=6},true);
            }
            if (!partner_step(g,p,b)) { g->flanking=false; g->replanning=8; }
        }
    }
    if (a->moving) {
        lower_aim(g);
        g->partner_clear=firing_lane(p,a,e,g->pos);
        return;
    }
    float yaw=atan2f(e->x-a->x,a->z-e->z);
    float diff=atan2f(sinf(yaw-a->yaw),cosf(yaw-a->yaw));
    a->yaw+=limit(diff,-.14f,.14f);
    a->yaw=atan2f(sinf(a->yaw),cosf(a->yaw));
    bool recovering=g->stage==RELEASING && g->timer<BREAK_TICKS-42;
    if ((hold && !recovering) || !g->partner_clear || fabsf(diff)>.11f) {
        lower_aim(g);
        return;
    }
    if (g->partner_aim<AIM_TICKS) g->partner_aim++;
    if (hold || g->partner_aim<AIM_TICKS || g->support || g->life<=1) return;

    // Repeated audio pairs are about .70 s apart. Only start a pair while
    // Jill is outside swipe range. Recheck the lane on every tick.
    // Damage and the nonlethal floor are adaptations.
    g->followup=!g->followup && !g->burst_delay && g->stage==PURSUE &&
                squared(g->pos.x-e->x,g->pos.z-e->z)>1.62f*1.62f &&
                squared(a->x-e->x,a->z-e->z)<4.f*4.f;
    if (g->followup) g->burst_delay=180;
    g->life=g->life>2?g->life-2:1;
    g->assisted=true;
    ++g->assists;
    g->support=g->followup?FOLLOWUP_TICKS:SUPPORT_PAUSE;
    g->partner_recoil=SHOT_TICKS;
}
