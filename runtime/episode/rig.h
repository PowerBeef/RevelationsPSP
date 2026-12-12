#pragma once
// EP15 actor data. The scene and clip offsets are relative to the start of the pack.
enum {
#define CLIP(symbol, jill, parker, ooze) MOTION_##symbol,
#include "motions.inc"
#undef CLIP
    MOTION_COUNT, MAX_BONES=32, MAX_SKIN=12288, MAX_SHEEN=2304, MAX_ACTOR_BATCHES=24,
    HAND_FREE=1<<9, HAND_HELD=2<<9, HAND_CLOSE=4<<9,
    FAR_BODY=1<<13, NEAR_BODY=1<<14, WET_MASK=1<<15,
    SUIT_MAP=1<<18, SUIT_GLOSS=1<<19
};
static inline bool active_batch(const Batch *b,unsigned variant) {
    unsigned body=b->max_level&(FAR_BODY|NEAR_BODY);
    if (body && body!=((variant&NEAR_BODY)?NEAR_BODY:FAR_BODY)) return false;
    unsigned hand=b->max_level&(HAND_FREE|HAND_HELD|HAND_CLOSE);
    return !hand || (hand&variant);
}

typedef struct { unsigned count, matrices, path; float metres; } Motion;
_Static_assert(sizeof(Motion)==16,"EP15 clip layout");
static inline bool locomotion(unsigned i) {
    return i==MOTION_WALK || i==MOTION_RUN || (i>=MOTION_AIM_WALK && i<=MOTION_AIM_RIGHT) ||
           (i>=MOTION_BACK && i<=MOTION_RIGHT);
}
typedef struct { unsigned bones, head; Vec head_bind; Motion clips[MOTION_COUNT]; } Rig;
typedef struct { float a[3][4]; } Matrix;
enum { LOCK_FRAMES=41,LOCK_BONES=13,LOCK_VERTICES=1122 };
typedef struct { uint8_t a,b,wa,wb; } LinkWeight;
typedef struct {
    unsigned frames,bones,vertices,slot;
    Matrix matrix[LOCK_FRAMES][LOCK_BONES];
    LinkWeight links[LOCK_VERTICES];
} LockClip;
_Static_assert(sizeof(LockClip)==30088,"EP15 lock layout");
static inline const LockClip *lock_clip(const Pack *p) {
    return (const LockClip *)(bytes(p)+p->lock_clip);
}
// Two influences use the VFPU-ready position and float weight. Where a
// source vertex has a third joint, the same word holds its four UNORM8
// weights so no influence is dropped and the stream still fits in 32 bytes.
enum { PAIR_JOINT=255 };
typedef struct {
    float u,v;
    int8_t nx,ny,nz;
    uint8_t shade_back;  // 0 evaluates, 1..254 go back, 255 follows XYZ
    uint8_t a,b,c,d;
    Vec pos;
    union { float weight; uint8_t weights[4]; };
} BindVertex;
static inline unsigned shade_source(const BindVertex *v,unsigned i,unsigned xyz) {
    return v->shade_back==255?xyz:i-v->shade_back;
}
static inline bool valid_bind(const BindVertex *v,unsigned bones) {
    if (v->a>=bones || v->b>=bones) return false;
    if (v->c==PAIR_JOINT)
        return v->d==PAIR_JOINT && v->weight>=0 && v->weight<=1;
    const uint8_t *w=v->weights;
    return v->c<bones && v->d<bones && w[0] && w[1] && w[2] &&
           w[0]+w[1]+w[2]+w[3]==255;
}
typedef struct { unsigned id; float frame; } Pose;
_Static_assert(sizeof(BindVertex)==32 && offsetof(BindVertex,pos)==16 && sizeof(Matrix)==48 && sizeof(Scene)==32,"EP15 layout");

static inline const Rig *rig_at(const Pack *p,unsigned model) {
    const Scene *s=(const Scene *)(bytes(p)+model);
    return (const Rig *)(bytes(p)+s->rig);
}

static inline float cycle_metres(const Pack *p,unsigned model,unsigned clip) {
    return rig_at(p,model)->clips[clip].metres;
}

static inline Point2 motion_offset(const Pack *p,unsigned model,unsigned id,unsigned frame) {
    const Motion *m=&rig_at(p,model)->clips[id];
    const Point2 *samples=(const Point2 *)(bytes(p)+m->path);
    return samples[frame<m->count?frame:m->count-1];
}

static inline unsigned actor_slots(const Scene *s,unsigned variant) {
    unsigned n=0;
    for (unsigned j=0;j<s->count;j++) {
        const Batch *b=&s->batch[j];
        if (active_batch(b,variant)) n+=(b->nv+1)&~1u;
    }
    return (n+7)&~7u;
}

static inline Vec transformed(const Matrix *m,Vec v) {
    const float (*a)[4]=m->a;
    return (Vec){a[0][0]*v.x+a[0][1]*v.y+a[0][2]*v.z+a[0][3],
                 a[1][0]*v.x+a[1][1]*v.y+a[1][2]*v.z+a[1][3],
                 a[2][0]*v.x+a[2][1]*v.y+a[2][2]*v.z+a[2][3]};
}

