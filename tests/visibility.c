#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../runtime/episode/visibility.h"

static void check_boxes(void) {
    ViewVolume a=view_volume((Vec){0,0,0},(Vec){0,0,-1},(Vec){0,1,0},45,.11f,58);
    Bounds cases[]={
        {{-10,-1,-3},{-9,1,-2}},{{9,-1,-3},{10,1,-2}},
        {{0,-8,-3},{0,-6,-2}},{{0,6,-3},{0,8,-2}},
        {{0,0,-.01f},{1,1,1}},{{0,0,-100},{1,1,-59}}
    };
    for (int i=0;i<6;i++) assert(visibility(&a,&cases[i])==HIDDEN_CELL);
    Bounds room={{-1,-1,-5},{1,1,-4}},inside={{-3,-1,-2},{3,1,0}};
    assert(visibility(&a,&room)==VISIBLE_CELL);
    assert(visibility(&a,&inside)==RANGE_CELL);
    // Roll must exchange the wide/narrow dimensions.
    Bounds high={{-.1f,2.3f,-5},{.1f,2.6f,-4.9f}};
    assert(visibility(&a,&high)==HIDDEN_CELL);
    a=view_volume((Vec){0,0,0},(Vec){0,0,-1},(Vec){1,0,0},45,.11f,58);
    assert(visibility(&a,&high)==VISIBLE_CELL);
    ViewVolume moved=view_volume((Vec){-12,0,148},(Vec){-12,0,147},(Vec){1,0,0},45,.11f,58);
    ViewVolume local=room_volume(moved,(Point2){-12,148});
    for (int j=0;j<10;j++) {
        Plane p=j<6?a.planes[j]:a.guard[j-6];
        Plane q=j<6?local.planes[j]:local.guard[j-6];
        assert(fabsf(p.bias-q.bias)<.0001f);
        assert(!memcmp(&p.normal,&q.normal,sizeof p.normal));
    }
    assert(visibility(&local,&high)==VISIBLE_CELL);
    assert(visibility(&local,&inside)==RANGE_CELL);
}

static void check_split(void) {
    ViewVolume cam=view_volume((Vec){0,0,0},(Vec){0,0,-1},(Vec){0,1,0},53,.14f,58);
    Vertex tri[]={{0,0,0xff000000,-4,-.1f,-.15f},{1,0,0xff0000ff,4,-.1f,-.15f},
                  {.5f,1,0xff00ff80,0,.1f,-.15f}};
    Vertex out[MAX_PATCH+1]={0};
    out[MAX_PATCH].color=0xdeadbeef;
    uint16_t indices[]={0,1,2};
    unsigned n=range_patch(&cam,tri,indices,out);
    assert(n>3 && n<=MAX_PATCH && !(n%3));
    for (unsigned i=0;i<n;i++) {
        const Vertex *v=&out[i];
        for (unsigned j=0;j<4;j++) assert(at_vertex(cam.guard+j,v)>-.00001f);
        assert(fabsf((v->x+4)/8-v->u)<.00001f);
        assert(fabsf((v->y+.1f)*5-v->v)<.00001f);
        assert(fabsf(255*v->v-((v->color>>8)&255))<1.01f);
        assert(v->color>>24==255);
    }
    for (unsigned i=0;i<n;i+=3) {
        Vertex a=out[i],b=out[i+1],c=out[i+2];
        assert((b.x-a.x)*(c.y-a.y)>(b.y-a.y)*(c.x-a.x));
    }
    assert(out[MAX_PATCH].color==0xdeadbeef);
    // The cut shared edge yields bit-identical attributes in either direction.
    Plane plane={{1,0,0},.66f};
    Vertex back[]={tri[1],tri[0],tri[2]},left[4],right[4];
    assert(clip_plane(&plane,left,tri,3)==4 && clip_plane(&plane,right,back,3)==4);
    assert(!memcmp(left+1,right+1,sizeof(Vertex)));
    tri[2].z=.4f;
    assert(!range_patch(&cam,tri,indices,out)); // Remaining strip is below the viewport.
    tri[0].y=tri[1].y=-.02f;
    n=range_patch(&cam,tri,indices,out);
    assert(n && n<=MAX_PATCH);
    for (unsigned i=0;i<n;i++) assert(out[i].z<=-.14f+.00001f);
}
int main(void) {
    check_boxes();
    check_split();
    puts("Six planes, roll, split seams, winding, UV, color and near range passed");
    return 0;
}
