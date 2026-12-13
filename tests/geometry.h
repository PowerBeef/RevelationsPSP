#include "../runtime/episode/camera.h"

// Sweep actual wall and hatch boundaries in both directions. First-person
// aiming and intentional 180-degree turns are separate cuts.
static void check_orbits(const Pack *p) {
    unsigned inspected=0;
    float longest=0;
    for (unsigned room=0;room<7;room++) {
        Route path=routes[room];
        for (unsigned i=0;i<path.count;i++) {
            Point2 a=path.points[i];
            for (int x=-4;x<=4;x++) for (int z=-4;z<=4;z++) {
                Game g;
                if (!place(&g,p,(Progress){a.x+x*.2f,a.z+z*.2f,0,room,0})) continue;
                assert(camera_clear(&g,p,g.pos.x,g.y+1.45f,g.pos.z));
                for (int dir=-1;dir<=1;dir+=2) {
                    CameraTrack track={0};
                    Vec last={0};
                    for (int j=-36;j<=36;j++) {
                        ++g.tick;
                        g.pos.yaw=dir*j*pi/36;
                        Camera c=camera_tick(&track,&g,p,1.53f,1.76f);
                        assert(!c.first_person && camera_clear(&g,p,c.eye.x,c.eye.y,c.eye.z));
                        if (j!=-36) {
                            float step=sqrtf(squared(last.x-c.eye.x,last.z-c.eye.z));
                            assert(step<.4f);
                            longest=fmaxf(step,longest);
                        }
                        last=c.eye;
                        ++inspected;
                    }
                }
            }
        }
    }
    assert(inspected>400000);
    unsigned focused=0;
    for (int x=-32;x<=32;x++) for (int z=8;z<=32;z++) {
        Game g;
        if (!place(&g,p,(Progress){doors[0].x+x*.05f,doors[0].z+z*.05f,
                                   atan2f(-x,z),0,0}) || near_door(g.pos)!=0) continue;
        advance(&g,p,(Command){.focus=true});
        Camera view=camera(&g,p,1.5f,0);
        assert(g.lock_focus && view.first_person && view.distance>0);
        assert(camera_clear(&g,p,view.eye.x,view.eye.y,view.eye.z));
        ++focused;
    }
    assert(focused>150);
    printf("%u assisted hatch camera views clear\n",focused);
    printf("%u wall and hatch camera views clear, largest orbit step %.3f m\n",inspected,longest);
}

