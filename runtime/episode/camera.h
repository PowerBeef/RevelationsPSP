#pragma once
#include "game.h"

typedef struct { Vec eye, focus, up; float tight, distance; bool first_person; } Camera;

static bool camera_clear(const Game *g,const Pack *p,float x,float y,float z) {
    if (inside_panel(g->pos.room,x,z)) return false;
    return !blocked(p,area(p,g->pos.room),x,z,y-.33f,y+.18f,.20f);
}

static float boom(const Game *g,const Pack *p,float vx,float vz,float height,float reach) {
    float clear=0;
    for (float d=.09f;d<reach+.0599f;d+=.06f) {
        float s=fminf(d,reach);
        if (!camera_clear(g,p,g->pos.x+vx*s,height+.108f*s,g->pos.z+vz*s)) break;
        clear=s;
    }
    return clear;
}

static inline float camera_curve(float t) {
    t=limit(t,0,1);
    return t*t*(3-2*t);
}

// Frame the actual opening hinge when approaching from the exposed deck.
// The zoom belongs to the view. It never changes the trigger or facing test.
static inline float hatch_frame(Progress pos) {
    if (pos.room) return 0;
    float x=doors[0].x-pos.x,z=doors[0].z-pos.z;
    float d=sqrtf(squared(x,z));
    if (d<.01f || d>3.4f) return 0;
    float facing=(sinf(pos.yaw)*x-cosf(pos.yaw)*z)/d;
    return camera_curve((3.4f-d)/1.95f)*camera_curve((facing-.32f)/.48f);
}
static inline float camera_fov(const Game *g,Camera view) {
    if (g->stage==REVEAL) return 39;
    if (view.first_person) return 38;
    if (g->stage!=QUIET && g->stage!=CLEAR) return 48-9*view.tight;
    return g->pos.room==0?49-18*hatch_frame(g->pos):g->pos.room==4?52:49;
}

