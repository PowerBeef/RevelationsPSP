#pragma once
#ifndef MEASURE
#define MEASURE(...) do {} while(0)
#endif
#include "../labels.h"
#include "route.h"
#include "animation.h"
#include "camera.h"
#include "lettering.h"

#ifndef EPISODE_STREAM
static const unsigned char *resource(const Pack *p,unsigned offset) { return bytes(p)+offset; }
static bool room_ready(const Pack *p,unsigned room) { (void)p; return room<7; }
#define texture_base resource
#define stream_fence() ((void)0)
#endif

static const unsigned teal=0xffc0df75, white=0xfff6f1e6, dark=0xe8211810, gold=0xff78cfff;
static const char *const names[]={"Boarding deck","Cargo hold","Passage","Storeroom","Lower passage","Dining room","Galley"};

static void line(int x, int y, int x2, int y2, unsigned color, int thickness) {
    int dx=x2-x, dy=y2-y;
    int n=abs(dx)>abs(dy)?abs(dx):abs(dy);
    if (!n) n=1;
    for (int i=0;i<=n;i++) rect(x+i*dx/n,y+i*dy/n,thickness,thickness,color);
}
static void chart(const Game *g, const Pack *p) {
    Route r=routes[g->pos.room];
    const Scene *s=area(p,g->pos.room);
    const Wall *edges=walls(p,s);
    float x0=240-r.center.x*r.scale, z0=134-r.center.z*r.scale;
    rect(0,0,W,H,0xf51c130d);
    caption(16,15,names[g->pos.room],white);
    caption(350,15,"Select   Return",teal);
    for (unsigned i=0;i<s->chart_count;i++) {
        const Wall *w=edges+i;
        line(x0+w->x*r.scale,z0+w->z*r.scale,x0+w->x2*r.scale,z0+w->z2*r.scale,0xff877766,2);
    }
    for (unsigned i=1;i<r.count;i++) {
        Point2 a=r.points[i-1],b=r.points[i];
        line(x0+a.x*r.scale,z0+a.z*r.scale,x0+b.x*r.scale,z0+b.z*r.scale,0xff668548,2);
    }
    for (unsigned i=0;i<DOOR_COUNT;++i) {
        if (doors[i].room!=g->pos.room) continue;
        rect(x0+doors[i].x*r.scale-4,z0+doors[i].z*r.scale-4,9,9,i%2?white:gold);
    }
    if (g->pos.room==6) {
        Point2 target=fighting(g)?(Point2){g->ooze.x,g->ooze.z}:drain;
        rect(x0+target.x*r.scale-4,z0+target.z*r.scale-4,9,9,gold);
    }
    float x=x0+g->pos.x*r.scale,y=z0+g->pos.z*r.scale;
    rect(x-3,y-3,7,7,teal);
    line(x,y,x+sinf(g->pos.yaw)*12,y-cosf(g->pos.yaw)*12,teal,2);
    caption(16,240,"You",teal);
    caption(73,240,g->pos.room==6?"Target":"Next hatch",gold);
    caption(188,240,"Return hatch",white);
}

// Elliptical falloff over the scene, below button prompts and status text.
static void vignette(const Game *g,Grade grade) {
    enum { SEGMENTS=32, STRIP=(SEGMENTS+1)*2 };
    static Point2 ellipse[SEGMENTS+1];
    if (!ellipse[0].x) {
        for (unsigned i=0;i<SEGMENTS;i++) {
            float a=i*(2*pi/SEGMENTS);
            ellipse[i]=(Point2){cosf(a),sinf(a)};
        }
        ellipse[SEGMENTS]=ellipse[0];
    }
    // A single strip covers the center and the rim without overlaps.
    // Use one continuous blend from normal to injured. Subtracting one
    // dark code directly from RGB565 costs a full red and blue step.
    Point *ring=sceGuGetMemory((2*STRIP+2)*sizeof(Point));
    float pain=limit((65.f-g->hp)/42.f,0,1);
    float pulse=.5f+.5f*sinf(g->tick*.17f);
    unsigned black=(grade.black&255)+(grade.black>>8&255)+(grade.black>>16&255);
    unsigned center=black*4;
    unsigned opacity=(unsigned)(118+black*2+(44+28*pulse)*pain);
    unsigned fill=mix_rgb(0x00080503,0x00040442,pain);
    for (unsigned i=0;i<=SEGMENTS;i++) {
        float x=ellipse[i].x,y=ellipse[i].z;
        Point mid={(center<<24)|fill,(short)(240+129*x),(short)(136+69*y),0,0};
        ring[2*i]=(Point){(center<<24)|fill,240,136,0,0};
        ring[2*i+1]=mid;
        ring[STRIP+2+2*i]=mid;
        ring[STRIP+3+2*i]=(Point){(opacity<<24)|fill,(short)(240+351*x),(short)(136+195*y),0,0};
    }
    ring[STRIP]=ring[STRIP-1];
    ring[STRIP+1]=ring[STRIP+2];
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
    MEASURE(++sample.effect_draws; sample.effect_vertices+=2*STRIP+2);
    sceGuDrawArray(GU_TRIANGLE_STRIP,GU_COLOR_8888|GU_VERTEX_16BIT|GU_TRANSFORM_2D,
                   2*STRIP+2,NULL,ring);
    sceGuDisable(GU_BLEND);
}

