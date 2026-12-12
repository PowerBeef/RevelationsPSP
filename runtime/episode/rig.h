#pragma once
// EP04 actor data. The scene and clip offsets are relative to the start of the pack.
enum {
#define CLIP(symbol, jill, parker, ooze) MOTION_##symbol,
#include "motions.inc"
#undef CLIP
    MOTION_COUNT, MAX_BONES=32, MAX_SKIN=10240,
    HAND_FREE=1<<9, HAND_HELD=2<<9, HAND_CLOSE=4<<9
};
static inline bool active_batch(const Batch *b,unsigned variant) {
    return !(b->max_level & (HAND_FREE|HAND_HELD|HAND_CLOSE)) || (b->max_level & variant);
}

typedef struct { unsigned count, matrices, path; } Motion;
typedef struct { unsigned bones, head; Vec head_bind; Motion clips[MOTION_COUNT]; } Rig;
typedef struct { float a[3][4]; } Matrix;
typedef struct { float u,v; int8_t nx,ny,nz,pad; Vec pos; float weight; uint16_t a,b; } BindVertex;
typedef struct { unsigned id; float frame; } Pose;
_Static_assert(sizeof(BindVertex)==32 && sizeof(Matrix)==48 && sizeof(Scene)==32,"EP04 layout");

static inline const Rig *rig_at(const Pack *p,unsigned model) {
    const Scene *s=(const Scene *)(bytes(p)+model);
    return (const Rig *)(bytes(p)+s->rig);
}

static inline Point2 motion_offset(const Pack *p,unsigned model,unsigned id,unsigned frame) {
    const Motion *m=&rig_at(p,model)->clips[id];
    const Point2 *samples=(const Point2 *)(bytes(p)+m->path);
    return samples[frame<m->count?frame:m->count-1];
}

static inline Vec transformed(const Matrix *m,Vec v) {
    const float (*a)[4]=m->a;
    return (Vec){a[0][0]*v.x+a[0][1]*v.y+a[0][2]*v.z+a[0][3],
                 a[1][0]*v.x+a[1][1]*v.y+a[1][2]*v.z+a[1][3],
                 a[2][0]*v.x+a[2][1]*v.y+a[2][2]*v.z+a[2][3]};
}

static inline Vec skinned(const BindVertex *v,const Matrix *mat) {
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
static inline unsigned shade(const BindVertex *v,const Vec *lights,bool wet) {
    float f=diffuse(v,lights[v->a]);
    if (v->weight) f+=v->weight*(diffuse(v,lights[v->b])-f);
    f=limit(f,0,1);
    float spec=f*f;
    spec*=spec;
    // GU_FRAGMENT_2X leaves room for highlights on dark base textures.
    unsigned k=(unsigned)(50+108*f+spec*spec*75);
    if (wet) {
        unsigned r=(unsigned)(31+84*f+95*spec*spec);
        unsigned b=(unsigned)(36+100*f+88*spec*spec);
        return 0xff000000u | (b<<16) | (((r+b)>>1)<<8) | r;
    }
    return 0xff000000u | k*0x10101u;
}
