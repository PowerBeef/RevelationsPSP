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
    typedef struct { float u,v; unsigned color; Vec at; } DrawVertex;
    for (unsigned i=0;i<s->count;i++) {
        const Batch *b=s->batch+i;
        if (squared(b->x-from.x,b->z-from.z)>(b->radius+.2f)*(b->radius+.2f)) continue;
        const DrawVertex *vertices=(const DrawVertex *)(bytes(p)+b->vertices);
        const uint16_t *ids=(const uint16_t *)(bytes(p)+b->indices);
        for (unsigned k=0;k<b->ni;k+=3) {
            Vec a=vertices[ids[k]].at, b1=vertices[ids[k+1]].at, c=vertices[ids[k+2]].at;
            for (int level=0;level<3;level++) {
                Vec anchor=from;
                anchor.y+=.45f+.5f*level;
                if (crosses(anchor,delta,a,b1,c)) {
                    fprintf(stderr,"Mesh crossing in room %u at %.2f %.2f %.2f\n",
                        g->pos.room,anchor.x,anchor.y,anchor.z);
                    abort();
                }
            }
        }
    }
}

static void check_walls(const Pack *p) {
    float y;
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