// Inset edges keep prompts readable against both the exposed deck and
// black corridors. PSP symbols are drawn here to match the live bindings.
static void plate(int x,int y,int w,int h,unsigned rim) {
    if (w<12 || h<12) return;
    rect(x+4,y,w-8,1,rim);
    rect(x+4,y+h-1,w-8,1,rim);
    rect(x,y+4,1,h-8,rim);
    rect(x+w-1,y+4,1,h-8,rim);
    rect(x+1,y+4,w-2,h-8,0xd70d0905);
    for (int j=1;j<=3;j++) {
        int dx=4-j;
        rect(x+dx,y+j,1,1,rim); rect(x+w-1-dx,y+j,1,1,rim);
        rect(x+dx,y+h-1-j,1,1,rim); rect(x+w-1-dx,y+h-1-j,1,1,rim);
        rect(x+dx+1,y+j,w-2-2*dx,1,0xd70d0905);
        rect(x+dx+1,y+h-1-j,w-2-2*dx,1,0xd70d0905);
    }
}
static const unsigned border=0xe3705a13,ice=0xffe5dfaf;
static void symbol(int x,int y,bool square) {
    if (square) {
        const unsigned pink=0xffd39cfc;
        rect(x-6,y-6,13,2,pink); rect(x-6,y+5,13,2,pink);
        rect(x-6,y-4,2,9,pink); rect(x+5,y-4,2,9,pink);
    } else {
        line(x-6,y-6,x+4,y+4,0xfff9c68d,2);
        line(x+4,y-6,x-6,y+4,0xfff9c68d,2);
    }
}
static void interact(int y,const char *text,bool square) {
    int w=44+text_width(text),x=240-w/2;
    plate(x,y,w,27,border);
    symbol(x+15,y+13,square);
    rect(x+27,y+6,1,15,border);
    caption(x+33,y+6,text,white);
}
static void inventory_strip(const Game *g) {
    plate(390,240,83,25,border);
    numbers(422,246,g->ammo,g->ammo<=2?gold:white);
    rect(429,245,1,15,border);
    numbers(464,246,g->reserve,ice);
}
static void first_person_marker(const Game *g) {
    if (g->fired) return;
    if (g->lock_focus && (!g->release || g->release<=LOCK_FRAMES-SHOT_TICKS)) {
        line(226,184,239,135,0x4f0b0cfa,3);
        line(227,184,240,136,0xd31f28ff,1);
    }
    rect(237,134,7,5,0x641018ff);
    rect(238,133,5,7,0x651018ff);
    rect(239,135,3,3,0xff2e50ff);
    rect(240,136,1,1,0xffc6e8ff);
}
static void combat_hud(const Game *g,bool close_view) {
    if (g->hurt) rect(0,0,W,H,(g->hurt*4u<<24)|0x1111a8);
    if (g->stage==GRABBED) {
        unsigned need=tap_target(g);
        bool ready=g->taps>=need;
        int radius=g->contact?16:14;
        for (int y=-radius;y<=radius;y++) {
            int dx=(int)sqrtf(radius*radius-y*y);
            rect(240-dx,181+y,dx*2+1,1,ready?teal:0xeff8f5ed);
            if (abs(y)<radius-2) {
                int r=(int)sqrtf((radius-2)*(radius-2)-y*y);
                rect(240-r,181+y,r*2+1,1,0xef17110d);
            }
        }
        symbol(240,181,false);
        plate(201,201,78,28,border);
        rect(208,221,64,3,0xff473429);
        rect(208,221,ready?64:64*g->taps/need,2,teal);
        rect(208,224,64*g->timer/GRAB_TICKS,1,0xff4642ed);
        const char *note=ready?"Escape":"Tap X";
        caption(240-text_width(note)/2,204,note,ready?teal:white);
        return;
    }
    if (g->stage==DYING && g->timer<DEATH_TICKS-30) interact(226,"Retry fight",false);
    if (paired(g->stage) || g->stage==FALL) return;
    plate(7,240,83,25,border);
    symbol(22,252,false);
    caption(36,245,"Melee",ice);
    inventory_strip(g);
    if (g->reload && !g->recoil) {
        plate(380,214,93,24,border);
        caption(391,218,"Reloading",teal);
    }
    if (g->stage==WINDUP && !g->slash) {
        plate(194,240,92,25,border);
        caption(205,245,"Move back",gold);
    }
    if (close_view) first_person_marker(g);
    else if ((g->focused || g->recoil) && !g->blade && !g->reload) {
        unsigned c=g->hit?gold:g->aimed?teal:white;
        int r=g->fired?12:7;
        for (int sign=-1;sign<=1;sign+=2) {
            rect(238+sign*r,135,5,2,c);
            rect(239,134+sign*r,2,5,c);
        }
    }
}

