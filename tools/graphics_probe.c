// Host-only EP16 workload census. Run the actual draw decisions and animation,
// replacing GU entry points with counters. No GPU emulation or timing model.
// Only use a trusted pack produced locally by tools/episode.py.
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <assert.h>
#include "../runtime/episode/route.h"
#include "../runtime/episode/replay.h"

// Symbolic, deliberately NOT the PSP numeric ABI. Unknown calls fail to build.
enum { W=480,H=272,GU_LINES,GU_TRIANGLES,GU_TRIANGLE_FAN,GU_TRIANGLE_STRIP,GU_SPRITES,
       GU_TCC_RGB,GU_TCC_RGBA,GU_PSM_T4,GU_PSM_T8,GU_PSM_8888,GU_NEAREST,GU_TRUE,GU_FALSE,GU_PSM_5650,GU_PSM_5551,GU_TFX_MODULATE,
       GU_CLAMP,GU_REPEAT,GU_LINEAR,GU_LINEAR_MIPMAP_NEAREST,GU_LEQUAL,GU_OTHER_COLOR,GU_ONE_MINUS_OTHER_COLOR,
       GU_DITHER,GU_FOG,GU_DEPTH_TEST,GU_GREATER,GU_BLEND,GU_ADD,GU_REVERSE_SUBTRACT,GU_FIX,GU_EQUAL,GU_GEQUAL,
       GU_ALPHA_TEST,GU_FRAGMENT_2X,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,GU_TEXTURE_2D,
       GU_COLOR_BUFFER_BIT,GU_DEPTH_BUFFER_BIT,GU_MODEL,GU_VIEW,GU_PROJECTION,GU_DIRECT };
enum { GU_TEXTURE_32BITF=1,GU_COLOR_8888=2,GU_VERTEX_32BITF=4,GU_INDEX_16BIT=8,
       GU_VERTEX_16BIT=16,GU_TRANSFORM_2D=32,GU_TRANSFORM_3D=64,GU_TEXTURE_16BIT=128 };
typedef Vec ScePspFVector3;
static unsigned list[32768];
static bool drawing_props;
static _Alignas(16) unsigned char scratch[sizeof list];
static struct {
    unsigned draws, world_draws, world_indices, strips, strip_indices, panels, ui_vertices;
    unsigned texmode, teximage, unique_bytes, unique_mips, clut_bytes, wb_calls, wb_bytes, inline_bytes;
    const void *mip[512];
} counts;

