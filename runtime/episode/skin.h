#pragma once
// Actor geometry is validated as a whole before the first room opens. A
// single fenced frame owns the skin and highlight streams. Separate alignment
// keeps the CPU from modifying a cache line still read by a preceding draw.
typedef struct {
    Vertex vertices[MAX_SKIN];
    uint32_t skin_end[16];
    Vertex highlights[MAX_SHEEN];
    uint32_t gloss_end[16];
} SkinArena;
static SkinArena streams __attribute__((aligned(64)));
static struct { unsigned calculated,reused,rigid,faults; } skin_stats;
static unsigned cursor,gloss_count;
static ActorPose poses[3] __attribute__((aligned(64)));
_Static_assert(sizeof(ActorPose)%16==0 && offsetof(ActorPose,current)%16==0,"aligned palettes");
_Static_assert(sizeof(Vertex)==24 && sizeof(Lit)==16,"GE actor stride");
enum { STREAM_CANARY=0xf195d78au };

static void reset_streams(void) {
    cursor=gloss_count=0;
    skin_stats.calculated=skin_stats.reused=skin_stats.rigid=skin_stats.faults=0;
    for (unsigned j=0;j<16;j++) streams.skin_end[j]=streams.gloss_end[j]=STREAM_CANARY;
}
static void check_streams(void) {
    for (unsigned j=0;j<16;j++)
        if (streams.skin_end[j]!=STREAM_CANARY || streams.gloss_end[j]!=STREAM_CANARY)
            ++skin_stats.faults;
    MEASURE(if (skin_stats.faults) sample.errors|=4);
}

#ifdef VECTOR_SKIN
// Aligned palette rows and the packed XYZ/weight quad. Keep all three dot
// products in VFPU registers and store only the final XYZ to the GE stream.
// The scalar GU matrix library does not reserve VFPU matrix registers.
static inline void vector_position(Vertex *out,const BindVertex *v,const Matrix *m) {
    if (v->c!=PAIR_JOINT) {
        Vec q=multi_position(v,m);
        out->x=q.x; out->y=q.y; out->z=q.z;
        return;
    }
    const Matrix *a=m+v->a,*b=m+v->b;
    if (!v->weight) {
        __asm__ volatile(
            "lv.q C000, 16(%0)\n"
            "lv.q C200, 0(%1)\n"
            "lv.q C210, 16(%1)\n"
            "lv.q C220, 32(%1)\n"
            "vone.s S003\n"
            "vdot.q S100, C000, C200\n"
            "vdot.q S101, C000, C210\n"
            "vdot.q S102, C000, C220\n"
            "sv.s S100, 12(%2)\n"
            "sv.s S101, 16(%2)\n"
            "sv.s S102, 20(%2)\n"
            :: "r"(v),"r"(a),"r"(out):"memory");
    } else {
        __asm__ volatile(
            "lv.q C000, 16(%0)\n"
            "lv.q C200, 0(%1)\n"
            "lv.q C210, 16(%1)\n"
            "lv.q C220, 32(%1)\n"
            "lv.q C300, 0(%2)\n"
            "lv.q C310, 16(%2)\n"
            "lv.q C320, 32(%2)\n"
            "vmov.s S020, S003\n"
            "vone.s S003\n"
            "vdot.q S100, C000, C200\n"
            "vdot.q S101, C000, C210\n"
            "vdot.q S102, C000, C220\n"
            "vdot.q S110, C000, C300\n"
            "vdot.q S111, C000, C310\n"
            "vdot.q S112, C000, C320\n"
            "vsub.t C110, C110, C100\n"
            "vscl.t C110, C110, S020\n"
            "vadd.t C100, C100, C110\n"
            "sv.s S100, 12(%3)\n"
            "sv.s S101, 16(%3)\n"
            "sv.s S102, 20(%3)\n"
            :: "r"(v),"r"(a),"r"(b),"r"(out):"memory");
    }
}
#endif