static void pause_menu(const Game *g) {
    rect(0,0,W,H,0x9916110c);
    plate(9,10,462,252,border);
    caption(25,23,"Into the Depths",white);
    rect(151,26,1,11,border);
    caption(166,23,names[g->pos.room],ice);
    caption(404,23,"Paused",teal);
    rect(25,48,430,1,border);
    rect(242,61,1,182,border);
    caption(25,58,"Controls",teal);
    static const char *const keys[]={"Stick","L + Stick","R","Circle","Cross","Triangle","Square","Select"};
    static const char *const actions[]={"Move and turn","Strafe","Run","Quick turn","Use or melee","Focus","Fire","Route map"};
    for (unsigned i=0;i<8;i++) {
        caption(25,82+21*i,keys[i],ice);
        caption(106,82+21*i,actions[i],white);
    }
    caption(258,58,"While paused",teal);
    caption(258,82,"Square",gold);   caption(337,82,"Load checkpoint",white);
    caption(258,103,"Triangle",gold);caption(337,103,"Restart section",white);
    caption(258,124,"Up",gold);      caption(337,124,"Skip to galley",white);
    rect(258,155,197,1,border);
    caption(258,168,"Tap Cross to escape",ice);
#ifdef PROFILE
    caption(258,208,"Select",gold); caption(337,208,"End log",white);
#endif
    caption(258,229,"Start",ice);   caption(337,229,"Resume",teal);
}

static void exploration_hud(const Game *g) {
    int door=near_door(g->pos);
    if (door==0 && g->lock_focus) {
        plate(7,240,80,25,border);
        symbol(22,252,!g->unlocked);
        caption(36,245,g->unlocked?"Open":"Fire",ice);
        inventory_strip(g);
        first_person_marker(g);
        return;
    }
    if (g->stage==LOST) {
        rect(0,0,W,H,0xb214101d);
        caption(195,114,"You are dead",white);
        interact(147,"Retry fight",false);
        return;
    }
    unsigned age=g->tick-g->arrived;
    const char *objective=NULL;
    if (g->pos.done) objective="Section complete";
    else if (age<150 && g->pos.room==0 && !g->unlocked) objective="Search for Chris";
    else if (age<120 && g->pos.room==6) objective="Find the drain";
    else if (age<95) objective=names[g->pos.room];
    if (objective) {
        plate(6,6,214,25,border);
        rect(17,16,6,6,gold); rect(18,17,4,4,0xff9bdcff);
        caption(31,11,objective,white);
    }
    if (door==0 && !g->unlocked) interact(208,"Break lock",true);
    else if (door>=0) interact(208,door%2?"Return":"Open",false);
    else if (at_drain(g)) interact(208,"Check drain",false);
    else if (!g->pos.room && !g->unlocked && age<90) {
        plate(277,240,196,25,border);
        caption(291,245,"Select  Map   Start  Help",ice);
    }
}
static void ui_game(const Game *g,const Pack *p,bool sound_ok,bool close_view) {
    used=ui_overflow=letter_count=0;
    typeface=(const Typeface *)(bytes(p)+p->lettering);
    if (g->fight>=REVEAL_TICKS && g->fight<REVEAL_TICKS+39)
        rect(0,0,W,H,((REVEAL_TICKS+39-g->fight)*4u<<24)|0x030305);
    if (g->fade) {
        int alpha=(12-abs((int)g->fade-12))*255/12;
        rect(0,0,W,H,(unsigned)alpha<<24);
    } else if (g->paused) pause_menu(g);
    else if (g->map) chart(g,p);
    else if (g->stage==REVEAL) {
        int which=inspection_line(g->fight);
        if (which>=0) {
            const char *line=inspection(p)->line[which];
            int w=text_width(line),x=(W-w)/2;
            rect(x-10,217,w+20,26,0x8e070809);
            caption(x+1,224,line,0xff040404);
            caption(x,223,line,white);
        }
        if (g->fight>DRAIN_DIM) {
            unsigned alpha=g->fight>=DRAIN_BLACK?255u:(g->fight-DRAIN_DIM)*255u/(DRAIN_BLACK-DRAIN_DIM);
            rect(0,0,W,H,alpha<<24);
        }
    } else {
        if (fighting(g) || g->stage==DYING || g->stage==FALL) combat_hud(g,close_view);
        else exploration_hud(g);
        if ((g->saved && !paired(g->stage)) || g->read_error || g->movie_error || g->failed || !sound_ok) {
            const char *note=g->read_error?"Room read error":g->failed?"Checkpoint error":
                             !sound_ok?"Audio unavailable":g->movie_error?"Movie unavailable":"Checkpoint saved";
            int x=460-text_width(note);
            plate(x-11,6,484-x,25,border);
            caption(x,11,note,(g->failed || g->read_error || g->movie_error || !sound_ok)?gold:teal);
        }
    }
    draw_interface();
}

