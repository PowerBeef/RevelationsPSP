#pragma once
#include "visibility.h"

// Build one conservative bind-space box per joint. The player is always near
// the camera. Only the partner and enemy need this test. Every outfit, item
// and weighted seam is included even if a particular pose hides that part.
typedef struct { Bounds joint[MAX_BONES]; unsigned mask; } ActorBounds;
static ActorBounds actor_bounds[2];
static void enclose(ActorBounds *b,unsigned joint,Vec v) {
    Bounds *a=b->joint+joint;
    if (!(b->mask&(1u<<joint))) {
        *a=(Bounds){v,v};
        b->mask|=1u<<joint;
        return;
    }
    if (v.x<a->lo.x) a->lo.x=v.x;
    if (v.y<a->lo.y) a->lo.y=v.y;
    if (v.z<a->lo.z) a->lo.z=v.z;
    if (v.x>a->hi.x) a->hi.x=v.x;
    if (v.y>a->hi.y) a->hi.y=v.y;
    if (v.z>a->hi.z) a->hi.z=v.z;
}
static void prepare_actor_bounds(const Pack *p) {
    for (unsigned i=0;i<2;i++) {
        ActorBounds *b=actor_bounds+i;
        b->mask=0;
        const Scene *s=(const Scene *)(bytes(p)+(i?p->enemy:p->partner));
        for (unsigned j=0;j<s->count;j++) {
            const Batch *part=s->batch+j;
            const BindVertex *v=(const BindVertex *)(bytes(p)+part->vertices);
            for (unsigned k=0;k<part->nv;k++,v++) {
                enclose(b,v->a,v->pos);
                enclose(b,v->b,v->pos);
                if (v->c!=PAIR_JOINT) {
                    enclose(b,v->c,v->pos);
                    if (v->weights[3]) enclose(b,v->d,v->pos);
                }
            }
        }
    }
}

// Test the support point of each box against a single plane pulled back
// through each current pose matrix. All weights are nonnegative and sum to
// one, so a blended position remains inside their convex hull.
static inline bool actor_outside(const ActorBounds *bounds,const Matrix *pose,
                                 Agent a,const Plane *plane,float c,float s) {
    Vec n=plane->normal;
    float bias=plane->bias+n.x*a.x+n.y*a.y+n.z*a.z;
    Vec q={-c*n.x-s*n.z,n.y,s*n.x-c*n.z};
    for (unsigned mask=bounds->mask;mask;mask&=mask-1) {
        unsigned j=__builtin_ctz(mask);
        const float (*m)[4]=pose[j].a;
#define DOT_COLUMN(k) (q.x*m[0][k]+q.y*m[1][k]+q.z*m[2][k])
        Plane local={{DOT_COLUMN(0),DOT_COLUMN(1),DOT_COLUMN(2)},bias+DOT_COLUMN(3)};
#undef DOT_COLUMN
        if (extreme(&local,bounds->joint+j,true)>=-.06f) return false;
    }
    return bounds->mask!=0;
}

static inline bool actor_visible(const ViewVolume *view,unsigned role,const Matrix *pose,Agent a) {
    // Whole actors may only be rejected at the near or side planes. Fog
    // distance is specific to the room mesh. Test it separately there.
    const ActorBounds *b=actor_bounds+role-1;
    float c=0,s=0;
    bool basis=false;
    for (unsigned i=0;i<6;i++) {
        if (i==1) continue;
        const Plane *p=view->planes+i;
        Vec n=p->normal;
        if (p->bias+n.x*a.x+n.y*(a.y+1)+n.z*a.z>=0) continue;
        if (!basis) { c=cosf(a.yaw); s=sinf(a.yaw); basis=true; }
        if (actor_outside(b,pose,a,p,c,s)) {
#ifdef CONFIRM_BOUNDS
            confirm_hidden(role,pose,a,p);
#endif
#ifdef FULL_WORLD
            return true;
#else
            MEASURE(++sample.actors_culled);
            return false;
#endif
        }
    }
    return true;
}