static Vec eye_pos, forward, horizon, vertical;
static float tan_w, tan_h, near_dist, far_dist;
static Vec cross3(Vec a,Vec b) {
    return (Vec){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
static Vec norm3(Vec a) {
    float len=sqrtf(a.x*a.x+a.y*a.y+a.z*a.z);
    assert(len>.00001f);
    return (Vec){a.x/len,a.y/len,a.z/len};
}
static void sceGumLookAt(const Vec *eye,const Vec *target,const Vec *up) {
    eye_pos=*eye;
    forward=norm3((Vec){target->x-eye->x,target->y-eye->y,target->z-eye->z});
    horizon=norm3(cross3(forward,*up));
    vertical=cross3(horizon,forward);
}
static void sceGumPerspective(float fov,float aspect,float znear,float zfar) {
    tan_h=tanf(fov*pi/360);
    tan_w=tan_h*aspect;
    near_dist=znear;
    far_dist=zfar;
}
static void state(int value,...) { (void)value; }
#define sceGuStart state
#define sceGuEnable state
#define sceGuDisable state
#define sceGuAlphaFunc state
#define sceGuBlendFunc state
#define sceGuClear state
#define sceGuClearColor state
#define sceGuClearDepth state
#define sceGuDepthMask state
#define sceGuDepthFunc state
#define sceGuTexFunc state
#define sceGuTexWrap state
#define sceGuTexFilter state
#define sceGuSync state
#define sceGuFog state
#define sceGumMatrixMode state
#define sceGumRotateY state
#define sceGumRotateZ state
#define sceGumRotateX state
#define sceGumTranslate(a) ((void)(a))
#define sceGuFinish() ((void)0)
#define sceGumLoadIdentity() ((void)0)
static unsigned texture_format;
#define sceGuTexMode(f,...) (texture_format=(f),++counts.texmode)
#define sceGuClutMode state
static void sceGuClutLoad(unsigned blocks,const void *base) {
    assert(base && !((uintptr_t)base&15) && (blocks==1 || blocks==2 || blocks==32));
    // Track CLUT traffic separately from the image level address census.
    counts.clut_bytes+=32*blocks;
}

static void *sceGuGetMemory(unsigned n) {
    unsigned offset=counts.inline_bytes;
    counts.inline_bytes+=(n+3u)&~3u;
    assert(counts.inline_bytes<=sizeof scratch);
    return scratch+offset;
}
static void sceKernelDcacheWritebackRange(const void *addr,unsigned size) {
    assert(addr);
    counts.wb_bytes+=size;
    counts.wb_calls++;
}
static void sceGuTexImage(unsigned level,unsigned w,unsigned h,unsigned stride,const void *addr) {
    assert(stride==w && level<8 && !((uintptr_t)addr&15));
    counts.teximage++;
    for (unsigned i=0;i<counts.unique_mips;i++) if (counts.mip[i]==addr) return;
    assert(counts.unique_mips<sizeof counts.mip/sizeof counts.mip[0]);
    counts.mip[counts.unique_mips++]=addr;
    counts.unique_bytes+=texture_format==GU_PSM_T4?w*h/2:texture_format==GU_PSM_T8?w*h:2*w*h;
}
static void sceGuDrawArray(int prim,int flags,int n,const void *idx,const void *v) {
    assert(v && n>0 && n<=65535);
    counts.draws++;
    if (prim==GU_TRIANGLES && (flags&GU_TEXTURE_32BITF) && !drawing_props) {
        assert(n%3==0);
        counts.world_draws++;
        counts.world_indices+=n;
    } else if (prim==GU_TRIANGLE_STRIP && idx && !drawing_props) {
        counts.strips++;
        counts.strip_indices+=n;  // Includes degenerate and specular pass indices.
    } else if (prim==GU_TRIANGLE_STRIP && (flags&GU_TRANSFORM_3D) && n==4) {
        counts.panels++;
    } else if (prim==GU_SPRITES && (!(flags&GU_TEXTURE_16BIT) || texture_format==GU_PSM_T4)) counts.ui_vertices+=n;
}
#define PROP_PASS(active) (drawing_props=(active))
#define sceGumDrawArray sceGuDrawArray
#include "../runtime/episode/visibility.h"
static const Pack *catalog;
static unsigned hidden[2];
// Independent slow path. Project every vertex of every variant and item in
// each rejected pose. A single vertex near the inside halfspace is a failure.
static void confirm_hidden(unsigned role,const Matrix *pose,Agent a,const Plane *plane) {
    const Scene *s=(const Scene *)(bytes(catalog)+(role==1?catalog->partner:catalog->enemy));
    double c=cos(pi-a.yaw),sn=sin(pi-a.yaw);
    for (unsigned j=0;j<s->count;j++) {
        const Batch *b=s->batch+j;
        const BindVertex *v=(const BindVertex *)(bytes(catalog)+b->vertices);
        for (unsigned k=0;k<b->nv;k++) {
            Vec q=skinned(v+k,pose);
            double x=a.x+c*q.x+sn*q.z,y=a.y+q.y,z=a.z-sn*q.x+c*q.z;
            Vec n=plane->normal;
            assert(n.x*x+n.y*y+n.z*z+plane->bias<-.05);
        }
    }
    hidden[role-1]++;
}
#define CONFIRM_BOUNDS
#include "../runtime/episode/display.h"

// Offline thought experiment. Group the very same world triangles by source
// buffer and centroid cell. Test the complete 3D extent, including straddlers.
// A run is one hypothetical contiguous draw after repacking the index buffer.
typedef struct { unsigned buffer; int z,x; } Key;
typedef struct { Key key; Vec lo,hi; unsigned triangles; } Cell;
typedef struct { unsigned n; Cell *cells; } Partition;
typedef struct { unsigned triangles,draws,runs; } Estimate;

static int by_key(const void *aa,const void *bb) {
    const Key *a=&((const Cell*)aa)->key,*b=&((const Cell*)bb)->key;
    if (a->buffer!=b->buffer) return a->buffer<b->buffer?-1:1;
    return a->z!=b->z?a->z-b->z:a->x-b->x;
}
static void expand(Cell *c,Vec p) {
    c->lo=(Vec){fminf(c->lo.x,p.x),fminf(c->lo.y,p.y),fminf(c->lo.z,p.z)};
    c->hi=(Vec){fmaxf(c->hi.x,p.x),fmaxf(c->hi.y,p.y),fmaxf(c->hi.z,p.z)};
}
static Partition partition(const Pack *p,const Scene *s,unsigned width) {
    unsigned n=0;
    for (unsigned i=0;i<s->count;i++) n+=s->batch[i].ni/3;
    Cell *cells=calloc(n,sizeof *cells);
    assert(cells && n);
    unsigned j=0;
    for (unsigned i=0;i<s->count;i++) {
        const Batch *b=&s->batch[i];
        const Vertex *v=(const Vertex*)(bytes(p)+b->vertices);
        const uint16_t *ids=(const uint16_t*)(bytes(p)+b->indices)+b->first;
        assert(b->ni%3==0);
        for (unsigned k=0;k<b->ni;k+=3) {
            Cell *c=&cells[j++];
            float x=0,z=0;
            for (int h=0;h<3;h++) {
                assert(ids[k+h]<b->nv);
                Vertex a=v[ids[k+h]];
                if (!h) c->lo=c->hi=(Vec){a.x,a.y,a.z};
                else expand(c,(Vec){a.x,a.y,a.z});
                x+=a.x; z+=a.z;
            }
            c->key=(Key){b->vertices,(int)floorf(z/(3*width)),(int)floorf(x/(3*width))};
            c->triangles=1;
        }
    }
    qsort(cells,n,sizeof *cells,by_key);
    j=0;
    for (unsigned i=1;i<n;i++) {
        if (by_key(cells+j,cells+i)) { cells[++j]=cells[i]; continue; }
        expand(cells+j,cells[i].lo);
        expand(cells+j,cells[i].hi);
        cells[j].triangles++;
    }
    return (Partition){j+1,cells};
}
static Vec plane(float a,Vec axis,float sign) {
    return (Vec){a*forward.x+sign*axis.x,a*forward.y+sign*axis.y,a*forward.z+sign*axis.z};
}
static Estimate estimate(Partition part) {
    Vec normals[]={forward,plane(-1,forward,0),plane(tan_w,horizon,1),plane(tan_w,horizon,-1),
                   plane(tan_h,vertical,1),plane(tan_h,vertical,-1)};
    float bias[]={-near_dist,far_dist,0,0,0,0};
    unsigned last=0,run_indices=0;
    Estimate e={0};
    for (unsigned i=0;i<part.n;i++) {
        Cell c=part.cells[i];
        bool keep=true;
        for (int j=0;j<6;j++) {
            Vec a=normals[j];
            float x=a.x>0?c.hi.x:c.lo.x,y=a.y>0?c.hi.y:c.lo.y,z=a.z>0?c.hi.z:c.lo.z;
            float dist=(x-eye_pos.x)*a.x+(y-eye_pos.y)*a.y+(z-eye_pos.z)*a.z+bias[j];
            if (dist<-.05f) { keep=false; break; }
        }
        if (keep) {
            e.triangles+=c.triangles;
            e.draws++;
            // A material group can span multiple packed index ranges. Limit
            // runs to the GE count field even if a future room is denser.
            unsigned indices=c.triangles*3;
            assert(indices<=65535);
            if (last!=c.key.buffer || run_indices+indices>65535) {
                e.runs++;
                run_indices=0;
            }
            run_indices+=indices;
        }
        last=keep?c.key.buffer:0;
    }
    return e;
}

// Mirror the full smoke driver's map exercise, steering and initial idle.
// Compare frame count, peak and landmarks with the PPSSPP log in the report.
static Command controls(const Game *g,unsigned *point) {
    if (g->stage!=QUIET) return encounter_input(g);
    if (g->fade || g->pos.done) return (Command){0};
    const Route *r=&routes[g->pos.room];
    while (*point<r->count) {
        float dx=r->points[*point].x-g->pos.x,dz=r->points[*point].z-g->pos.z;
        if (squared(dx,dz)<.012f) { ++*point; continue; }
        float a=atan2f(dx,-dz)-g->pos.yaw;
        a=atan2f(sinf(a),cosf(a));
        return (Command){.run=true,.horizontal=limit(a/.081f,-1,1),.forward=fabsf(a)<.12f};
    }
    if (!g->pos.room && !g->unlocked) return (Command){.fire=true};
    return (Command){.use=true};
}

int main(int argc, char **argv) {
    if (argc!=1 && argc!=3) return 1;
    FILE *fp=fopen("build/Episode1/episode.bin","rb");
    if (!fp || fseek(fp,0,SEEK_END)) return 1;
    long size=ftell(fp);
    if (size<(long)sizeof(Pack) || size>(32<<20)) return 1;
    rewind(fp);
    Pack *p=malloc(size);
    if (!p || fread(p,1,size,fp)!=(size_t)size || p->size!=size || memcmp(p->magic,"EP16",4)) return 1;
    fclose(fp);
    build_lens();
    catalog=p;
    prepare_actor_bounds(p);
    Game g={0};
    if (!place(&g,p,start)) return 1;
    FILE *gates=fopen(argc==3?argv[1]:"build/graphics-audit/gates.csv","w");
    if (!gates) return 1;
    fputs("room,to,x,z\n",gates);
    for (unsigned i=0;i<DOOR_COUNT;i++) {
        const Door *d=doors+i;
        fprintf(gates,"%u,%u,%.9g,%.9g\n",d->room,d->landing.room,d->x,d->z);
    }
    if (fclose(gates)) return 1;
    FILE *views=fopen(argc==3?argv[2]:"build/graphics-audit/views.csv","w");
    if (!views) return 1;
    fputs("frame,room,ex,ey,ez,fx,fy,fz,rx,ry,rz,ux,uy,uz,tan_h,near,far\n",views);
    Partition parts[3]={0};
    const unsigned widths[]={6,3,2};
    unsigned point=1,done=0;
    puts("frame,room,stage,fade,map,unlocked,near,ammo,hp,save,draws,world_draws,world_triangles,"
         "actor_draws,actor_indices,panels,ui_vertices,tex_mode,tex_image,unique_mip_bytes,"
         "writebacks,writeback_bytes,inline_bytes,skin_slots,gloss_slots,prop_draws,"
         "clip_tests,replaced,clip_vertices,fallbacks,positions,reuse,rigid,hidden_partner,hidden_enemy,"
         "cells6,tri6,draw6,runs6,cells3,tri3,draw3,runs3,cells2,tri2,draw2,runs2,"
         "skin_limit,gloss_limit,clip_limit,clut_load_bytes");
    for (unsigned frame=1;frame<=4500;frame++) {
        unsigned room=g.pos.room;
        if (frame==8 || frame==12) advance(&g,p,(Command){.map=true});
        else if (frame>15) advance(&g,p,controls(&g,&point));
        if (room!=g.pos.room) point=1;
        if (g.save) g.saved=65; // Model the successful save HUD only. Never write a save.
        memset(&counts,0,sizeof counts);
        hidden[0]=hidden[1]=0;
        pose_tick(p,&g);
        draw_game(p,&g,true);
        // Estimates read cooked, room-local cells. The external projection
        // guard uses original stage geometry and expects a world camera.
        Vec eye=camera_track.view.eye;
        fprintf(views,"%u,%u,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g,%.9g\n",
                frame,g.pos.room,eye.x,eye.y,eye.z,forward.x,forward.y,forward.z,
                horizon.x,horizon.y,horizon.z,vertical.x,vertical.y,vertical.z,tan_h,near_dist,far_dist);
        assert(counts.world_indices==submitted*3 && !skin_stats.faults);
        assert(skin_stats.calculated+skin_stats.reused+skin_stats.rigid<=cursor);
        printf("%u,%u,%u,%u,%u,%u,%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u",
               frame,g.pos.room,g.stage,g.fade,g.map,g.unlocked,near_door(g.pos),g.ammo,g.hp,g.save,
               counts.draws,counts.world_draws,submitted,counts.strips,counts.strip_indices,counts.panels,
               counts.ui_vertices,counts.texmode,counts.teximage,counts.unique_bytes,counts.wb_calls,
               counts.wb_bytes,counts.inline_bytes,cursor,gloss_count);
        printf(",%u,%u,%u,%u,%u",prop_draws,patches.tested,patches.replaced,patches.emitted,patches.restarts);
        printf(",%u,%u,%u,%u,%u",skin_stats.calculated,skin_stats.reused,skin_stats.rigid,
               hidden[0],hidden[1]);
        for (int i=0;i<3;i++) {
            if (!parts[i].n || room!=g.pos.room) {
                free(parts[i].cells);
                parts[i]=partition(p,area(p,g.pos.room),widths[i]);
            }
            Estimate e=estimate(parts[i]);
            printf(",%u,%u,%u,%u",parts[i].n,e.triangles,e.draws,e.runs);
        }
        printf(",%u,%u,%u,%u\n",(unsigned)MAX_SKIN,(unsigned)MAX_SHEEN,
               (unsigned)(sizeof patches.vertices/sizeof(Vertex)),counts.clut_bytes);
        if (g.pos.done && ++done>12) break;
    }
    for (int i=0;i<3;i++) free(parts[i].cells);
    free(p);
    return done==13 && !ferror(stdout) && fclose(views)==0?0:1;
}