#include "visibility.h"
typedef struct { unsigned color; float x,y,z; } Lit;
typedef struct { float x,z,dx,dz,y; } Frustum;
// T8 shares one ABGR palette across the full swizzled mip chain. The
// diagnostic pass changes only its colors, retaining the exact alpha.
static void bind_indexed(const Batch *b,const uint8_t *tex,const void *colors,int function) {
    sceGuClutMode(GU_PSM_8888,0,255,0);
    sceGuClutLoad(32,colors);
    unsigned levels=b->max_level&255;
    sceGuTexMode(GU_PSM_T8,levels,0,GU_TRUE);
    tex+=1024;
    for (unsigned m=0;m<=levels;m++) {
        unsigned w=b->w>>m,h=b->h>>m;
        sceGuTexImage(m,w,h,w,tex);
        tex+=w*h;
    }
    sceGuTexFunc(function,GU_TCC_RGBA);
    sceGuAlphaFunc(GU_GREATER,(b->max_level&WORLD_DECAL)?0:127,255);
    sceGuEnable(GU_ALPHA_TEST);
}
#ifdef CHECK_SURFACES
#include "coverage.h"
#endif
static void bind_map(const Pack *p,const Batch *b,unsigned *last) {
#ifdef CHECK_SURFACES
    coverage_bind(p,b,last);
    return;
#endif
    if (*last==b->tex) return;
    *last=b->tex;
    MEASURE(++sample.binds);
    const uint8_t *tex=texture_base(p,b->tex);
    if (b->max_level&WORLD_INDEXED) {
        bind_indexed(b,tex,tex,GU_TFX_MODULATE);
        return;
    }
    unsigned offset=0;
    bool cutout=b->max_level&256;
    unsigned levels=b->max_level&255;
    if (cutout) {
        sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA);
        sceGuAlphaFunc(GU_GREATER,127,255);
        sceGuEnable(GU_ALPHA_TEST);
    } else {
        sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGB);
        sceGuDisable(GU_ALPHA_TEST);
    }
    sceGuTexMode(cutout?GU_PSM_5551:GU_PSM_5650,levels,0,GU_TRUE);
    for (unsigned level=0;level<=levels;++level) {
        int w=b->w>>level,h=b->h>>level;
        sceGuTexImage(level,w,h,w,tex+offset);
        offset+=2*w*h;
    }
}

#if defined(EPISODE_STREAM) && !defined(CHECK_SURFACES) && !defined(DEFER_LEAD_MAP)
// In PPSSPP 2.0 Vulkan a first bind after the dining room can corrupt just
// the 256x256 level. Submit the complete chain before room textures. A bind
// alone is deferred until a draw. The normal clear covers this one pixel.
static void prepare_lead_map(const Pack *p) {
    static const Character pixel[2] __attribute__((aligned(16)))={
        {0,0,0xffffffff,0,0,0,0},{1,1,0xffffffff,1,1,0,0}
    };
    const Scene *actor=(const Scene *)(bytes(p)+p->actor);
    lead_map_pending=false;
    for (unsigned i=0;i<actor->count;i++) {
        const Batch *b=actor->batch+i;
        if (!(b->max_level&SUIT_MAP)) continue;
        unsigned last=0;
        sceGuEnable(GU_TEXTURE_2D);
        sceGuDisable(GU_DEPTH_TEST);
        bind_map(p,b,&last);
        sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_COLOR_8888|GU_VERTEX_16BIT|GU_TRANSFORM_2D,
                       2,NULL,pixel);
        MEASURE(++sample.effect_draws; sample.effect_vertices+=2);
        break;
    }
}
#endif

static inline void finish_scene(void) {
#ifdef PROFILE
    unsigned bytes_used=sceGuFinish();
    if (bytes_used>sample.list_bytes) sample.list_bytes=bytes_used;
#else
    sceGuFinish();
#endif
}

static Point2 render_origin;
static inline ScePspFVector3 render_point(float x,float y,float z) {
    return (ScePspFVector3){x-render_origin.x,y,z-render_origin.z};
}
#include "world.h"

#include "skin.h"
#include "actor_bounds.h"