#ifdef RIGID_GE
static void joint_matrix(const Matrix *m) {
    const float (*a)[4]=m->a;
    ScePspFMatrix4 model={{a[0][0],a[1][0],a[2][0],0},
                          {a[0][1],a[1][1],a[2][1],0},
                          {a[0][2],a[1][2],a[2][2],0},
                          {a[0][3],a[1][3],a[2][3],1}};
    sceGumPushMatrix();
    sceGumMultMatrix(&model);
}
#endif

typedef struct {
    const Batch *batch;
    Vertex *dst;
    Vertex *coat;
} DrawPart;

#ifdef CHECK_SKIN
static unsigned checked_positions;
static float max_pose_error;
#endif

// A single quantized intensity drives all three diffuse channels on the
// two uniformed actors. Tint each possible level once per pose.
#ifndef FULL_SKIN
static unsigned skin_ramp[256] __attribute__((aligned(64)));
#endif

static inline unsigned coat_light(const BindVertex *a,const Vec *gloss) {
    float f=limit(skin_light(a,gloss),0,1);
    f*=f; f*=f;
    unsigned shine=(unsigned)(24*f+219*f*f*f);
    return 0xff000000u|shine|((shine*222>>8)<<8)|((shine*189>>8)<<16);
}
// The diffuse pass on the opaque suit ignores vertex alpha. Use that byte
// for directional strength so the equal-depth pass can reuse the exact
// indexed vertices and never touches a separate dynamic stream.
static inline unsigned fabric_light(const BindVertex *a,const Vec *halfway,unsigned rgb) {
    float f=limit(skin_light(a,halfway),0,1);
    f*=f; f*=f;
    unsigned A=(unsigned)(18*f+117*f*f*f);
    return (A<<24)|(rgb&0x00ffffff);
}
static void transform_part(const Pack *p,const DrawPart *part,const Matrix *mat,
                           const Vec *lights,const Vec *gloss,ActorLight tint) {
    const Batch *b=part->batch;
    const BindVertex *src=(const BindVertex *)resource(p,b->vertices);
    bool suit=gloss && (b->max_level&SUIT_GLOSS);
#ifndef FULL_SKIN
    const uint16_t *lookup=(const uint16_t *)(bytes(p)+b->remap);
#endif
    for (unsigned i=0;i<b->nv;i++) {
        Vertex *v=part->dst+i;
        const BindVertex *a=src+i;
        v->u=a->u; v->v=a->v;
#ifndef FULL_SKIN
        unsigned ref=lookup[i];
        if (ref!=i) {
            const Vertex *prev=part->dst+ref;
            v->x=prev->x; v->y=prev->y; v->z=prev->z;
            skin_stats.reused++;
        } else
#endif
#ifdef RIGID_GE
        if (b->rigid) {
            v->x=a->pos.x; v->y=a->pos.y; v->z=a->pos.z;
            skin_stats.rigid++;
        } else
#endif
        {
#ifdef VECTOR_SKIN
            vector_position(v,a,mat);
#else
            Vec q=skinned(a,mat);
            v->x=q.x; v->y=q.y; v->z=q.z;
#endif
            skin_stats.calculated++;
        }
        // This directional light is uniform within a draw. Identical
        // normals and joint weights can reuse it even at different XYZ.
#ifndef FULL_SKIN
        bool shared=a->shade_back!=0;
        unsigned from=shade_source(a,i,ref);
        MEASURE(sample.shade_reuse+=shared);
        v->color=shared?part->dst[from].color:
                 part->coat?light_color(shade(a,lights,true),tint):skin_ramp[diffuse_level(a,lights)];
        if (suit && !shared) v->color=fabric_light(a,gloss,v->color);
        if (part->coat) {
            unsigned c=shared?part->coat[from].color:coat_light(a,gloss);
            part->coat[i]=(Vertex){v->u,v->v,c,v->x,v->y,v->z};
        }
#else
        v->color=light_color(shade(a,lights,part->coat!=NULL),tint);
        if (suit) v->color=fabric_light(a,gloss,v->color);
        if (part->coat) part->coat[i]=(Vertex){v->u,v->v,coat_light(a,gloss),v->x,v->y,v->z};
#endif
#ifdef CHECK_SKIN
        Vec probe=skinned(a,mat);
        float error=sqrtf(squared(v->x-probe.x,v->z-probe.z)+(v->y-probe.y)*(v->y-probe.y));
        unsigned scalar=light_color(shade(a,lights,part->coat!=NULL),tint);
        if (suit) scalar=fabric_light(a,gloss,scalar);
        if (!isfinite(error) || v->color!=scalar ||
            (part->coat && part->coat[i].color!=coat_light(a,gloss))) error=1;
        if (max_pose_error<error) max_pose_error=error;
        ++checked_positions;
#endif
    }
}

