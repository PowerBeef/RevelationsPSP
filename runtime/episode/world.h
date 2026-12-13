#pragma once
// All submitted pointers remain valid through the frame fence. Only triangles
// at risk of exceeding GE XY limits use the replacement buffer.
static unsigned submitted;

// Both gallery programs must compile the same transform and draw code.
// Select the reference at run time to keep compiler layout out of the A/B.
static inline bool include_rejected(void) {
#ifdef GALLERY
    enum { CULLED=1, COMPLETE=2 };
#ifdef FULL_WORLD
    static volatile unsigned mode=COMPLETE;
#else
    static volatile unsigned mode=CULLED;
#endif
    return mode==COMPLETE;
#else
    return false;
#endif
}
static struct {
    unsigned tested, replaced, emitted, used, restarts;
    Vertex vertices[4096] __attribute__((aligned(64)));
} patches;
enum { WORLD_FLAGS=GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D };
static void indexed_run(const Vertex *v,const uint16_t *idx,unsigned start,unsigned end) {
    if (start==end) return;
    submitted+=(end-start)/3;
    MEASURE(++sample.world_draws);
    sceGumDrawArray(GU_TRIANGLES,WORLD_FLAGS|GU_INDEX_16BIT,end-start,idx+start,v);
}
static void patch_run(unsigned start) {
    unsigned n=patches.used-start;
    if (!n) return;
    submitted+=n/3;
    MEASURE(++sample.world_draws);
    sceKernelDcacheWritebackRange(patches.vertices+start,n*sizeof(Vertex));
    sceGumDrawArray(GU_TRIANGLES,WORLD_FLAGS,n,NULL,patches.vertices+start);
    // The next write must start on a fresh 64-byte cache line.
    patches.used=(patches.used+7)&~7u;
}
enum { SOLID_LAYER, SKY_LAYER, DECAL_LAYER };
static bool has_decals(const Scene *s) {
    return s && s->count && (s->batch[s->count-1].max_level&WORLD_DECAL);
}
static void world_cells(const Pack *p,const Scene *s,const ViewVolume *view,int pass) {
    bool sky=pass==SKY_LAYER;
    const bool full=include_rejected();
    unsigned last=0,k=0;
    if (pass==DECAL_LAYER) {
        k=s->count;
        while (k && (s->batch[k-1].max_level&WORLD_DECAL)) --k;
    }
    while (k<s->count) {
        const Batch *b=s->batch+k;
        if (pass!=DECAL_LAYER && (b->max_level&WORLD_DECAL)) break;
        if (!!(b->max_level&WORLD_SKY)!=sky) {
            if (sky) break;
            ++k;
            continue;
        }
        unsigned index_buffer=b->indices;
        const uint16_t *ids=NULL;
        const Vertex *src=NULL;
        unsigned start=0,end=0,first_patch=patches.used;
        bool was_hidden=false;
        // The converter groups each vertex/index buffer by material, then
        // by cell. Join visible neighbors while respecting GE's 16-bit count.
        do {
            b=s->batch+k++;
            int kind=visibility(view,(const Bounds *)(bytes(p)+b->bounds));
            // Submit every rejected span in the full reference, in its
            // original order. Preserve the visible draw boundaries so the
            // accelerated renderer samples the same mip gradients.
            bool hidden=kind==HIDDEN_CELL;
            if (full && src && was_hidden!=hidden) {
                indexed_run(src,ids,start,end);
                start=end=0;
            }
            was_hidden=hidden;
            if (hidden && !full) continue;
            if (!src) {
#ifdef SMALL_MAPS
                // A/B the original world map limit with identical meshes,
                // storage traffic and actors. Leave portals at their own LOD.
                if ((b->w>256 || b->h>256) && (b->max_level&255) && !(b->max_level&WORLD_INDEXED)) {
                    Batch small=*b;
                    small.tex+=2*b->w*b->h;
                    small.w>>=1; small.h>>=1;
                    --small.max_level;
                    bind_map(p,&small,&last);
                } else
#endif
                bind_map(p,b,&last);
                src=(const Vertex *)resource(p,b->vertices);
                ids=(const uint16_t *)resource(p,b->indices);
            }
            unsigned limit=b->first+b->ni;
            if (end!=b->first || limit-start>65535) {
                indexed_run(src,ids,start,end);
                start=b->first;
            }
#ifndef NO_RANGE_CLIP
            if (kind==RANGE_CELL) {
#ifdef PROFILE
                unsigned begin=now_us();
#endif
                patches.tested+=b->ni/3;
                for (unsigned j=b->first;j<limit;j+=3) {
                    if (patches.used+MAX_PATCH>sizeof patches.vertices/sizeof(Vertex)) {
                        // Flush before recycling, without dropping the cell
                        // or redrawing an already-submitted triangle.
                        indexed_run(src,ids,start,j);
                        start=j;
                        patch_run(first_patch);
                        finish_scene();
                        sceGuSync(0,0);
                        sceGuStart(GU_DIRECT,list);
                        patches.used=first_patch=0;
                        patches.restarts++;
                    }
                    unsigned n=range_patch(view,src,ids+j,patches.vertices+patches.used);
                    if (!n) continue;
                    indexed_run(src,ids,start,j);
                    start=j+3;
                    patches.replaced++;
                    patches.emitted+=n;
                    patches.used+=n;
                }
                MEASURE(sample.clip_us+=now_us()-begin);
            }
#endif
            end=limit;
        } while (k<s->count && s->batch[k].indices==index_buffer);
        indexed_run(src,ids,start,end);
        patch_run(first_patch);
    }
}

// One view matrix per frame. The opening-door pass can include a second
// room, whose static meshes use their own origin. Move only that pass.
static void draw_world(const Pack *p,const Scene *s,const ViewVolume *view,int pass) {
    Point2 origin=light_bank(p,s)->origin;
    ViewVolume local=room_volume(*view,origin);
    ScePspFVector3 shift={origin.x-render_origin.x,0,origin.z-render_origin.z};
    bool adjacent=shift.x!=0 || shift.z!=0;
    if (adjacent) sceGumTranslate(&shift);
    world_cells(p,s,&local,pass);
    if (adjacent) sceGumLoadIdentity();
}