// Each directional trigger shares one hinge. The paired room is already
// hidden by the fade when the leaf closes. No geometry owns game state.
#ifndef PROP_PASS
#define PROP_PASS(active) ((void)0)
#endif
static unsigned prop_draws;
// Both strips are referenced by the display list until the frame fence.
// Keep a separate stream and leave the actor budget untouched.
static Vertex falling[LOCK_VERTICES] __attribute__((aligned(64)));
static void drop_chain(const Pack *p,const Batch *parts,unsigned remaining) {
    const LockClip *clip=lock_clip(p);
    const Matrix *palette=clip->matrix[LOCK_FRAMES-remaining];
    unsigned k=0;
    for (unsigned j=0;j<2;j++) {
        const Vertex *src=(const Vertex *)resource(p,parts[j].vertices);
        for (unsigned n=0;n<parts[j].nv;n++,k++) {
            Vertex v=src[n];
            Vec q=link_position(palette,clip->links[k],(Vec){v.x,v.y,v.z});
            falling[k]=(Vertex){v.u,v.v,v.color,q.x,link_clearance(q.y),q.z};
        }
    }
    sceKernelDcacheWritebackRange(falling,sizeof falling);
}
// Evaluate the local model once for each scheduler instance. The GE uses
// one immutable room mesh for all three. Positions are the authored pivots.
static void fans(const Pack *p,const Game *g,const ViewVolume *view) {
    const FanBank *bank=(const FanBank *)(bytes(p)+p->fans);
    if (g->pos.room!=bank->room && !(g->fade>12 && g->fade<24 &&
            doors[g->target].landing.room==bank->room && room_ready(p,bank->room))) return;
    const Batch *b=&bank->batch;
    unsigned last=0;
    for (unsigned i=0;i<bank->count;i++) {
        Vec c=bank->rotors[i].position;
        Bounds box={{c.x-.51f,c.y-.51f,c.z-.16f},{c.x+.51f,c.y+.51f,c.z+.05f}};
        if (visibility(view,&box)==HIDDEN_CELL && !include_rejected()) continue;
        ScePspFVector3 pos=render_point(c.x,c.y,c.z);
        sceGumLoadIdentity();
        sceGumTranslate(&pos);
        sceGumRotateZ(fan_angle(bank,i,g->tick));
        bind_map(p,b,&last);
        sceGumDrawArray(GU_TRIANGLE_STRIP,WORLD_FLAGS|GU_INDEX_16BIT,b->ni,
                        resource(p,b->indices),resource(p,b->vertices));
        MEASURE(sample.prop_indices+=b->ni);
        ++prop_draws;
    }
    sceGumLoadIdentity();
}
static void hatches(const Pack *p,const Game *g,Frustum cam,const ViewVolume *view) {
#ifdef CHECK_SURFACES
    return; // Diagnostic captures include stage buffers only.
#endif
    const Prop *table=(const Prop *)(bytes(p)+p->props);
    prop_draws=0;
    PROP_PASS(true);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGB);
    sceGuEnable(GU_FRAGMENT_2X);
    for (unsigned i=0;i<8;i++) {
        bool chain=i==6,cover=i==7;
        if (cover) {
            if (g->pos.room!=6 || (g->stage!=QUIET && g->stage!=REVEAL)) continue;
        } else if (chain ? (g->pos.room!=0 || (g->unlocked && !g->release)) :
                          (i!=g->pos.room && i+1!=g->pos.room)) continue;
        const Prop *prop=cover?&inspection(p)->cover:table+i;
        float dx=prop->x-cam.x,dz=prop->z-cam.z;
        float dot=dx*cam.dx+dz*cam.dz;
        if (dot< -2 || fabsf(dx*cam.dz-dz*cam.dx)>1.35f*dot+4) continue;
        float angle=prop->yaw;
        if (i<6 && g->fade>12 && i==g->target/2 && room_ready(p,doors[g->target].landing.room)) {
            float t=(24-g->fade)/12.f;
            // Rotate away from the player, about the authored hinge.
            float side=(g->pos.x-prop->x)*sinf(angle)+(g->pos.z-prop->z)*cosf(angle);
            angle+=(side>0?1:-1)*1.58f*t*t*(3-2*t);
        }
        ScePspFVector3 pos=render_point(prop->x,prop->y,prop->z);
        sceGumLoadIdentity();
        sceGumTranslate(&pos);
        sceGumRotateY(angle);
        const Batch *items=(const Batch *)(bytes(p)+prop->offset);
        bool falling_now=chain && g->release;
        if (falling_now) drop_chain(p,items,g->release);
        unsigned last=0;
        for (unsigned j=0;j<prop->count;j++) {
            const Batch *b=items+j;
            if (last!=b->tex) {
                last=b->tex;
                unsigned offset=last;
                MEASURE(++sample.binds);
                sceGuTexMode(GU_PSM_5650,b->max_level,0,GU_TRUE);
                for (unsigned m=0;m<=b->max_level;m++) {
                    unsigned w=b->w>>m,h=b->h>>m;
                    sceGuTexImage(m,w,h,w,resource(p,offset));
                    offset+=2*w*h;
                }
            }
            const void *vertices=falling_now?(const void *)(falling+(j?items[0].nv:0)):
                                 (const void *)resource(p,b->vertices);
            sceGumDrawArray(GU_TRIANGLE_STRIP,GU_TEXTURE_32BITF|GU_COLOR_8888|
                GU_VERTEX_32BITF|GU_INDEX_16BIT|GU_TRANSFORM_3D,b->ni,
                resource(p,b->indices),vertices);
            MEASURE(sample.prop_indices+=b->ni);
            ++prop_draws;
        }
    }
    sceGumLoadIdentity();
    sceGuDisable(GU_FRAGMENT_2X);
    fans(p,g,view);
    PROP_PASS(false);
}

#include "atmosphere.h"

