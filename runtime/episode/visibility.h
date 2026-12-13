#pragma once
#include "spatial.h"

typedef struct { float u,v; unsigned color; float x,y,z; } Vertex;
typedef struct { Vec normal; float bias; } Plane;
typedef struct { Plane planes[6], guard[4]; } ViewVolume;
enum { HIDDEN_CELL, VISIBLE_CELL, RANGE_CELL };

static inline Vec view_cross(Vec a,Vec b) {
    return (Vec){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
static inline Vec view_unit(Vec a) {
    float d=1.f/sqrtf(a.x*a.x+a.y*a.y+a.z*a.z);
    return (Vec){a.x*d,a.y*d,a.z*d};
}
static inline Plane view_plane(Vec eye,Vec f,float k,Vec tangent,int sign,float bias) {
    Vec n={f.x*k+sign*tangent.x,f.y*k+sign*tangent.y,f.z*k+sign*tangent.z};
    return (Plane){n,bias-(n.x*eye.x+n.y*eye.y+n.z*eye.z)};
}
// Use the exact same camera, aspect and roll as sceGumLookAt. The inner
// guard is well within the GE's centered XY range, even after rounding.
static inline ViewVolume volume_axes(Vec eye,Vec f,Vec r,Vec v,float half,float near_z,float far_z) {
    float guard=(1792.f/136)*half;
    ViewVolume a;
    a.planes[0]=view_plane(eye,f,1,r,0,-near_z);
    a.planes[1]=view_plane(eye,f,-1,r,0,far_z);
    for (int i=0;i<4;i++) {
        int sign=(i&1)?1:-1;
        Vec normal=i<2?r:v;
        a.planes[i+2]=view_plane(eye,f,i<2?half*(480.f/272):half,normal,sign,0);
        a.guard[i]=view_plane(eye,f,guard,normal,sign,0);
    }
    return a;
}
static inline ViewVolume view_volume(Vec eye,Vec focus,Vec up,float fov,float near_z,float far_z) {
    Vec f=view_unit((Vec){focus.x-eye.x,focus.y-eye.y,focus.z-eye.z});
    Vec r=view_unit(view_cross(f,up)),v=view_cross(r,f);
    return volume_axes(eye,f,r,v,tanf(fov*pi/360),near_z,far_z);
}
// A point in a room is (world - origin). Translate the plane constants
// by the same origin, including the near and GE range planes used by patches.
static inline ViewVolume room_volume(ViewVolume v,Point2 origin) {
    for (int i=0;i<10;i++) {
        Plane *plane=i<6?v.planes+i:v.guard+(i-6);
        plane->bias+=plane->normal.x*origin.x+plane->normal.z*origin.z;
    }
    return v;
}
static inline float at_vertex(const Plane *p,const Vertex *a) {
    return p->bias+p->normal.x*a->x+p->normal.y*a->y+p->normal.z*a->z;
}
static inline float extreme(const Plane *p,const Bounds *b,bool largest) {
    Vec n=p->normal;
    float x=(n.x>0)==largest?b->hi.x:b->lo.x;
    float y=(n.y>0)==largest?b->hi.y:b->lo.y;
    float z=(n.z>0)==largest?b->hi.z:b->lo.z;
    return p->bias+n.x*x+n.y*y+n.z*z;
}
static inline int visibility(const ViewVolume *a,const Bounds *b) {
    for (unsigned i=0;i<6;i++)
        if (extreme(a->planes+i,b,true)<-.05f) return HIDDEN_CELL;
    for (unsigned i=0;i<4;i++)
        if (extreme(a->guard+i,b,false)<.001f) return RANGE_CELL;
    return VISIBLE_CELL;
}
static inline Vertex seam_vertex(const Vertex *inside,const Vertex *outside,float d,float e) {
    // Always approach an edge from its inside end, irrespective of winding.
    if (d==0) return *inside;
    float t=d/(d-e);
    unsigned color=0;
    for (int k=0;k<32;k+=8) {
        float a=(inside->color>>k)&255,b=(outside->color>>k)&255;
        color|=(unsigned)(a+t*(b-a)+.5f)<<k;
    }
#define BETWEEN(field) inside->field+t*(outside->field-inside->field)
    Vertex v={BETWEEN(u),BETWEEN(v),color,BETWEEN(x),BETWEEN(y),BETWEEN(z)};
#undef BETWEEN
    return v;
}
static inline unsigned clip_plane(const Plane *p,Vertex *dst,const Vertex *src,unsigned n) {
    unsigned out=0;
    const Vertex *a=src+n-1;
    float d=at_vertex(p,a);
    for (unsigned j=0;j<n;j++) {
        const Vertex *b=src+j;
        float e=at_vertex(p,b);
        if (d>0 && e<0) dst[out++]=seam_vertex(a,b,d,e);
        if (e>0 && d<0) dst[out++]=seam_vertex(b,a,e,d);
        if (e>=0) dst[out++]=*b;
        a=b; d=e;
    }
    return out;
}
// A triangle intersected with five half spaces has at most eight vertices.
// Return zero to keep the original indexed triangle. There is no reason to
// break a GE run for a triangle with no possible viewport coverage.
enum { MAX_POLYGON=8, MAX_PATCH=3*(MAX_POLYGON-2) };
static inline unsigned range_patch(const ViewVolume *view,const Vertex *v,const uint16_t *idx,Vertex *out) {
    const Vertex *a=v+idx[0],*b=v+idx[1],*c=v+idx[2];
    const Plane *near_plane=view->planes;
    float da=at_vertex(near_plane,a),db=at_vertex(near_plane,b),dc=at_vertex(near_plane,c);
    if (da<0 && db<0 && dc<0) return 0;
    // Usually every vertex is already safe.
    unsigned mask=0;
    for (unsigned i=0;i<4;i++) {
        const Plane *p=view->guard+i;
        if (at_vertex(p,a)<0 || at_vertex(p,b)<0 || at_vertex(p,c)<0) mask|=1u<<i;
    }
    if (!mask) return 0;
    for (unsigned i=1;i<6;i++) {
        const Plane *p=view->planes+i;
        if (at_vertex(p,a)<-.01f && at_vertex(p,b)<-.01f && at_vertex(p,c)<-.01f)
            return 0;
    }
    Vertex poly[2][MAX_POLYGON];
    poly[0][0]=*a; poly[0][1]=*b; poly[0][2]=*c;
    unsigned n=3,k=0;
    if (da<0 || db<0 || dc<0) {
        n=clip_plane(near_plane,poly[1],poly[0],3);
        if (n<3) return 0;
        k=1;
    }
    bool changed=false;
    for (unsigned i=0;i<4;i++) {
        if (!(mask&(1u<<i))) continue;
        const Plane *p=view->guard+i;
        unsigned j=0;
        while (j<n && at_vertex(p,&poly[k][j])>=0) j++;
        if (j==n) continue;
        n=clip_plane(p,poly[!k],poly[k],n);
        if (n<3) return 0;
        k=!k;
        changed=true;
    }
    if (!changed) return 0;
    for (unsigned i=2;i<n;i++) {
        *out++=poly[k][0]; *out++=poly[k][i-1]; *out++=poly[k][i];
    }
    return (n-2)*3;
}
