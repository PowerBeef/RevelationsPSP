// Host sensitivity test for the PSP's projected XY range. Conservative at
// triangle granularity, no occlusion, float24 emulation, depth or actual GU.
// Input is a local pipe of native uint32 counts followed by float32 values.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct { float x,y,z; } Point;
typedef struct { Point eye,forward,right,up; float tan_y,near_z,far_z; } View;
typedef struct { double x,y,z; } V;
_Static_assert(sizeof(View)==15*4 && sizeof(Point)==3*4,"unexpected binary layout");

static double dot(Point a,V b) { return a.x*b.x+a.y*b.y+a.z*b.z; }

// X,Y are centred screen offsets times eye depth. Each clip plane is linear.
static double distance_to(V q,int plane,const View *cam) {
    switch (plane) {
        case 0: return q.z-cam->near_z;
        case 1: return cam->far_z-q.z;
        case 2: return 240*q.z+q.x;
        case 3: return 240*q.z-q.x;
        case 4: return 136*q.z+q.y;
        default:return 136*q.z-q.y;
    }
}

static int clip(const V *in,int n,V *out,int plane,const View *cam) {
    int k=0;
    V a=in[n-1];
    double u=distance_to(a,plane,cam);
    for (int i=0;i<n;i++) {
        V b=in[i];
        double v=distance_to(b,plane,cam);
        if ((u<0)!=(v<0)) {
            double t=u/(u-v);
            out[k++]=(V){a.x+t*(b.x-a.x),a.y+t*(b.y-a.y),a.z+t*(b.z-a.z)};
        }
        if (v>=0) out[k++]=b;
        a=b;
        u=v;
    }
    return k;
}

static double risk(const View *cam,const Point *tri,double focal,unsigned *candidates) {
    V p[2][16];
    int mask=0;
    for (int i=0;i<3;i++) {
        V d={(double)tri[i].x-cam->eye.x,(double)tri[i].y-cam->eye.y,(double)tri[i].z-cam->eye.z};
        V q={focal*dot(cam->right,d),focal*dot(cam->up,d),dot(cam->forward,d)};
        p[0][i]=q;
        if (q.z>=cam->near_z) mask|=1;
        if (fabs(q.x)>=2048*q.z || fabs(q.y)>=2048*q.z) mask|=2;
        if (q.z<=cam->far_z) mask|=4;
        if (q.x>=-240*q.z) mask|=8;
        if (q.x<=240*q.z) mask|=16;
        if (q.y>=-136*q.z) mask|=32;
        if (q.y<=136*q.z) mask|=64;
    }
    if (mask!=127) return 0;
    int n=clip(p[0],3,p[1],0,cam);
    int outside=0;
    for (int i=0;i<n;i++) {
        V q=p[1][i];
        if (fabs(q.x)>=2048*q.z || fabs(q.y)>=2048*q.z) outside=1;
    }
    if (!outside) return 0;
    ++*candidates;
    // Flag the whole input triangle even when only part of its near-clipped
    // quad may be discarded. Clip a reference polygon to the actual screen.
    for (int j=1;j<6 && n>=3;j++) n=clip(p[j&1],n,p[(j+1)&1],j,cam);
    if (n<3) return 0;
    double area=0;
    V a=p[0][n-1];
    for (int i=0;i<n;i++) {
        V b=p[0][i];
        area+=(a.x*b.y-a.y*b.x)/(a.z*b.z);
        a=b;
    }
    return .5*fabs(area);
}

int main(void) {
    uint32_t sizes[2];
    if (fread(sizes,sizeof sizes,1,stdin)!=1 || !sizes[0] || !sizes[1] ||
        sizes[0]>10000 || sizes[1]>500000) return 1;
    View *cams=malloc(sizes[0]*sizeof(View));
    Point *pts=malloc(sizes[1]*3*sizeof(Point));
    if (!cams || !pts || fread(cams,sizeof(View),sizes[0],stdin)!=sizes[0] ||
        fread(pts,3*sizeof(Point),sizes[1],stdin)!=sizes[1] || fgetc(stdin)!=EOF) return 1;
    unsigned frames=0,peak=0,max_candidates=0;
    unsigned long long hits=0;
    double max_area=0;
    for (unsigned i=0;i<sizes[0];i++) {
        View *c=cams+i;
        if (!(c->tan_y>0 && c->near_z>0 && c->far_z>c->near_z)) return 1;
        double focal=136./c->tan_y;
        unsigned count=0,candidates=0;
        for (unsigned t=0;t<sizes[1];t++) {
            double area=risk(c,pts+t*3,focal,&candidates);
            if (area>=.5) {
                count++;
                if (area>max_area) { max_area=area; peak=i; }
            }
        }
        if (candidates>max_candidates) max_candidates=candidates;
        if (count) frames++;
        hits+=count;
    }
    free(cams);
    free(pts);
    printf("%u %llu %.3f %u %u\n",frames,hits,max_area,peak,max_candidates);
    return 0;
}