// Small depth-tested receivers around the original room fixtures. Keep
// the glow in world space so shelves, counters and actors occlude it.
static void receiver(Vec c,float rx,float ry,float rz,unsigned tint) {
    c.x-=render_origin.x;
    c.z-=render_origin.z;
    Vertex *q=sceGuGetMemory(4*sizeof *q);
    q[0]=(Vertex){0,0,tint,c.x-rx,c.y+ry,c.z-rz};
    q[1]=(Vertex){1,0,tint,c.x+rx,c.y+ry,c.z-rz};
    q[2]=(Vertex){0,1,tint,c.x-rx,c.y-ry,c.z+rz};
    q[3]=(Vertex){1,1,tint,c.x+rx,c.y-ry,c.z+rz};
    MEASURE(++sample.effect_draws; sample.effect_vertices+=4);
    sceGumDrawArray(GU_TRIANGLE_STRIP,WORLD_FLAGS,4,NULL,q);
}
static void fixtures(const Game *g,const Environment *e) {
    unsigned room=g->pos.room;
    // The light is emissive. Fogging a black edge adds the fog color as
    // a solid disc. Use the shared continuous falloff, with fog disabled.
    sceGuDisable(GU_FOG);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD,GU_ONE_MINUS_OTHER_COLOR,GU_FIX,0,0xffffff);
    sceGuDepthMask(GU_TRUE);
    sceGuTexMode(GU_PSM_8888,0,0,GU_TRUE);
    sceGuTexImage(0,LENS,LENS,LENS,spot);
    sceGuTexWrap(GU_CLAMP,GU_CLAMP);
    sceGuTexFilter(GU_LINEAR,GU_LINEAR);
    sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGB);
    MEASURE(++sample.binds);
    if (room==3) {
        // scr4_light is below the boxes. The narrow pool should remain
        // visible through a gap without bleeding onto the shelf above.
        receiver((Vec){-17.13f,-1.981f,134.25f},1.1f,0,2.2f,0xff5184c4);
        receiver((Vec){-17.13f,-1.51f,133.89f},1.03f,1.14f,0,0xff385375);
        receiver((Vec){-17.13f,-1.51f,133.89f},.24f,.66f,0,0xff9ed6fc);
    } else {
        receiver((Vec){-3.85f,-4.10f,143.03f},2.13f,1.37f,0,beam_tint(e->bloom,.24f,.58f,.63f));
        receiver((Vec){-3.85f,-3.87f,143.03f},.85f,.38f,0,beam_tint(e->bloom,.38f,.73f,.74f));
        receiver((Vec){-3.85f,-3.72f,143.03f},.51f,.071f,0,0xfff4ffa9);
        if (g->stage==REVEAL) {
            // Pulse underneath the center bars. The depth test keeps the
            // grate in front of the light at every camera angle.
            Vec fill={drain.x+1.30f,-5.99f,drain.z+.47f};
            // Multiply the incident light by the floor texture so grout
            // and the edge of the frame keep their contrast.
            sceGuBlendFunc(GU_ADD,GU_OTHER_COLOR,GU_FIX,0,0xffffff);
            receiver(fill,.91f,0,1.79f,0xffa3eeff);
            sceGuBlendFunc(GU_ADD,GU_ONE_MINUS_OTHER_COLOR,GU_FIX,0,0xffffff);
            receiver((Vec){drain.x,-5.974f,drain.z+.60f},1.88f,0,1.24f,0xff0c0405);
            float pulse=.5f+.5f*cosf((g->fight-47.f)*(2*pi/60.f));
            float size=.015f+.033f*pulse*pulse;
            Vec glint={drain.x-.074f,-6.052f,drain.z+.675f};
            receiver(glint,.065f+size,0,.065f+size,0xff642c16);
            receiver(glint,size,0,size,0xfffcb885);
        } else receiver((Vec){-2.02f,-5.94f,137.65f},1.57f,0,2.4f,0xff173042);
    }
    sceGuTexFilter(GU_LINEAR_MIPMAP_NEAREST,GU_LINEAR);
    sceGuTexWrap(GU_REPEAT,GU_REPEAT);
    sceGuDepthMask(GU_FALSE);
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_FOG);
}