// Swing around the shoulder when a solid counter would push the camera into
// the grapple. Sweep every alternative from the player, including at corners.
static Camera camera(const Game *g,const Pack *p,float head,float foe) {
    Progress pos=g->pos;
    if (g->stage==REVEAL) {
        // Fill the top screen with the 1.2 m grate, looking from above
        // the hinge. A slight tilt keeps the horizontal frustum defined.
        const Prop *v=&inspection(p)->cover;
        float x=v->x-.025f,z=v->z+.65f;
        return (Camera){{x,v->y+1.553f,z+.226f},{x,v->y-.015f,z},
                        {-.268f,0,-.963f},0,0,true};
    }
    if (g->lock_focus && near_door(pos)==0) {
        const Prop *lock=(const Prop *)(bytes(p)+p->props)+6;
        Vec eye={pos.x,g->y+1.45f,pos.z};
        Vec aim={lock->x-.026f,lock->y+1.11f,lock->z+.06f};
        // Back off before the chain cuts through the hands. Preserve the
        // player's physical location, facing and line of interaction.
        float dx=eye.x-aim.x,dz=eye.z-aim.z;
        float len=sqrtf(squared(dx,dz));
        if (len>.01f && len<1.13f) {
            float d=boom(g,p,dx/len,dz/len,eye.y,1.13f-len);
            eye.x+=dx*d/len; eye.z+=dz*d/len;
            len+=d;
        }
        if (len>.01f) return (Camera){eye,aim,{0,1,0},0,len,true};
    }
    bool battle=g->stage!=QUIET && g->stage!=CLEAR;
    bool grip=paired(g->stage) && !g->fell;
    float tight=0;
    if (grip) {
        tight=g->stage==CATCHING?limit(1.f-g->timer/14.f,0,1):
              g->stage==RELEASING?limit(1.f-(BREAK_TICKS-g->timer)/29.f,0,1):1.f;
    }
    float dx=sinf(pos.yaw),dz=-cosf(pos.yaw);
    float range=battle?sqrtf(squared(g->ooze.x-pos.x,g->ooze.z-pos.z)):0;
    // Close combat stays over the shoulder. Focused ranged fire uses the
    // animated hands from the same model in a first-person framing.
    if (battle && g->focused && g->recoil && !grip && !g->action && range>1.6f) {
        Vec eye={pos.x+.135f*dx-.17f*dz,g->y+1.436f,pos.z+.135f*dz+.17f*dx};
        Vec target={pos.x+dx*range,g->y+1.32f,pos.z+dz*range};
        if (camera_clear(g,p,eye.x,eye.y,eye.z))
            return (Camera){eye,target,{0,1,0},0,0,true};
    }
    float gate=hatch_frame(pos);
    // Start close on the exposed deck. Pull back and narrow the angle on
    // the approach so the stencil clears the player's head at the prompt.
    float deck=pos.room==0?1.f-gate:0;
    float reach=battle?1.14f:pos.room==0?.94f+.66f*gate:1.33f;
    float lateral=battle?.57f:pos.room==0?.355f+.018f*gate:pos.room==4?.35f:.319f;
    float height=1.45f+.075f*gate-.035f*deck,framing=1.22f;
    float impact=0;
    // When the struggle fails both bodies move below the normal shoulder
    // frame. Lift the eye and look down at their shared floor position.
    float low=(grip && (g->stage==DYING || g->stage==LOST))?
              limit((paired_pose(g).frame-25)/14.f,0,1):0;
    float age=g->stage==CATCHING?-(float)g->timer:
              g->stage==GRABBED?(float)(GRAB_TICKS-g->timer):
              g->stage==RELEASING?(float)(g->late_escape?LATE_RELEASE:EARLY_RELEASE):GRAB_TICKS;
    float contact=1-camera_curve((age-3)/35);
    float pull=camera_curve((age-6)/31)*(1-camera_curve((age-57)/41));
    float sink=camera_curve((age-100)/34)*(1-camera_curve((age-153)/43));
    if (grip) {
        // Keep the attacker's arm in the foreground at contact, move around
        // the pair during the struggle, then center both heads on release.
        float shoulder=-.16f+1.11f*contact-.58f*pull-.07f*sink;
        reach+=(.89f-.19f*contact-.11f*pull+.04f*sink-reach)*tight;
        lateral+=(shoulder-lateral)*tight;
        height+=(fmaxf(.69f,head+.13f-.21f*contact-.18f*sink)-height)*tight;
        framing+=((.45f*head+.55f*foe)-.08f*contact-.058f*pull-.05f*sink-framing)*tight;
        if (g->stage==RELEASING) {
            float t=BREAK_TICKS-g->timer;
            impact=limit((t-9)/18,0,1)*limit((64-t)/25,0,1);
            reach-=.20f*impact;
            lateral-=.04f*impact;
            framing+=.18f*impact;
            height-=.14f*impact;
        }
    }
    reach+=(1.27f-reach)*low;
    height+=(1.82f-height)*low;
    lateral+=(.53f-lateral)*low;
    framing+=(.42f-framing)*low;
    height+=g->y;
    float vx=-dx-lateral*dz,vz=-dz+lateral*dx;
    float distance=boom(g,p,vx,vz,height,reach);
    float offset=0;
    if ((battle && distance<reach-.08f) || (!battle && distance<.67f)) {
        // Find a clear arc, preferring the current shoulder. Only switch sides
        // when this side cannot provide enough space to show both actors.
        float best=distance;
        for (int side=0;side<2 && best<.80f;side++) {
            float sign=(lateral<0?-1.f:1.f)*(side?-1.f:1.f);
            for (int k=1;k<=(battle?7:5);k++) {
                float a=k*.235f*sign;
                float x=-dx-lateral*dz,z=-dz+lateral*dx;
                float u=x*cosf(a)+z*sinf(a),v=z*cosf(a)-x*sinf(a);
                float d=boom(g,p,u,v,height,reach);
                float score=d-.032f*k;
                if (score>best) {
                    vx=u; vz=v; distance=d; best=score; offset=fabsf(a);
                }
                if (d>=reach-.01f) break;
            }
        }
    }
    // Preserve the last tested point, including a zero-length boom.
    // An invented minimum reach can place the eye inside a closed door.
    Vec eye={pos.x+distance*vx,height+.108f*distance,pos.z+distance*vz};
    float lead=.42f-.175f*gate;
    // Low passages have overhead ducts. Keep the destination visible
    // over the shoulder while leaving the input and collision ray alone.
    float rise=pos.room==2?.19f:pos.room==1 || pos.room==3?.095f:pos.room==6?-.10f:0;
    Vec focus={pos.x+dx*3-lead*dz,g->y+.94f-.011f*gate-.083f*deck+rise,pos.z+dz*3+lead*dx};
    if (battle) {
        float fraction=1-.5f*fmaxf(fmaxf(tight,impact*.63f),fminf(1,offset));
        range=fmaxf(.28f,range*fraction);
        range+=(-.15f-range)*low;
        focus=(Vec){pos.x+dx*range,g->y+framing,pos.z+dz*range};
    }
    float roll=tight*(-.18f*contact+.245f*sinf(age*.102f)*pull-.14f*sink)+.14f*low;
    Vec up={-dz*roll,1,dx*roll};
    return (Camera){eye,focus,up,tight,distance,false};
}

