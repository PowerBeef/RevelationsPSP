#pragma once
// Flood the walkable component from each actual room entrance. Independently
// intersect every nearby rendered wall triangle with short movements at knee,
// waist and shoulder heights. The collision mesh and draw grid are unrelated.
typedef struct { float y; int state; } Site;
typedef struct { int x,z; } Square;
enum { WALK_SIDE=1024, WALK_MID=WALK_SIDE/2 };
typedef struct {
    Site sites[WALK_SIDE][WALK_SIDE];
    Square queue[WALK_SIDE*WALK_SIDE];
    float spacing,x,z;
    unsigned count;
} WalkGrid;
static Vec vertex_at(const WalkGrid *m,int x,int z) {
    return (Vec){m->x+(x-WALK_MID)*m->spacing,m->sites[z][x].y,m->z+(z-WALK_MID)*m->spacing};
}
static Square nearest(const WalkGrid *m,float x,float z) {
    int col=WALK_MID+lroundf((x-m->x)/m->spacing),row=WALK_MID+lroundf((z-m->z)/m->spacing);
    assert(col>0 && row>0 && col<WALK_SIDE-1 && row<WALK_SIDE-1);
    return (Square){col,row};
}
static bool reached(const WalkGrid *m,float x,float z) {
    Square q=nearest(m,x,z);
    return m->sites[q.z][q.x].state==2;
}
static void walk_component(const Pack *p,unsigned room,WalkGrid *m,float step) {
    const Route *path=routes+room;
    Point2 enter=path->points[0];
    memset(m->sites,0,sizeof m->sites);
    m->spacing=step;
    // Align the lattice to the exact spawn, centered near the chart origin.
    m->x=enter.x+roundf((path->center.x-enter.x)/step)*step;
    m->z=enter.z+roundf((path->center.z-enter.z)/step)*step;
    Square root=nearest(m,enter.x,enter.z);
    Site *seed=&m->sites[root.z][root.x];
    assert(legal(p,(Progress){enter.x,enter.z,0,room,0},&seed->y));
    seed->state=2;
    m->count=1;
    m->queue[0]=root;
    const int dx[]={1,0,-1,0},dz[]={0,1,0,-1};
    for (unsigned i=0;i<m->count;i++) {
        Square q=m->queue[i];
        float y=m->sites[q.z][q.x].y;
        for (unsigned dir=0;dir<4;dir++) {
            int x=q.x+dx[dir],z=q.z+dz[dir];
            assert(x>0 && z>0 && x<WALK_SIDE-1 && z<WALK_SIDE-1);
            Site *t=&m->sites[z][x];
            if (!t->state) {
                Vec v=vertex_at(m,x,z);
                t->state=legal(p,(Progress){v.x,v.z,0,room,0},&t->y)?1:-1;
            }
            if (t->state==1 && fabsf(t->y-y)<.36f) {
                t->state=2;
                m->queue[m->count++]=(Square){x,z};
            }
        }
    }
    for (unsigned k=0;k<path->count;k++) assert(reached(m,path->points[k].x,path->points[k].z));
    for (unsigned k=0;k<DOOR_COUNT;k++) {
        Progress to=doors[k].landing;
        if (to.room==room) assert(reached(m,to.x,to.z));
    }
}
static unsigned walk_obstacles(const Pack *p,unsigned room,const WalkGrid *m,bool verbose) {
    const Scene *s=area(p,room);
    const float padding=.12f;
    Point2 origin=light_bank(p,s)->origin;
    unsigned conflicts=0;
    for (unsigned i=0;i<s->count;i++) {
        const Batch *b=&s->batch[i];
        if (b->max_level&(1<<12)) continue; // distant sky
        typedef struct { float u,v; unsigned color; Vec point; } Surface;
        const Surface *v=(const Surface *)(bytes(p)+b->vertices);
        const uint16_t *idx=(const uint16_t *)(bytes(p)+b->indices)+b->first;
        for (unsigned j=0;j<b->ni;j+=3) {
            Vec a=v[idx[j]].point,b1=v[idx[j+1]].point,c=v[idx[j+2]].point;
            // Compare against world-space navigation independently of the
            // renderer. The wall-free control must still detect crossings.
            a.x+=origin.x;  a.z+=origin.z;
            b1.x+=origin.x; b1.z+=origin.z;
            c.x+=origin.x;  c.z+=origin.z;
            Vec normal=cross3(sub(b1,a),sub(c,a));
            float wall=sqrtf(squared(normal.x,normal.z));
            if (wall<.000001f || fabsf(normal.y)>.7f*wall) continue;
            float bottom=fminf(a.y,fminf(b1.y,c.y)),top=fmaxf(a.y,fmaxf(b1.y,c.y));
            int x0=WALK_MID+floorf((fminf(a.x,fminf(b1.x,c.x))-padding-m->x)/m->spacing);
            int x1=WALK_MID+ceilf((fmaxf(a.x,fmaxf(b1.x,c.x))+padding-m->x)/m->spacing);
            int z0=WALK_MID+floorf((fminf(a.z,fminf(b1.z,c.z))-padding-m->z)/m->spacing);
            int z1=WALK_MID+ceilf((fmaxf(a.z,fmaxf(b1.z,c.z))+padding-m->z)/m->spacing);
            for (int z=z0<1?1:z0;z<=z1 && z<WALK_SIDE-1;z++)
                for (int x=x0<1?1:x0;x<=x1 && x<WALK_SIDE-1;x++) {
                    if (m->sites[z][x].state!=2) continue;
                    Vec center=vertex_at(m,x,z);
                    if (center.y+1.82f<bottom || center.y+.08f>top) continue;
                    for (int axis=0;axis<2;axis++) {
                        int col=x+axis,row=z+1-axis;
                        Vec step=sub(vertex_at(m,col,row),center);
                        bool next=m->sites[row][col].state==2 && fabsf(step.y)<.36f;
                        Vec span={axis*padding,0,(1-axis)*padding};
                        for (int level=0;level<3;level++) {
                            Vec from=center;
                            from.y+=.45f+.50f*level;
                            Vec edge=sub(from,span);
                            if ((next && crosses(from,step,a,b1,c)) ||
                                crosses(edge,(Vec){2*span.x,0,2*span.z},a,b1,c)) {
                                if (verbose && !conflicts)
                                    fprintf(stderr,"Insufficient clearance in room %u at %.3f %.3f %.3f, batch %u\n",
                                            room,from.x,from.y,from.z,i);
                                ++conflicts;
                            }
                        }
                    }
                }
        }
    }
    return conflicts;
}
static void check_walkable(Pack *p) {
    WalkGrid *m=malloc(sizeof *m);
    assert(m);
    unsigned total=0,control=0;
    for (unsigned room=0;room<7;room++) {
        for (int n=0;n<2;n++) {
            walk_component(p,room,m,n?.0375f:.05f);
            assert(!walk_obstacles(p,room,m,true));
            total+=m->count;
        }
        // Negative control in the host copy only. The same render geometry
        // must catch crossings after we detach the wall index in each room.
        uint16_t *idx=(uint16_t *)((uint8_t *)p+area(p,room)->bins);
        uint16_t before[257];
        memcpy(before,idx,sizeof before);
        for (int k=0;k<257;k++) idx[k]=257;
        walk_component(p,room,m,.05f);
        unsigned hits=walk_obstacles(p,room,m,false);
        assert(hits>0);
        control+=hits;
        memcpy(idx,before,sizeof before);
    }
    free(m);
    assert(total>600000);
    printf("%u reachable samples clear, %u overlaps detected in wall-free controls\n",total,control);
}