static void draw_actor(const Pack *p,const Game *g,Frustum cam,int role,Agent a,unsigned model,
                       const Camera *lock) {
    sceGumLoadIdentity();
    if (lock) {
        // Share the animated hands with combat. Only the close-up pose
        // follows the padlock. World facing stays untouched.
        a.yaw=atan2f(cam.dx,-cam.dz);
        ScePspFVector3 eye=render_point(lock->eye.x,lock->eye.y,lock->eye.z);
        ScePspFVector3 pivot={.17f,-1.455f,-.135f};
        sceGumTranslate(&eye);
        sceGumRotateY(pi-a.yaw);
        sceGumRotateX(atan2f(lock->eye.y-lock->focus.y,lock->distance));
        sceGumTranslate(&pivot);
    } else {
        ScePspFVector3 at=render_point(a.x,a.y,a.z);
        sceGumTranslate(&at);
        sceGumRotateY(pi-a.yaw);
    }
    Vec lights[MAX_BONES],gloss[MAX_BONES];
    float side=role==0?-.46f:.56f;
    float x=-.46f*cam.dx+side*cam.dz,z=-.46f*cam.dz-side*cam.dx;
    float c=cosf(a.yaw),s=sinf(a.yaw);
    ActorLight tint=sample_light(p,area(p,g->pos.room),g->tick,a,role==2,(Vec){x,.69f,z});
    Vec local={-c*tint.dir.x-s*tint.dir.z,tint.dir.y,s*tint.dir.x-c*tint.dir.z};
    for (unsigned i=0;i<rig_at(p,model)->bones;i++)
        lights[i]=local_light(poses[role].current+i,local);
    bool highlights=role==2;
#ifndef NO_SUIT
    highlights|=role==0;
#endif
    if (highlights) {
        // The two actors can be on opposite sides of a close camera.
        // Use each actor's own eye vector in the local bind convention.
        Vec eye=unit_light((Vec){cam.x-a.x,cam.y-a.y-(role==2?1.52f:1.28f),cam.z-a.z});
        Vec halfway={local.x-c*eye.x-s*eye.z,local.y+eye.y,local.z+s*eye.x-c*eye.z};
        halfway=unit_light(halfway);
        for (unsigned i=0;i<rig_at(p,model)->bones;i++)
            gloss[i]=local_light(poses[role].current+i,halfway);
    }
    unsigned clip=poses[role].clip;
    unsigned variant=clip==MOTION_CLOSE?HAND_CLOSE:
                     (clip>=MOTION_HIT && clip<=MOTION_BREAK)?HAND_FREE:HAND_HELD;
#ifndef SIMPLE_LEAD
    if (!role) variant|=NEAR_BODY;
#endif
    mesh(p,(const Scene *)(bytes(p)+model),poses[role].current,lights,highlights?gloss:NULL,variant,tint);
}

static float head_height(const Pack *p,int role) {
    const Rig *r=rig_at(p,role==2?p->enemy:p->actor);
    return transformed(poses[role].current+r->head,r->head_bind).y;
}

static CameraTrack camera_track;
static inline void reset_view(void) {
    memset(poses,0,sizeof poses);
    camera_track=(CameraTrack){0};
}
static void pose_tick(const Pack *p,const Game *g) {
    bool enemy=g->stage>=PURSUE && g->stage!=CLEAR;
    for (int role=0;role<(enemy?3:2);role++) evaluate_pose(&poses[role],g,p,role);
    if (!enemy) poses[2].valid=false;
    camera_tick(&camera_track,g,p,head_height(p,0),enemy?head_height(p,2):0);
}

static void draw_game(const Pack *p, const Game *g, bool sound_ok) {
    sceGuStart(GU_DIRECT,list);
    stream_fence();
#if defined(EPISODE_STREAM) && !defined(CHECK_SURFACES) && !defined(DEFER_LEAD_MAP)
    if (lead_map_pending) prepare_lead_map(p);
#endif
#if defined(EPISODE_STREAM) && !defined(NO_DITHER)
    static const ScePspIMatrix4 dither={{-1,1,0,2},{2,0,1,-1},{0,2,-1,1},{1,-1,2,0}};
    sceGuSetDither(&dither);
    sceGuEnable(GU_DITHER);
#endif
    const Scene *s=area(p,g->pos.room);
    const Environment *env=environment(p,s);
    Grade grade=grade_at(env,(Vec){g->pos.x,g->y,g->pos.z});
    float fog_far=fog_end(grade);
    unsigned fog_color=0xff000000u|grade.fog;
    sceGuClearColor(fog_color);
#ifdef CHECK_SURFACES
    coverage_init(p);
    sceGuClearColor(0xff000000);
#endif
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_DEPTH_TEST);
    Progress pos=g->pos;
    bool enemy=g->stage>=PURSUE && g->stage!=CLEAR;
    Camera view=camera_track.view;
    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    float fov=camera_fov(g,view);
    float near_z=view.first_person?.105f:pos.room>=3?.14f:.11f;
    sceGumPerspective(fov,(float)W/H,near_z,58);
    // These enclosed rooms have no sky. Past the opaque fog endpoint the
    // clear color already matches the surface. Retain a meter of overlap.
    float visible_end=pos.room==3 || pos.room==4?fminf(58.f,fog_far+1.f):58.f;
    ViewVolume volume=view_volume(view.eye,view.focus,view.up,fov,near_z,visible_end);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    // Keep GE inputs small, particularly during the galley aim cut.
    // Large, nearly cancelling Z coordinates can invert depth ordering.
    render_origin=light_bank(p,s)->origin;
    ScePspFVector3 eye=render_point(view.eye.x,view.eye.y,view.eye.z);
    ScePspFVector3 focus=render_point(view.focus.x,view.focus.y,view.focus.z);
    ScePspFVector3 up={view.up.x,view.up.y,view.up.z};
    sceGumLookAt(&eye,&focus,&up);
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    float fx=focus.x-eye.x, fz=focus.z-eye.z, len=sqrtf(squared(fx,fz));
    Frustum cam={view.eye.x,view.eye.z,fx/len,fz/len,view.eye.y};
    submitted=0;
    reset_streams();
    patches.used=patches.restarts=patches.tested=patches.replaced=patches.emitted=0;
    MEASURE(sample.pose_us+=trace_lap());
    sky_layer(p,s,view,fov,near_z);
    sceGuEnable(GU_FOG);
    sceGuFog(grade.start,fog_far,fog_color);
    // Draw opaque props before variable room spans. This keeps the hatch
    // and chain independent of the preceding room's texture batches.
    hatches(p,g,cam,&volume);
    const Scene *neighbor=NULL;
    ViewVolume through;
    Grade next_grade=grade;
    float next_far=fog_far;
    if (g->fade>12 && g->fade<24 && room_ready(p,doors[g->target].landing.room)) {
        unsigned target=doors[g->target].landing.room;
        neighbor=area(p,target);
        // Inherit projection and guard planes. The neighboring room has
        // its own filter volume, including the reverse trip through a door.
        next_grade=grade_at(environment(p,neighbor),(Vec){g->pos.x,g->y,g->pos.z});
        next_far=fog_end(next_grade);
        float depth=target==3 || target==4?fminf(58.f,next_far+1.f):58.f;
        through=volume;
        through.planes[1].bias+=depth-visible_end;
        sceGuFog(next_grade.start,next_far,0xff000000u|next_grade.fog);
        draw_world(p,neighbor,&through,SOLID_LAYER);
        sceGuFog(grade.start,fog_far,fog_color);
    }
    draw_world(p,s,&volume,SOLID_LAYER);
    if (has_decals(neighbor) || has_decals(s)) {
#ifndef CHECK_SURFACES
        sceGuEnable(GU_BLEND);
        sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
#endif
        sceGuDepthMask(GU_TRUE);
        if (has_decals(neighbor)) {
            sceGuFog(next_grade.start,next_far,0xff000000u|next_grade.fog);
            draw_world(p,neighbor,&through,DECAL_LAYER);
            sceGuFog(grade.start,fog_far,fog_color);
        }
        if (has_decals(s)) draw_world(p,s,&volume,DECAL_LAYER);
        sceGuDepthMask(GU_FALSE);
        sceGuDisable(GU_BLEND);
    }
    sceGuDisable(GU_ALPHA_TEST);
    sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGB);