// The A4 response is stored as a second swizzled chain following the color
// mips. Grayscale CLUT modulates specular light only. Keep the body opaque.
static void bind_coat(const Pack *p,const Batch *b) {
    static const uint16_t ramps[16] __attribute__((aligned(64)))={
        0x0000,0x1082,0x2104,0x31a6,0x4228,0x52aa,0x632c,0x73ae,
        0x8c51,0x9cd3,0xad55,0xbdd7,0xce59,0xdefb,0xef7d,0xffff
    };
    unsigned levels=b->max_level&255,offset=0;
    const uint8_t *tex=resource(p,b->tex);
    for (unsigned i=0;i<=levels;i++) offset+=2*(b->w>>i)*(b->h>>i);
    sceGuClutMode(GU_PSM_5650,0,15,0);
    sceGuClutLoad(1,ramps);
    sceGuTexMode(GU_PSM_T4,levels,0,GU_TRUE);
    MEASURE(++sample.binds);
    for (unsigned i=0;i<=levels;i++) {
        unsigned w=b->w>>i,h=b->h>>i;
        sceGuTexImage(i,w,h,w,tex+offset);
        offset+=w*h/2;
    }
}

// Four-bit opacity modulates the vertex highlight. The surrounding base
// draws keep their own texture alpha policy and depth writes.
static void draw_suit(const Pack *p,const Matrix *player,const DrawPart *parts,unsigned n) {
    static const uint32_t table[16] __attribute__((aligned(64)))={
        0x00eddac7,0x11eddac7,0x22eddac7,0x33eddac7,0x44eddac7,0x55eddac7,0x66eddac7,0x77eddac7,
        0x88eddac7,0x99eddac7,0xaaeddac7,0xbbeddac7,0xcceddac7,0xddeddac7,0xeeeddac7,0xffeddac7
    };
    (void)player;
    unsigned last=0;
    for (unsigned j=0;j<n;j++) {
        const Batch *b=parts[j].batch;
        if (!(b->max_level&SUIT_GLOSS)) continue;
        if (!last) {
            sceGuDisable(GU_ALPHA_TEST);
            sceGuEnable(GU_BLEND);
            sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_FIX,0,0xffffff);
            sceGuDepthFunc(GU_EQUAL);
            sceGuDepthMask(GU_TRUE);
            sceGuClutMode(GU_PSM_8888,0,15,0);
            sceGuClutLoad(2,table);
            sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA);
        }
        if (last!=b->tex) {
            last=b->tex;
            const uint8_t *map=texture_base(p,last);
            unsigned levels=b->max_level&255;
            for (unsigned i=0;i<=levels;i++) map+=2*(b->w>>i)*(b->h>>i);
            sceGuTexMode(GU_PSM_T4,levels,0,GU_TRUE);
            for (unsigned i=0;i<=levels;i++) {
                unsigned w=b->w>>(i+1),h=b->h>>(i+1);
                sceGuTexImage(i,w,h,w,map);
                map+=w*h/2;
            }
            MEASURE(++sample.binds);
        }
#ifdef RIGID_GE
        if (b->rigid) joint_matrix(player+b->rigid-1);
