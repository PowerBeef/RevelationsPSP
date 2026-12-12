#pragma once
#include "game.h"

// The simulation owns phase, including damage and contact frames. Rendering
// may run at another cadence or repeat a pose while the game is paused.
static inline Pose cycle(const Rig *rig,unsigned id,float phase) {
    return (Pose){id,(phase-floorf(phase))*(rig->clips[id].count-1)};
}

static inline Pose animate(const Game *g,const Rig *rig,int role) {
    const Agent *a=role==1?&g->parker:&g->ooze;
    if (role!=1 && paired(g->stage) && !g->fell) return paired_pose(g);
    if (role==2) {
        if (g->stage==WINDUP || g->stage==RECOVER) {
            bool windup=g->stage==WINDUP;
            if (!g->slash) return (Pose){MOTION_REACH,(windup?GRAB_REACH:72)-g->timer};
            // The two arms reach forward at different frames. Map both
            // contacts to the simulation's impact tick and play out recovery.
            unsigned clip=g->overhead?MOTION_OVERHEAD:MOTION_SWIPE;
            float contact=g->overhead?18.f:27.f;
            float end=rig->clips[clip].count-1;
            float frame=windup?contact*(SWIPE_REACH-g->timer)/SWIPE_REACH:
                        contact+(end-contact)*(SWIPE_RECOVERY-g->timer)/SWIPE_RECOVERY;
            return (Pose){clip,frame};
        }
        if (g->stage==STAGGER) return (Pose){MOTION_HIT,2*(FLINCH_TICKS-g->timer)};
        if (g->stage==FALL) return (Pose){MOTION_COLLAPSE,FALL_TICKS-g->timer};
        if (a->moving) return cycle(rig,MOTION_WALK,a->stride);
    } else {
        if (g->stage==REVEAL && (!role || !a->moving))
            return (Pose){MOTION_REVEAL,REVEAL_TICKS-g->timer};
        if (!role) {
            if (g->release>LOCK_FRAMES-SHOT_TICKS)
                return (Pose){MOTION_FIRE,(LOCK_FRAMES-g->release)*21.f/SHOT_TICKS};
            if (g->lock_focus) return cycle(rig,MOTION_BRACE,g->tick/60.f);
            if (g->fell || g->action) return (Pose){MOTION_HIT,g->fell?17:HURT_TICKS-g->action};
            if (g->blade) return (Pose){MOTION_CLOSE,BLADE_TICKS-g->blade};
            if (g->reload && !g->recoil) return (Pose){MOTION_RELOAD,RELOAD_TICKS-g->reload};
            if (g->recoil) return (Pose){MOTION_FIRE,(SHOT_TICKS-g->recoil)*21.f/SHOT_TICKS};
            if (g->raise) return (Pose){MOTION_RAISE,6-g->raise};
            if (fighting(g) && g->focused) {
                if (g->motion>.1f) return cycle(rig,g->gait,g->stride);
                return cycle(rig,MOTION_BRACE,g->tick/60.f);
            }
            if (g->motion>.1f) return cycle(rig,gait_clip(g,false),g->stride);
        } else {
            if (g->partner_recoil) return (Pose){MOTION_FIRE,(SHOT_TICKS-g->partner_recoil)*21.f/SHOT_TICKS};
            if (a->moving) return cycle(rig,fighting(g)?MOTION_AIM_WALK:MOTION_RUN,a->stride);
            if (fighting(g) || g->stage==FALL) {
                if (g->partner_aim && g->partner_aim<7) return (Pose){MOTION_RAISE,g->partner_aim-1};
                if (g->partner_aim || g->partner_clear) return cycle(rig,MOTION_BRACE,g->tick/60.f);
            }
        }
    }
    return cycle(rig,MOTION_IDLE,g->tick/(float)(rig->clips[MOTION_IDLE].count-1));
}

typedef struct {
    Matrix current[MAX_BONES],from[MAX_BONES];
    unsigned tick,clip;
    float frame;
    uint8_t transition;
    bool valid;
} ActorPose;

static inline void evaluate_pose(ActorPose *state,const Game *g,const Pack *p,int role) {
    const Rig *rig=rig_at(p,role==0?p->actor:role==1?p->partner:p->enemy);
    Pose pose=animate(g,rig,role);
    // A hatch fade advances the chain and recoil with locomotion frozen.
    // Reuse a palette only for the same sample of the same clip.
    if (state->valid && state->tick==g->tick && state->clip==pose.id &&
        state->frame==pose.frame) return;
    if (!state->valid || state->tick+1!=g->tick ||
        (!role && g->lock_focus && pose.id!=state->clip) ||
        (!role && (g->focused || g->release) && pose.id==MOTION_FIRE && state->clip!=MOTION_FIRE)) {
        state->transition=0;
    } else if (pose.id!=state->clip || (pose.id==MOTION_CLOSE && pose.frame==0)) {
        for (unsigned i=0;i<rig->bones;i++) state->from[i]=state->current[i];
        state->transition=3;
    }
    state->valid=true;
    state->tick=g->tick;
    state->clip=pose.id;
    state->frame=pose.frame;
    palette(p,rig,pose,state->current);
    if (state->transition) {
        interpolate(state->current,state->current,state->from,rig->bones,state->transition*.25f);
        --state->transition;
    }
}
