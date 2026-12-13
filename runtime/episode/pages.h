#pragma once
#include "game.h"
#include <string.h>

// Offsets always address the logical EP16 image. On the PSP only its prefix
// is in the PRX. A single loader may write pages absent from the visible set.
enum { PAGE_MAX=96, PAGE_BLOCK=32768, PAGE_MESH=1, PAGE_MAP=2 };
typedef struct { uint32_t offset,size,slot,crc,mask,kind; } Page;
typedef struct {
    unsigned char *pool;
    bool ready[PAGE_MAX];
} PageCache;
typedef struct {
    bool fetch[PAGE_MAX];
    unsigned room,bytes;
} PagePlan;
_Static_assert(sizeof(Page)==24,"EP16 page layout");
static inline const Page *page_dir(const Pack *p) {
    return (const Page *)(bytes(p)+p->directory);
}
static inline bool overlap(const Page *a,const Page *b) {
    return a->slot<b->slot+b->size && b->slot<a->slot+a->size;
}
static inline int page_find(const Pack *p,unsigned offset) {
    const Page *d=page_dir(p);
    unsigned lo=0,hi=p->pages;
    while (lo<hi) {
        unsigned mid=lo+(hi-lo)/2;
        if (d[mid].offset>offset) hi=mid;
        else if (offset-d[mid].offset>=d[mid].size) lo=mid+1;
        else return (int)mid;
    }
    return -1;
}
static inline bool page_span(const Pack *p,unsigned off,unsigned n,unsigned room,unsigned kind) {
    if (!n || off<sizeof(Pack) || (off&15)) return false;
    if (off<p->resident) return n<=p->resident-off;
    int i=page_find(p,off);
    if (i<0) return false;
    const Page *d=&page_dir(p)[i];
    return (d->mask&(1u<<room)) && d->kind==kind && n<=d->size-(off-d->offset);
}
static inline bool page_batches(const Pack *p,unsigned offset,unsigned n,unsigned room,bool actor,bool world) {
    if (offset<sizeof(Pack) || offset>=p->resident || offset%4 ||
        !n || n>(p->resident-offset)/sizeof(Batch)) return false;
    const Batch *items=(const Batch *)(bytes(p)+offset);
    for (unsigned i=0;i<n;i++) {
        const Batch *b=&items[i];
        unsigned last=b->max_level&255, len=0;
        if (b->nv>65535 || b->ni>65535 || last>7 || b->w>512 || b->h>512 ||
            (b->w&(b->w-1)) || (b->h&(b->h-1)) ||
            (b->w>>last)<8 || (b->h>>last)<8) return false;
        for (unsigned m=0;m<=last;m++) len+=2*(b->w>>m)*(b->h>>m);
        unsigned allowed=world?(WORLD_SKY|WORLD_INDEXED|WORLD_DECAL):
            actor?(256|HAND_FREE|HAND_HELD|HAND_CLOSE|FAR_BODY|NEAR_BODY|WET_MASK|SUIT_MAP|SUIT_GLOSS):0;
        if (b->max_level&~(allowed|255u)) return false;
        if (b->max_level&WORLD_INDEXED) {
            if ((b->w>>last)<16 || (b->max_level&WORLD_SKY)) return false;
            len=1024+len/2;
        } else if (b->max_level&WORLD_DECAL) return false;
        if (world && i && (b[-1].max_level&WORLD_DECAL) && !(b->max_level&WORLD_DECAL))
            return false;
        if (b->max_level&WET_MASK) {
            if (!actor || (b->max_level&256) || (b->w>>last)<32) return false;
            len+=len/4;
        }
        if (b->max_level&SUIT_MAP) {
            if (!actor || (b->max_level&(WET_MASK|256)) || b->w!=512 || b->h!=512 || last!=2)
                return false;
            len+=len/16;
        } else if (b->max_level&SUIT_GLOSS) return false;
        if (world) {
            // draw_world binds once for a contiguous index run. Do not
            // allow a material change, gap or layer switch inside that run.
            bool next=i+1<n && b[1].indices==b->indices;
            bool prior=i && b[-1].indices==b->indices;
            if (prior && (b[-1].vertices!=b->vertices || b[-1].tex!=b->tex ||
                    b[-1].nv!=b->nv || b[-1].w!=b->w || b[-1].h!=b->h ||
                    b[-1].total!=b->total || b[-1].max_level!=b->max_level ||
                    b->first!=b[-1].first+b[-1].ni)) return false;
            if ((!prior && b->first) || (!next && b->first+b->ni!=b->total)) return false;
            if (!b->ni || b->ni%3 || b->first%3 || b->total>p->size/2 ||
                b->first>b->total || b->ni>b->total-b->first ||
                b->bounds<sizeof(Pack) || b->bounds%16 || b->bounds>p->resident-sizeof(Bounds))
                return false;
            const Bounds *a=(const Bounds *)(bytes(p)+b->bounds);
            if (!(a->lo.x<=a->hi.x && a->lo.y<=a->hi.y && a->lo.z<=a->hi.z)) return false;
        } else if (actor) {
            if (b->bounds || b->remap<sizeof(Pack) || (b->remap&15) ||
                b->remap>=p->resident || b->nv>(p->resident-b->remap)/2) return false;
            const uint16_t *indices=(const uint16_t *)(bytes(p)+b->remap);
            for (unsigned k=0;k<b->nv;k++) if (indices[k]>k) return false;
        } else if (b->first || b->total || b->bounds) return false;
        if (!page_span(p,b->tex,len,room,PAGE_MAP) ||
            !page_span(p,b->vertices,b->nv*(actor?32:24),room,PAGE_MESH) ||
            !page_span(p,b->indices,(world?b->total:b->ni)*2,room,PAGE_MESH)) return false;
    }
    return true;
}
// The simulation reads clip lengths and paths even when actors are culled.
// Require resident, aligned palettes and a usable root cycle for each gait.
static inline bool valid_clips(const Pack *p,const Rig *rig,unsigned role) {
    for (unsigned k=0;k<MOTION_COUNT;k++) {
        const Motion *m=&rig->clips[k];
        bool pair=k>=MOTION_CATCH && k<=MOTION_BREAK && role!=1;
        bool required=pair || k==MOTION_WALK || k==MOTION_IDLE ||
                      (role<2 && (k==MOTION_RUN || k==MOTION_AIM_WALK)) ||
                      (!role && locomotion(k));
        if (!m->count) {
            if (required || m->path || m->matrices || m->metres!=0) return false;
            continue;
        }
        if (m->count>1024 || (required && m->count<2) ||
            m->matrices<sizeof(Pack) || (m->matrices&15) || m->matrices>=p->resident ||
            m->count>(p->resident-m->matrices)/(rig->bones*sizeof(Matrix))) return false;
        if (locomotion(k)?!(m->metres>.5f && m->metres<5.f):m->metres!=0) return false;
        if (pair) {
            if (m->path<sizeof(Pack) || (m->path&15) || m->path>=p->resident ||
                m->count>(p->resident-m->path)/sizeof(Point2)) return false;
        } else if (m->path) return false;
    }
    return true;
}
static inline bool wall_index(const Pack *p,const Scene *s) {
    if (s->bins<sizeof(Pack) || s->bins%16 || s->bins>p->resident-514 ||
        s->walls<sizeof(Pack) || s->walls%16 || s->walls>=p->resident ||
        !s->nw || s->nw>(p->resident-s->walls)/sizeof(Wall) || s->chart_count>s->nw)
        return false;
    const Wall *lines=walls(p,s);
    for (unsigned i=0;i<s->nw;i++) {
        const Wall *w=lines+i;
        if (!(w->x<=w->x2 && w->bottom<w->top && squared(w->x-w->x2,w->z-w->z2)>0))
            return false;
    }
    const uint16_t *idx=(const uint16_t *)(bytes(p)+s->bins);
    if (idx[0]!=257 || idx[256]>(p->resident-s->bins)/2) return false;
    for (unsigned c=0;c<256;c++) {
        if (idx[c]>idx[c+1] || idx[c+1]>idx[256]) return false;
        for (unsigned j=idx[c];j<idx[c+1];j++) {
            if (idx[j]>=s->nw || (j>idx[c] && lines[idx[j-1]].x>lines[idx[j]].x))
                return false;
        }
    }
    return true;
}
static inline bool page_catalog(const Pack *p) {
    if (memcmp(p->magic,"EP16",4) || p->resident<sizeof *p || p->resident>=p->size ||
        p->resident%64 || p->size>(64u<<20) || p->arena>(11u<<20) ||
        !p->pages || p->pages>PAGE_MAX || p->directory%16 || p->directory<sizeof *p ||
        p->directory>=p->resident || p->pages>(p->resident-p->directory)/sizeof(Page)) return false;
    const Page *d=page_dir(p);
    unsigned next=p->resident;
    for (unsigned i=0;i<p->pages;i++) {
        const Page *a=d+i;
        if (a->offset!=next || !a->size || a->size>p->size-next ||
            (a->slot|a->size)%64 || a->slot>=p->arena || a->size>p->arena-a->slot ||
            !a->mask || a->mask>=128 || (a->kind!=PAGE_MESH && a->kind!=PAGE_MAP)) return false;
        for (unsigned j=0;j<i;j++) {
            unsigned legal=a->mask | a->mask>>1 | a->mask<<1;
            if ((d[j].mask&legal) && overlap(a,d+j)) return false;
        }
        next+=a->size;
    }
    if (next!=p->size || p->resident<514 || p->props<sizeof(Pack) || p->props>p->resident-7*sizeof(Prop) || p->props%16) return false;
    if (p->resident<sizeof(Typeface) || p->lettering<sizeof(*p) || (p->lettering&15) ||
        p->lettering>p->resident-sizeof(Typeface)) return false;
    const Typeface *face=(const Typeface *)(bytes(p)+p->lettering);
    for (unsigned i=0;i<95;i++) {
        Glyph ch=face->glyphs[i];
        if (!ch.w || ch.w>16 || ch.y>72 || ch.x+ch.w>256 ||
            !(ch.advance&127) || (ch.advance&127)>16) return false;
    }
    // The mixer reads these tables independently of the room loader.
    if (p->effects<sizeof(Pack) || (p->effects&15) ||
        p->effects>p->resident-SOUND_COUNT*sizeof(Clip) || !p->samples ||
        (p->audio&15) || p->audio<sizeof(Pack) || p->audio>=p->resident ||
        p->samples>(p->resident-p->audio)/2) return false;
    const Clip *sounds=(const Clip *)(bytes(p)+p->effects);
    for (unsigned i=0;i<SOUND_COUNT;i++) {
        Clip c=sounds[i];
        if (c.data<sizeof(Pack) || (c.data&15) || c.data>=p->resident ||
            !c.count || c.count>=65535 || c.count>(p->resident-c.data)/2 ||
            c.step<5900 || c.step>65536) return false;
    }
    if (p->inspection<sizeof(Pack) || (p->inspection&15) ||
        p->inspection>p->resident-sizeof(Inspection)) return false;
    const Inspection *panel=inspection(p);
    const Prop *grate=&panel->cover;
    if (grate->object!=0x1405 || grate->portal!=7 || grate->count!=1 ||
        !(fabsf(grate->x-drain.x)<.001f && fabsf(grate->z-drain.z)<.001f &&
          fabsf(grate->y+6.f)<.001f && fabsf(grate->yaw-pi)<.001f) ||
        !page_batches(p,grate->offset,1,6,false,false)) return false;
    const Batch *grid=(const Batch *)(bytes(p)+grate->offset);
    if (grid->nv!=336 || grid->ni!=502 || grid->w!=256 || grid->h!=256 || grid->max_level!=2)
        return false;
    for (unsigned i=0;i<2;i++) {
        const char *text=panel->line[i];
        if (!text[0] || text[47]) return false;
        unsigned width=0;
        for (;*text;text++) {
            if (*text<32 || *text>126) return false;
            width+=face->glyphs[*text-32].advance&127;
        }
        if (width>440) return false;
    }
    unsigned allocation=0;
    for (unsigned i=0;i<10;i++) {
        unsigned off=i<7?p->rooms[i]:i==7?p->actor:i==8?p->partner:p->enemy;
        if (off<sizeof(Pack) || off%16 || off>p->resident-sizeof(Scene)) return false;
        const Scene *s=(const Scene *)(bytes(p)+off);
        if ((i>=7 && s->count>MAX_ACTOR_BATCHES) ||
            !page_batches(p,off+sizeof(Scene),s->count,i<7?i:6,i>=7,i<7)) return false;
        if (i>=7) {
            if (s->rig<sizeof(Pack) || s->rig%16 ||
                p->resident<sizeof(Rig) || s->rig>p->resident-sizeof(Rig)) return false;
            const Rig *rig=rig_at(p,off);
            if (!rig->bones || rig->bones>MAX_BONES || rig->head>=rig->bones ||
                !valid_clips(p,rig,i-7)) return false;
            // The skeletal inputs are always pinned. Verify references once
            // before they can enter either the scalar or VFPU transform.
            for (unsigned j=0;j<s->count;j++) {
                const Batch *b=s->batch+j;
                if (!!(b->max_level&WET_MASK)!=(i==9) ||
                    ((b->max_level&SUIT_MAP) && (i!=7 || b->tex>=p->resident)) ||
                    b->rigid>rig->bones || b->vertices>=p->resident || b->indices>=p->resident ||
                    b->nv>(p->resident-b->vertices)/sizeof(BindVertex) ||
                    b->ni>(p->resident-b->indices)/2) return false;
                const BindVertex *v=(const BindVertex *)(bytes(p)+b->vertices);
                const uint16_t *map=(const uint16_t *)(bytes(p)+b->remap);
                const uint16_t *index=(const uint16_t *)(bytes(p)+b->indices);
                for (unsigned k=0;k<b->nv;k++) {
                    if (!valid_bind(v+k,rig->bones) ||
                        (b->rigid && (v[k].a+1u!=b->rigid || v[k].a!=v[k].b ||
                         (v[k].c!=PAIR_JOINT && (v[k].a!=v[k].c || v[k].a!=v[k].d))))) return false;
                    if (map[k]!=k && memcmp(&v[k].a,&v[map[k]].a,sizeof(*v)-offsetof(BindVertex,a)))
                        return false;
                    if (v[k].shade_back) {
                        unsigned j=shade_source(v+k,k,map[k]);
                        if (j>=k || memcmp(&v[k].nx,&v[j].nx,3) ||
                            memcmp(&v[k].a,&v[j].a,4) ||
                            memcmp(v[k].weights,v[j].weights,4)) return false;
                    }
                }
                for (unsigned k=0;k<b->ni;k++) if (index[k]>=b->nv) return false;
            }
            unsigned worst=0;
            for (unsigned v=HAND_FREE;v<=HAND_CLOSE;v*=2)
                for (unsigned lod=FAR_BODY;lod<=NEAR_BODY;lod*=2) {
                    unsigned active=actor_slots(s,v|lod);
                    if (worst<active) worst=active;
                }
            if ((i==9 && worst>MAX_SHEEN) || worst>MAX_SKIN-allocation) return false;
            allocation+=worst;
        }
        if (i<7 && (!light_bank_valid(p,s) || !wall_index(p,s) ||
            s->floors<sizeof(Pack) || s->floors%16 || s->floors>=p->resident || !s->nf ||
            s->nf>(p->resident-s->floors)/sizeof(Floor))) return false;
    }
    if ((p->fans&15) || p->fans<sizeof(Pack) || p->fans>p->resident-sizeof(FanBank))
        return false;
    const FanBank *fans=(const FanBank *)(bytes(p)+p->fans);
    if (fans->count!=3 || fans->duration!=240 || fans->room!=1 ||
        !page_batches(p,p->fans+offsetof(FanBank,batch),1,1,false,false)) return false;
    for (unsigned i=0;i<fans->count;i++) {
        const Rotor *r=fans->rotors+i;
        if (!(r->radians>0 && r->radians<64) || !isfinite(r->position.x) ||
            !isfinite(r->position.y) || !isfinite(r->position.z)) return false;
    }
    const Prop *table=(const Prop *)(bytes(p)+p->props);
    for (unsigned i=0;i<7;i++) {
        if (table[i].portal!=i || !page_batches(p,table[i].offset,table[i].count,i==6?0:i,false,false) ||
            (i<6 && !page_batches(p,table[i].offset,table[i].count,i+1,false,false))) return false;
    }
    if (p->resident<sizeof(LockClip) || p->lock_clip<sizeof(Pack) || (p->lock_clip&15) ||
        p->lock_clip>p->resident-sizeof(LockClip) || table[6].object!=0x1600 ||
        table[6].count!=2) return false;
    const LockClip *clip=lock_clip(p);
    const Batch *chain=(const Batch *)(bytes(p)+table[6].offset);
    if (clip->frames!=LOCK_FRAMES || clip->bones!=LOCK_BONES || clip->vertices!=LOCK_VERTICES ||
        clip->slot!=1 || chain[0].nv!=940 || chain[1].nv!=182) return false;
    for (unsigned k=0;k<LOCK_VERTICES;k++) {
        LinkWeight w=clip->links[k];
        if (w.a>=LOCK_BONES || w.b>=LOCK_BONES || w.wa+w.wb!=255) return false;
    }
    for (unsigned f=0;f<LOCK_FRAMES;f++)
        for (unsigned k=0;k<LOCK_BONES;k++)
            for (unsigned row=0;row<3;row++) for (unsigned i=0;i<4;i++)
                if (!(fabsf(clip->matrix[f][k].a[row][i])<5)) return false;
    return true;
}
static inline bool page_has(const Pack *p,const PageCache *c,unsigned room) {
    if (room>6) return false;
    for (unsigned i=0;i<p->pages;i++)
        if ((page_dir(p)[i].mask&(1u<<room)) && !c->ready[i]) return false;
    return true;
}
static inline unsigned page_use(const Pack *p,const PageCache *c) {
    unsigned total=0;
    for (unsigned i=0;i<p->pages;i++) if (c->ready[i]) total+=page_dir(p)[i].size;
    return total;
}
// Plan only at a completed GE fence. No page of the active room can be
// invalidated by a legal transition, including cancellation mid-read.
static inline bool page_plan(const Pack *p,PageCache *c,PagePlan *plan,unsigned room,int keep) {
    if (room>6 || keep>6 || keep< -1) return false;
    const Page *d=page_dir(p);
    *plan=(PagePlan){.room=room};
    bool evict[PAGE_MAX]={0};
    for (unsigned i=0;i<p->pages;i++) {
        if (!(d[i].mask&(1u<<room)) || c->ready[i]) continue;
        plan->fetch[i]=true;
        for (unsigned j=0;j<p->pages;j++) {
            if (!c->ready[j] || !overlap(d+i,d+j)) continue;
            if (keep>=0 && (d[j].mask&(1u<<keep))) return false;
            evict[j]=true;
        }
    }
    for (unsigned i=0;i<p->pages;i++) if (evict[i]) c->ready[i]=false;
    return true;
}
static inline void page_publish(const Pack *p,PageCache *cache,const PagePlan *plan) {
    for (unsigned i=0;i<p->pages;i++) if (plan->fetch[i]) cache->ready[i]=true;
}
static inline const uint8_t *page_address(const Pack *p,const PageCache *cache,unsigned off) {
    if (off<p->resident) return bytes(p)+off;
    int i=page_find(p,off);
    if (i<0 || !cache->ready[i]) return NULL;
    const Page *d=page_dir(p)+i;
    return cache->pool+d->slot+(off-d->offset);
}
#include "crc.h"