#ifdef CHECK_SURFACES
    coverage_end(visible_end,near_z);
    finish_scene();
    sceGuSync(0,0);
    return;
#endif
    sceGuDisable(GU_DITHER);
    if (g->stage!=REVEAL) flashlight(g,near_z,fov,env);
    if (pos.room==6 || pos.room==3) fixtures(g,env);
    // Actors own the next opaque pass.
    MEASURE(sample.clip_vertices=patches.emitted; sample.clip_tests=patches.tested;
            sample.replaced=patches.replaced; sample.fallbacks=patches.restarts;
            sample.prop_draws=prop_draws;
            sample.world_tri=submitted; sample.world_us=trace_lap());
    bool lock=g->lock_focus && view.first_person;
    bool show_lead=lock?view.distance>.82f:
                   view.first_person || view.distance>.55f || (view.tight && view.distance>.36f);
    bool show_partner=view.tight<.5f && squared(g->parker.x-pos.x,g->parker.z-pos.z)>.46f &&
                      squared(g->parker.x-view.eye.x,g->parker.z-view.eye.z)>1.35f;
    if (g->stage==REVEAL) show_lead=show_partner=false;
    Agent lead={pos.x,pos.z,g->y,pos.yaw,0,false};
    translucent_start();
    if (show_lead && !view.first_person) contact_shadow(p,s,lead,.39f,.49f);
    if (show_partner) contact_shadow(p,s,g->parker,.42f,.51f);
    if (enemy) contact_shadow(p,s,g->ooze,.43f,g->stage==FALL?.84f:.56f);
    translucent_end();
    sceGuEnable(GU_FRAGMENT_2X);
    if (show_lead) draw_actor(p,g,cam,0,lead,p->actor,lock?&view:NULL);
    if (show_partner && actor_visible(&volume,1,poses[1].current,g->parker))
        draw_actor(p,g,cam,1,g->parker,p->partner,NULL);
    if (enemy && actor_visible(&volume,2,poses[2].current,g->ooze))
        draw_actor(p,g,cam,2,g->ooze,p->enemy,NULL);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_FRAGMENT_2X);
    sceGuDisable(GU_FOG);
    if (!pos.room) {
        sceGumLoadIdentity();
        rain(g,view.eye);
    }
    check_streams();
    MEASURE(sample.transforms=skin_stats.calculated; sample.reused=skin_stats.reused;
            sample.rigid=skin_stats.rigid; sample.skin_limit=MAX_SKIN; sample.gloss_limit=MAX_SHEEN);
    MEASURE(sample.actors_us=trace_lap(); sample.skin=cursor; sample.gloss=gloss_count);
    vignette(g,grade);
    ui_game(g,p,sound_ok,view.first_person);
    MEASURE(sample.ui_vertices=used+letter_count;
            sample.ui_limit=sizeof ui/sizeof ui[0]+sizeof lettering/sizeof *lettering;
            if (ui_overflow) sample.errors|=32);
    finish_scene();
    MEASURE(sample.hud_us=trace_lap());
    sceGuSync(0,0);
    MEASURE(sample.fence_us=trace_lap());
}