typedef struct {
    Camera view;
    Progress pos;
    unsigned tick;
    bool valid;
} CameraTrack;

// Track shoulder switches on simulation ticks. Normal steering follows the
// stick immediately. A quick turn, respawn, new room or aim cut is instant.
// Sweep even the interpolated arm so interpolation cannot cross a wall.
static inline Camera camera_tick(CameraTrack *track,const Game *g,const Pack *p,float head,float foe) {
    Progress pos=g->pos,prev=track->pos;
    bool same=track->valid && pos.room==prev.room;
    Camera old=track->view;
    if (same && track->tick==g->tick && pos.x==prev.x && pos.z==prev.z && pos.yaw==prev.yaw)
        return old;
    Camera view=camera(g,p,head,foe);
    if (same && track->tick+1==g->tick && !view.first_person && !old.first_person &&
        squared(pos.x-prev.x,pos.z-prev.z)<.25f && cosf(pos.yaw-prev.yaw)>.70f) {
        float x=view.eye.x-old.eye.x,z=view.eye.z-old.eye.z;
        float d2=squared(x,z);
        if (d2>.24f*.24f) {
            float t=.24f/sqrtf(d2);
            float height=view.eye.y-.108f*view.distance;
            float u=old.eye.x-pos.x+x*t,v=old.eye.z-pos.z+z*t;
            float reach=fminf(old.distance+(view.distance-old.distance)*t,sqrtf(squared(u,v)));
            if (reach>.01f) {
                float distance=boom(g,p,u/reach,v/reach,height,reach);
                // A sweeping arc can encounter a pillar halfway between two
                // clear shoulders. Retract along the previous arm first.
                if (distance<reach-.13f && old.distance>.24f) {
                    float ox=old.eye.x-pos.x,oz=old.eye.z-pos.z;
                    float radius=sqrtf(squared(ox,oz));
                    if (radius>.26f) {
                        float shortened=old.distance*(1-.24f/radius);
                        float back=boom(g,p,ox/old.distance,oz/old.distance,height,shortened);
                        if (back>distance) {
                            u=ox; v=oz;
                            reach=old.distance;
                            distance=back;
                        }
                    }
                }
                view.eye=(Vec){pos.x+u*(distance/reach),height+.108f*distance,pos.z+v*(distance/reach)};
                view.distance=distance;
            }
        }
    }
    *track=(CameraTrack){view,pos,g->tick,true};
    return view;
}