static inline Vec link_position(const Matrix *mat,LinkWeight joint,Vec v) {
    Vec q=transformed(mat+joint.a,v);
    if (!joint.wb) return q;
    Vec b=transformed(mat+joint.b,v);
    float weight=joint.wb*(1.f/255);
    q.x+=weight*(b.x-q.x);
    q.y+=weight*(b.y-q.y);
    q.z+=weight*(b.z-q.z);
    return q;
}

// The gameplay clip swings a few outer links through the raised deck.
// Compress the last 3 cm of clearance continuously above its local plane.
// Preserve the incoming derivative at the join and avoid coplanar faces.
static inline float link_clearance(float y) {
    return y>=.035f?y:.005f+.0009f/(.065f-y);
}

static inline Vec multi_position(const BindVertex *v,const Matrix *mat) {
    const uint8_t *w=v->weights;
    Vec a=transformed(mat+v->a,v->pos);
    Vec b=transformed(mat+v->b,v->pos);
    Vec c=transformed(mat+v->c,v->pos);
    Vec q={a.x*w[0]+b.x*w[1]+c.x*w[2],
           a.y*w[0]+b.y*w[1]+c.y*w[2],
           a.z*w[0]+b.z*w[1]+c.z*w[2]};
    if (w[3]) {
        Vec d=transformed(mat+v->d,v->pos);
        q.x+=d.x*w[3]; q.y+=d.y*w[3]; q.z+=d.z*w[3];
    }
    return (Vec){q.x*(1.f/255),q.y*(1.f/255),q.z*(1.f/255)};
}
static inline Vec skinned(const BindVertex *v,const Matrix *mat) {
    if (v->c!=PAIR_JOINT) return multi_position(v,mat);
    Vec a=transformed(mat+v->a,v->pos);
    if (!v->weight) return a;
    Vec b=transformed(mat+v->b,v->pos);
    a.x+=v->weight*(b.x-a.x);
    a.y+=v->weight*(b.y-a.y);
    a.z+=v->weight*(b.z-a.z);
    return a;
}

static inline void interpolate(Matrix *out,const Matrix *a,const Matrix *b,unsigned count,float t) {
    for (unsigned i=0;i<count;i++)
        for (unsigned row=0;row<3;row++)
            for (unsigned col=0;col<4;col++) {
                float v=a[i].a[row][col];
                out[i].a[row][col]=v+(b[i].a[row][col]-v)*t;
            }
}

// Blend once per joint, then reuse the palette for all material batches.
static inline void palette(const Pack *p,const Rig *rig,Pose pose,Matrix *out) {
    const Motion *m=&rig->clips[pose.id];
    if (!m->count) m=&rig->clips[MOTION_IDLE];
    const Matrix *base=(const Matrix *)(bytes(p)+m->matrices);
    float f=limit(pose.frame,0,m->count-1);
    unsigned i=(unsigned)f;
    const Matrix *a=base+i*rig->bones;
    if (f==i) {
        for (unsigned k=0;k<rig->bones;k++) out[k]=a[k];
    } else interpolate(out,a,a+rig->bones,rig->bones,f-i);
}

// Project the light into the bone's bind space once per joint. Weighting
// the dot products gives the same diffuse term as skinning each normal.
static inline Vec local_light(const Matrix *m,Vec light) {
    const float (*b)[4]=m->a;
    return (Vec){(b[0][0]*light.x+b[1][0]*light.y+b[2][0]*light.z)/127.f,
                 (b[0][1]*light.x+b[1][1]*light.y+b[2][1]*light.z)/127.f,
                 (b[0][2]*light.x+b[1][2]*light.y+b[2][2]*light.z)/127.f};
}
static inline float diffuse(const BindVertex *v,Vec l) {
    return v->nx*l.x+v->ny*l.y+v->nz*l.z;
}
static inline float skin_light(const BindVertex *v,const Vec *lights) {
    float f=diffuse(v,lights[v->a]);
    if (v->c!=PAIR_JOINT) {
        const uint8_t *w=v->weights;
        float sum=w[0]*f+w[1]*diffuse(v,lights[v->b])+w[2]*diffuse(v,lights[v->c]);
        if (w[3]) sum+=w[3]*diffuse(v,lights[v->d]);
        return sum*(1.f/255);
    }
    return v->weight?f+v->weight*(diffuse(v,lights[v->b])-f):f;
}
static inline unsigned diffuse_level(const BindVertex *v,const Vec *lights) {
    float f=limit(skin_light(v,lights),0,1);
    float spec=f*f;
    spec*=spec;
    return (unsigned)(50+108*f+spec*spec*75);
}

static inline unsigned shade(const BindVertex *v,const Vec *lights,bool wet) {
    if (wet) {
        float f=limit(skin_light(v,lights),0,1);
        float spec=f*f;
        spec*=spec;
        // The separate masked coat carries direct highlights. Keep the
        // underlying folds dark enough to preserve the response contrast.
        unsigned r=(unsigned)(19+55*f+41*spec*spec);
        unsigned b=(unsigned)(23+69*f+47*spec*spec);
        return 0xff000000u | (b<<16) | (((r+b)>>1)<<8) | r;
    }
    return 0xff000000u | diffuse_level(v,lights)*0x10101u;
}