#endif
        MEASURE(++sample.actor_draws; sample.actor_indices+=b->ni);
        sceGumDrawArray(GU_TRIANGLE_STRIP,GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|
            GU_INDEX_16BIT|GU_TRANSFORM_3D,b->ni,resource(p,b->indices),parts[j].dst);
#ifdef RIGID_GE
        if (b->rigid) sceGumPopMatrix();
#endif
    }
    if (last) {
        sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGB);
        sceGuDepthMask(GU_FALSE);
        sceGuDepthFunc(GU_GEQUAL);
        sceGuDisable(GU_BLEND);
    }
}

static void mesh(const Pack *p,const Scene *s,const Matrix *player,
                 const Vec *lights,const Vec *gloss,unsigned variant,ActorLight tint) {
    DrawPart parts[MAX_ACTOR_BATCHES];
    unsigned n=0,first=cursor,first_coat=gloss_count;
    unsigned required=actor_slots(s,variant);
    bool wet=gloss && s->count && (s->batch[0].max_level&WET_MASK);
    if (s->count>MAX_ACTOR_BATCHES || required>MAX_SKIN-cursor ||
        (wet && required>MAX_SHEEN-gloss_count)) {
        // The startup capacity check also rejects this pack. Never send a
        // partially dressed actor if corrupted state reaches a live frame.
        ++skin_stats.faults;
        return;
    }
#ifndef FULL_SKIN
    if (!wet) for (unsigned k=50;k<=233;k++) skin_ramp[k]=light_color(k*0x10101u,tint);
#endif
    for (unsigned i=0;i<s->count;i++) {
        const Batch *b=s->batch+i;
        if (!active_batch(b,variant)) continue;
        parts[n]=(DrawPart){b,streams.vertices+cursor,wet?streams.highlights+gloss_count:NULL};
        unsigned slots=(b->nv+1)&~1u;
        cursor+=slots;
        if (wet) gloss_count+=slots;
        transform_part(p,parts+n,player,lights,gloss,tint);
        ++n;
    }
    cursor=(cursor+7)&~7u;
    // Submit all parts after a single contiguous cache writeback per stream.
    if (!n) return;
    sceKernelDcacheWritebackRange(streams.vertices+first,(cursor-first)*sizeof(Vertex));
    if (wet) sceKernelDcacheWritebackRange(streams.highlights+first_coat,
                                            (gloss_count-first_coat)*sizeof(Vertex));
    unsigned last=0;
    for (unsigned j=0;j<n;j++) {
        const Batch *b=parts[j].batch;
        const void *indices=resource(p,b->indices);
#ifdef RIGID_GE
        if (b->rigid) joint_matrix(player+b->rigid-1);
#endif
        bind_map(p,b,&last);
        MEASURE(unsigned draws=parts[j].coat?2:1;
                sample.actor_draws+=draws; sample.actor_indices+=draws*b->ni);
        sceGumDrawArray(GU_TRIANGLE_STRIP,GU_TEXTURE_32BITF|GU_COLOR_8888|
            GU_VERTEX_32BITF|GU_INDEX_16BIT|GU_TRANSFORM_3D,b->ni,indices,parts[j].dst);
        if (parts[j].coat) {
            bind_coat(p,b);
            last=0;
            sceGuEnable(GU_BLEND);
            sceGuBlendFunc(GU_ADD,GU_FIX,GU_FIX,0xffffff,0xffffff);
            sceGuDepthFunc(GU_EQUAL);
            sceGuDepthMask(GU_TRUE);
            sceGumDrawArray(GU_TRIANGLE_STRIP,GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|
                GU_INDEX_16BIT|GU_TRANSFORM_3D,b->ni,indices,parts[j].coat);
            sceGuDepthMask(GU_FALSE);
            sceGuDepthFunc(GU_GEQUAL);
            sceGuDisable(GU_BLEND);
        }
#ifdef RIGID_GE
        if (b->rigid) sceGumPopMatrix();
#endif
    }
    if (!wet && gloss) draw_suit(p,player,parts,n);
}