// Independently test the route against rendered faces, including those that
// never made it into the simplified or supplemental collision data.
static Vec sub(Vec a,Vec b) { return (Vec){a.x-b.x,a.y-b.y,a.z-b.z}; }
static Vec cross3(Vec a,Vec b) {
    return (Vec){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
static float dot3(Vec a,Vec b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static bool crosses(Vec from,Vec delta,Vec a,Vec b,Vec c) {
    Vec ab=sub(b,a),ac=sub(c,a),h=cross3(delta,ac);
    float det=dot3(ab,h);
    if (fabsf(det)<.000001f) return false;
    Vec s=sub(from,a),q=cross3(s,ab);
    float u=dot3(s,h)/det,v=dot3(delta,q)/det,t=dot3(ac,q)/det;
    return u>=0 && v>=0 && u+v<=1 && t>=0 && t<=1;
}
static void check_step(const Pack *p,Vec from,const Game *g) {
    Vec delta=sub((Vec){g->pos.x,g->y,g->pos.z},from);
    if (g->pos.room<3 || squared(delta.x,delta.z)<.000001f) return;
    const Scene *s=area(p,g->pos.room);
    Point2 origin=light_bank(p,s)->origin;
    from.x-=origin.x; from.z-=origin.z;
    typedef struct { float u,v; unsigned color; Vec at; } DrawVertex;
    for (unsigned i=0;i<s->count;i++) {
        const Batch *b=s->batch+i;
        const Bounds *box=(const Bounds *)(bytes(p)+b->bounds);
        if (from.x<box->lo.x-.2f || from.x>box->hi.x+.2f ||
            from.z<box->lo.z-.2f || from.z>box->hi.z+.2f) continue;
        const DrawVertex *vertices=(const DrawVertex *)(bytes(p)+b->vertices);
        const uint16_t *ids=(const uint16_t *)(bytes(p)+b->indices)+b->first;
        for (unsigned k=0;k<b->ni;k+=3) {
            Vec a=vertices[ids[k]].at, b1=vertices[ids[k+1]].at, c=vertices[ids[k+2]].at;
            for (int level=0;level<3;level++) {
                Vec anchor=from;
                anchor.y+=.45f+.5f*level;
                if (crosses(anchor,delta,a,b1,c)) {
                    fprintf(stderr,"Mesh crossing in room %u at %.2f %.2f %.2f\n",
                        g->pos.room,anchor.x+origin.x,anchor.y,anchor.z+origin.z);
                    abort();
                }
            }
        }
    }
}

static void check_chain(const Pack *p,const Batch *chain) {
    const LockClip *clip=lock_clip(p);
    unsigned blended=0,roots[2]={0};
    for (unsigned frame=0;frame<LOCK_FRAMES;frame++) {
        unsigned index=0;
        float low=10,high=-10;
        for (unsigned part=0;part<2;part++) {
            typedef struct { float u,v; unsigned color; Vec point; } Payload;
            const Payload *src=(const Payload *)(bytes(p)+chain[part].vertices);
            for (unsigned i=0;i<chain[part].nv;i++,index++) {
                LinkWeight w=clip->links[index];
                Vec q=link_position(clip->matrix[frame],w,src[i].point);
                assert(fabsf(q.x)<1.10f && fabsf(q.z)<.65f && q.y<1.60f);
                // Check the raw source dip independently from its local
                // receiver. Keep the lock and links clear of the 30 cm step.
                if (frame==28 && index==311) assert(fabsf(q.y+.17030825f)<.00001f);
                else assert(q.y>-.16f);
                assert(link_clearance(q.y)>.005f);
                if (q.y>=.035f) assert(link_clearance(q.y)==q.y);
                if (!frame) {
                    blended+=w.wb!=0;
                    roots[0]+=w.a==0;
                    roots[1]+=w.a==12;
                }
                low=fminf(low,q.y);
                high=fmaxf(high,q.y);
            }
        }
        assert(index==LOCK_VERTICES);
        if (frame==0) assert(low>.38f && high>1.53f);
        if (frame==12) assert(low<0 && high>1.f && high<1.2f);
        if (frame==40) assert(high<.15f);
    }
    assert(roots[0]==48 && roots[1]==194 && blended==31);
}

static void check_walls(const Pack *p) {
    float y;
    // Raised trim on the boarding deck previously intersected the upper body.
    assert(!legal(p,(Progress){-1.90f,168.84f,0,0,0},&y));
    // The original route incorrectly let Jill pass through this lower bulkhead
    // and emerge on the far side of the dining room doorway.
    assert(!legal(p,(Progress){-13.93f,110.95f,0,4,0},&y));
    assert(!legal(p,(Progress){-4.18f,123.12f,0,4,0},&y));
    for (unsigned room=0;room<7;room++) {
        const Scene *s=area(p,room);
        const Wall *w=walls(p,s);
        assert(s->chart_count<=s->nw && (room<3 || s->nw>s->chart_count));
        for (unsigned i=0;i<s->nw;i++) {
            for (int j=0;j<=10;j++) {
                float x=w[i].x+(w[i].x2-w[i].x)*j/10.f;
                float z=w[i].z+(w[i].z2-w[i].z)*j/10.f;
                assert(blocked(p,s,x,z,w[i].bottom,w[i].top,.01f));
            }
        }
    }
}
