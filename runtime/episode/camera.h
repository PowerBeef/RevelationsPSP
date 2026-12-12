#pragma once
#include "game.h"

typedef struct { Vec eye, focus, up; float tight, distance; bool first_person; } Camera;

static bool camera_clear(const Game *g,const Pack *p,float x,float y,float z) {
    // The collision mesh has openings at hatches even when the panel is shut.
    for (unsigned i=0;i<DOOR_COUNT;i++) {
        const Door *d=doors+i;
        if (d->room!=g->pos.room) continue;
        float a=fabsf(x-d->x),b=fabsf(z-d->z);
        if (d->side?(a<.46f && b<.95f):(b<.46f && a<.95f)) return false;
    }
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

// Swing around the shoulder when a solid counter would push the camera into
// the grapple. Sweep every alternative from the player, including at corners.
static Camera camera(const Game *g,const Pack *p,float head,float foe) {
    Progress pos=g->pos;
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
    float reach=battle?1.14f:pos.room==0?1.09f:1.4f;
    float lateral=battle?.57f:.355f;
    float height=1.45f,framing=1.22f;
    float impact=0;
    // When the struggle fails both bodies move below the normal shoulder
    // frame. Lift the eye and look down at their shared floor position.
    float low=(grip && (g->stage==DYING || g->stage==LOST))?
              limit((paired_pose(g).frame-25)/14.f,0,1):0;
    if (grip) {
        reach+=(.84f-reach)*tight;
        lateral+=(-.62f-lateral)*tight;
        height+=(fmaxf(.69f,head+.18f)-height)*tight;
        framing+=((.45f*head+.55f*foe)-framing)*tight;
        if (g->stage==RELEASING) {
            float t=BREAK_TICKS-g->timer;
            impact=limit((t-9)/18,0,1)*limit((64-t)/25,0,1);
            reach-=.31f*impact;
            lateral+=.44f*impact;
            framing+=.03f*impact;
            height-=.25f*impact;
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
    if (battle && distance<reach-.08f) {
        // Find a clear arc, preferring the current shoulder. Only switch sides
        // when this side cannot provide enough space to show both actors.
        float best=distance;
        for (int side=0;side<2 && best<.80f;side++) {
            float sign=(lateral<0?-1.f:1.f)*(side?-1.f:1.f);
            for (int k=1;k<=7;k++) {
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
    distance=fmaxf(.12f,distance);
    Vec eye={pos.x+distance*vx,height+.108f*distance,pos.z+distance*vz};
    Vec focus={pos.x+dx*3-.42f*dz,g->y+.94f,pos.z+dz*3+.42f*dx};
    if (battle) {
        float fraction=1-.5f*fmaxf(fmaxf(tight,impact*.63f),fminf(1,offset));
        range=fmaxf(.28f,range*fraction);
        range+=(-.15f-range)*low;
        focus=(Vec){pos.x+dx*range,g->y+framing,pos.z+dz*range};
    }
    float phase=g->stage==GRABBED?(float)(GRAB_TICKS-g->timer):0;
    float roll=tight*.245f*sinf(phase*.102f)+.14f*low;
    Vec up={-dz*roll,1,dx*roll};
    return (Camera){eye,focus,up,tight,distance,false};
}
