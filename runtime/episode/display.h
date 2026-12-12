#pragma once
#include "../labels.h"
#include "route.h"
#include "animation.h"
#include "camera.h"

static const unsigned teal=0xffc0df75, white=0xfff6f1e6, dark=0xe8211810, gold=0xff78cfff;
static const char *const names[]={"BOARDING DECK","CARGO HOLD","PASSAGE","STOREROOM","LOWER PASSAGE","DINING ROOM","GALLEY"};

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
    label(16,15,names[g->pos.room],white);
    label(322,15,"SELECT    RETURN",teal);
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
    label(16,246,"YOU",teal);
    label(73,246,g->pos.room==6?"TARGET":"NEXT HATCH",gold);
    label(188,246,"RETURN HATCH",white);
}

// Elliptical falloff over the scene, below button prompts and status text.
static void vignette(const Game *g) {
    enum { SEGMENTS=40 };
    Point *ring=sceGuGetMemory((SEGMENTS+1)*2*sizeof(Point));
    float pain=limit((65.f-g->hp)/42.f,0,1);
    float pulse=.5f+.5f*sinf(g->tick*.17f);
    unsigned opacity=(unsigned)(136+(48+30*pulse)*pain);
    unsigned red=(unsigned)(6+pain*42);
    for (unsigned i=0;i<=SEGMENTS;i++) {
        float a=i*(2*pi/SEGMENTS),x=cosf(a),y=sinf(a);
        ring[2*i]=(Point){0x00030507,(short)(240+129*x),(short)(136+69*y),0,0};
        ring[2*i+1]=(Point){(opacity<<24)|0x040409|red,(short)(240+351*x),(short)(136+195*y),0,0};
    }
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
    sceGumDrawArray(GU_TRIANGLE_STRIP,GU_COLOR_8888|GU_VERTEX_16BIT|GU_TRANSFORM_2D,
                    (SEGMENTS+1)*2,NULL,ring);
    sceGuDisable(GU_BLEND);
}

static void combat_hud(const Game *g) {
    // Keep the action readable at 480x272. The prompt is at the same
    // normalized height as the 3DS indicator and uses PSP Cross.
    if (g->hurt) rect(0,0,W,H,(g->hurt*4u<<24)|0x1111a8);
    unsigned depth=g->hp<=35?20:g->hp<=60?10:0;
    for (unsigned i=0;i<depth;i+=3) {
        unsigned tint=((depth-i)*4u<<24)|0x0a0a56;
        rect(i,i,W-2*i,3,tint);
        rect(i,H-3-i,W-2*i,3,tint);
        rect(i,i+3,3,H-2*i-6,tint);
        rect(W-i-3,i+3,3,H-2*i-6,tint);
    }
    if (g->stage==GRABBED) {
        unsigned need=tap_target(g);
        bool ready=g->taps>=need;
        int pulse=g->contact?2:0;
        for (int y=-16-pulse;y<=16+pulse;y++) {
            int dx=(int)sqrtf((16+pulse)*(16+pulse)-y*y);
            rect(240-dx,181+y,dx*2+1,1,ready?teal:0xd2f8f5ed);
            if (abs(y)<14+pulse) {
                int r=(int)sqrtf((14+pulse)*(14+pulse)-y*y);
                rect(240-r,181+y,r*2+1,1,0xc5221915);
            }
        }
        line(232,173,246,187,white,3);
        line(246,173,232,187,white,3);
        rect(207,204,66,7,dark);
        rect(208,205,ready?64:64*g->taps/need,3,teal);
        rect(208,209,64*g->timer/GRAB_TICKS,1,0xff4642ed);
        rect(198,214,84,16,0xb41a1614);
        label(204,217,ready?"BREAKING ":"TAP CROSS",ready?teal:white);
        return;
    }
    if (g->stage==DYING && g->timer<DEATH_TICKS-30)
        label(164,242,"CROSS   RETRY FIGHT",white);
    if (paired(g->stage) || g->stage==FALL) return;
    rect(10,241,110,21,dark);
    rect(14,246,4,11,teal);
    label(24,246,"CROSS MELEE",white);
    rect(338,241,132,21,dark);
    for (unsigned k=0;k<10;k++) rect(345+12*k,248,9,6,k<g->ammo?gold:0xff52483f);
    if (g->reload && !g->recoil) {
        rect(338,220,132,18,dark);
        label(366,224,"RELOADING",teal);
    }
    if (g->stage==WINDUP && !g->slash) {
        rect(179,241,122,20,dark);
        label(192,246,"MOVE BACK",gold);
    }
    if ((g->focused || g->recoil) && !g->blade && !g->reload) {
        unsigned c=g->hit?gold:g->aimed?teal:white;
        int r=g->fired?12:7;
        for (int sign=-1;sign<=1;sign+=2) {
            rect(238+sign*r,135,5,2,c);
            rect(239,134+sign*r,2,5,c);
        }
    }
}

static void ui_game(const Game *g, const Pack *p, bool sound_ok) {
    used=0;
    if (g->pos.room!=0 && g->pos.room!=6) rect(0,0,W,H,0x43241d0d);
    if (g->pos.room==0 && !g->paused && !g->map) {
        rect(0,0,W,H,0x8b22180c);
        // Fine windblown rain over the exposed boarding area.
        for (unsigned j=0;j<85;j++) {
            unsigned wind=g->tick*(j%3+1);
            int x=(j*137u+wind)%W, y=(j*j*19u+wind*6u)%H;
            rect(x,y,1,3+j%5,0x17dac4aa);
        }
    }
    if (g->fight>=REVEAL_TICKS && g->fight<REVEAL_TICKS+39)
        rect(0,0,W,H,((REVEAL_TICKS+39-g->fight)*4u<<24)|0x030305);
    if (g->paused) {
        rect(0,0,W,H,0x9916110c);
        rect(82,22,316,228,dark);
        rect(82,22,3,228,teal);
        label(103,38,"INTO THE DEPTHS       PAUSED",teal);
        label(103,63,"STICK     MOVE AND TURN",white);
        label(103,80,"L STICK   STRAFE",white);
        label(103,97,"R HOLD    RUN",white);
        label(103,114,"CIRCLE    QUICK TURN",white);
        label(103,131,"CROSS     INTERACT",white);
        label(103,148,"SELECT    ROUTE MAP",white);
        label(103,176,"SQUARE    LOAD CHECKPOINT",gold);
        label(103,193,"TRIANGLE  RESTART SECTION",gold);
        label(103,161,"SQUARE FIRE   TRIANGLE FOCUS",white);
        label(103,210,"UP        SKIP TO GALLEY",gold);
        label(103,228,"START     RESUME",teal);
    } else if (g->map) chart(g,p);
    else {
        if (fighting(g) || g->stage==DYING || g->stage==FALL) combat_hud(g);
        else {
            rect(10,10,129,22,dark);
            rect(10,10,3,22,teal);
            label(21,16,names[g->pos.room],white);
        }
        if ((g->saved && !paired(g->stage)) || g->failed || !sound_ok) {
            rect(300,10,170,22,dark);
            label(309,16,g->failed?"CHECKPOINT ERROR":g->saved?"CHECKPOINT SAVED":"AUDIO UNAVAILABLE",
                  g->failed?gold:teal);
        }
        if (fighting(g) || g->stage==DYING || g->stage==FALL) { flush_ui(); return; }
        int door=near_door(g->pos);
        const char *prompt=g->pos.done?"SECTION COMPLETE":g->pos.room==0?"SEARCH FOR CHRIS":
                          g->pos.room==6?"FIND THE DRAIN":"REACH THE NEXT HATCH";
        if (door>=0) prompt=door%2?"CROSS   RETURN":"CROSS   ENTER";
        if (door==0 && !g->unlocked) prompt="SQUARE   BREAK LOCK";
        if (at_drain(g)) prompt="CROSS   CHECK DRAIN";
        if (g->stage==REVEAL) prompt="MOVEMENT IN THE GALLEY";
        if (g->stage==LOST) {
            rect(0,0,W,H,0xb214101d);
            label(189,115,"YOU ARE DEAD",gold);
            label(156,143,"CROSS   RETRY FIGHT",white);
        } else {
            rect(10,240,200,22,dark);
            label(20,246,prompt,door>=0 || at_drain(g) || g->stage==WINDUP?gold:teal);
            rect(285,240,185,22,dark);
            label(295,246,"SELECT MAP  START HELP",white);
        }
    }
    if (g->fade) {
        int alpha=(12-abs((int)g->fade-12))*255/12;
        rect(0,0,W,H,(unsigned)alpha<<24);
    }
    flush_ui();
}

typedef struct { float u,v; unsigned color; float x,y,z; } Vertex;
static Vertex skin[MAX_SKIN] __attribute__((aligned(16)));
static unsigned cursor;
static ActorPose poses[3] __attribute__((aligned(16)));

typedef struct { unsigned color; float x,y,z; } Lit;
typedef struct { float x,z,dx,dz; } Frustum;
static Lit sheen[2048] __attribute__((aligned(16)));
static unsigned gloss_count;
static unsigned submitted;
static void mesh(const Pack *p, const Scene *s, const Matrix *player, Frustum cam,
                 const Vec *lights,const Vec *gloss,unsigned variant) {
    unsigned last_texture=0;
    for (unsigned i=0; i<s->count; i++) {
        const Batch *b=s->batch+i;
        if (player && !active_batch(b,variant)) continue;
        if (!player) {
            float x=b->x-cam.x,z=b->z-cam.z;
            float forward=x*cam.dx+z*cam.dz;
            float across=fabsf(x*cam.dz-z*cam.dx);
            // Wide horizontal guard band includes the downward camera tilt.
            if (forward < -b->radius-2 || across>1.15f*forward+1.6f*b->radius+3) continue;
            submitted+=b->ni/3;
        }
        if (b->tex!=last_texture) {
            last_texture=b->tex;
            unsigned offset=b->tex;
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
                sceGuTexImage(level,w,h,w,bytes(p)+offset);
                offset+=2*w*h;
            }
        }
        const Vertex *vertices=(const Vertex *)(bytes(p)+b->vertices);
        Lit *coat=NULL;
        if (gloss && gloss_count+b->nv<=sizeof sheen/sizeof sheen[0]) {
            coat=sheen+gloss_count;
            gloss_count+=(b->nv+1)&~1u;
        }
        if (player) {
            const BindVertex *src=(const BindVertex *)vertices;
            if (cursor+b->nv>sizeof skin/sizeof skin[0]) return;
            Vertex *dst=skin+cursor;
            for (unsigned j=0;j<b->nv;j++) {
                Vec q=skinned(src+j,player);
                dst[j]=(Vertex){src[j].u,src[j].v,shade(src+j,lights,gloss!=NULL),q.x,q.y,q.z};
                if (coat) {
                    const BindVertex *v=src+j;
                    float f=diffuse(v,gloss[v->a]);
                    if (v->weight) f+=v->weight*(diffuse(v,gloss[v->b])-f);
                    f=limit(f,0,1);
                    f*=f; f*=f;
                    unsigned shine=(unsigned)(24*f+126*f*f*f);
                    coat[j]=(Lit){0xff000000u|shine*0x010101u,q.x,q.y,q.z};
                }
            }
            sceKernelDcacheWritebackRange(dst,b->nv*sizeof *dst);
            if (coat) sceKernelDcacheWritebackRange(coat,b->nv*sizeof *coat);
            cursor+=(b->nv+1)&~1u;
            vertices=dst;
        }
        sceGumDrawArray(player?GU_TRIANGLE_STRIP:GU_TRIANGLES,GU_TEXTURE_32BITF|GU_COLOR_8888|
            GU_VERTEX_32BITF|GU_INDEX_16BIT|GU_TRANSFORM_3D,b->ni,bytes(p)+b->indices,vertices);
        if (coat) {
            // Specular pass on the two wet enemy batches. Reuse the skinned
            // positions and depth so the highlight never shines through Jill.
            sceGuDisable(GU_TEXTURE_2D);
            sceGuEnable(GU_BLEND);
            sceGuBlendFunc(GU_ADD,GU_FIX,GU_FIX,0xffffff,0xffffff);
            sceGuDepthFunc(GU_EQUAL);
            sceGumDrawArray(GU_TRIANGLE_STRIP,GU_COLOR_8888|GU_VERTEX_32BITF|
                GU_INDEX_16BIT|GU_TRANSFORM_3D,b->ni,bytes(p)+b->indices,coat);
            sceGuDepthFunc(GU_GEQUAL);
            sceGuDisable(GU_BLEND);
            sceGuEnable(GU_TEXTURE_2D);
        }
    }
}

static void panel(const Door *d,float y,float left,float right,float low,float high,
                  float depth,unsigned color) {
    unsigned i=d-doors;
    depth+=(i%2?-.12f:.12f)*(i>=8?-1:1);
    Lit *q=sceGuGetMemory(4*sizeof *q);
    for (int i=0;i<4;i++) {
        float t=(i&1)?right:left;
        q[i]=(Lit){color,d->x+(d->side?depth:t),y+(i<2?low:high),
            d->z+(d->side?t:depth)};
    }
    sceGumDrawArray(GU_TRIANGLE_STRIP,GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D,4,NULL,q);
}

static void hatches(const Game *g) {
    sceGuDisable(GU_TEXTURE_2D);
    for (unsigned i=0;i<DOOR_COUNT;i++) {
        const Door *d=&doors[i];
        if (d->room!=g->pos.room) continue;
        float y=i==0?.3f:i<4?0:i<8?-2.f:-6.f;
        float step=(i%2?-.035f:.035f)*(i>=8?-1:1);
        float shift=(g->fade && i==g->target)?(24-g->fade)*.105f:0;
        panel(d,y,-.69f,.69f,0,2.22f,0,0xff191612);
        panel(d,y,-.59f+shift,.59f+shift,.02f,2.14f,step,0xff544b40);
        for (int k=0;k<4;k++)
            panel(d,y,-.49f+shift,.49f+shift,.17f+.5f*k,.6f+.5f*k,2*step,0xff39322b);
        panel(d,y,-.45f+shift,-.18f+shift,.9f,1.01f,3*step,0xffa9a6a0);
        panel(d,y,-.18f,.18f,2.02f,2.13f,4*step,i%2?white:teal);
        if (!i && !g->unlocked) {
            panel(d,y,-.58f,.58f,.08f,2.05f,4*step,0xff28477f);
            for (int j=-9;j<=9;j++) {
                float x=j*.064f;
                for (int k=-1;k<=1;k+=2) {
                    float h=1.11f+k*.45f*x;
                    panel(d,y,x-.052f,x+.052f,h-.03f,h+.03f,5*step,0xff292827);
                    panel(d,y,x-.04f,x+.04f,h-.018f,h+.018f,6*step,j%2?white:0xff8b8981);
                }
            }
            panel(d,y,-.075f,.075f,1.05f,1.21f,7*step,white);
            panel(d,y,-.04f,.04f,1.05f,1.18f,8*step,0xff292827);
            panel(d,y,-.098f,.098f,.87f,1.09f,9*step,0xff2929be);
            panel(d,y,-.018f,.018f,.92f,1.f,10*step,0xff111111);
        }
    }
    sceGuEnable(GU_TEXTURE_2D);
}

static void shadow(const Game *g) {
    Lit *q=sceGuGetMemory(18*sizeof *q);
    q[0]=(Lit){0x9c090807,g->pos.x,g->y+.035f,g->pos.z};
    for (int i=1;i<=17;i++) {
        float a=(i-1)*pi/8;
        q[i]=(Lit){0x00090807,g->pos.x+.36f*cosf(a),g->y+.035f,g->pos.z+.4f*sinf(a)};
    }
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
    sceGuDepthMask(GU_TRUE);
    sceGumDrawArray(GU_TRIANGLE_FAN,GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D,18,NULL,q);
    sceGuDepthMask(GU_FALSE);
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_TEXTURE_2D);
}

// The original galley has a cyan lamp above the rear sink. Keep the
// glow in world space, behind the actors and the foreground counters.
static void galley_lamp(void) {
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD,GU_FIX,GU_FIX,0xffffff,0xffffff);
    sceGuDepthMask(GU_TRUE);
    for (int i=0;i<2;i++) {
        Lit *q=sceGuGetMemory(18*sizeof *q);
        float x=-3.4f,y=i?-3.78f:-4.01f,z=143.34f;
        float rx=i?.58f:1.45f,ry=i?.21f:1.02f;
        q[0]=(Lit){i?0xff686321:0xff514b09,x,y,z};
        for (int j=0;j<=16;j++)
            q[j+1]=(Lit){0xff000000,x+rx*cosf(j*pi/8),y+ry*sinf(j*pi/8),z};
        sceGumDrawArray(GU_TRIANGLE_FAN,GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D,18,NULL,q);
    }
    sceGuDepthMask(GU_FALSE);
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_TEXTURE_2D);
}

static void draw_actor(const Pack *p,Frustum cam,int role,Agent a,unsigned model) {
    sceGumLoadIdentity();
    ScePspFVector3 at={a.x,a.y,a.z};
    sceGumTranslate(&at);
    sceGumRotateY(pi-a.yaw);
    Vec lights[MAX_BONES],gloss[MAX_BONES];
    float x=-.46f*cam.dx+.56f*cam.dz,z=-.46f*cam.dz-.56f*cam.dx;
    float c=cosf(a.yaw),s=sinf(a.yaw);
    Vec local={-c*x-s*z,.69f,s*x-c*z};
    for (unsigned i=0;i<rig_at(p,model)->bones;i++)
        lights[i]=local_light(poses[role].current+i,local);
    if (role==2) {
        Vec halfway={local.x+c*cam.dx+s*cam.dz,local.y+.28f,local.z-s*cam.dx+c*cam.dz};
        float k=1.f/sqrtf(squared(halfway.x,halfway.z)+halfway.y*halfway.y);
        halfway=(Vec){halfway.x*k,halfway.y*k,halfway.z*k};
        for (unsigned i=0;i<rig_at(p,model)->bones;i++)
            gloss[i]=local_light(poses[role].current+i,halfway);
    }
    unsigned clip=poses[role].clip;
    unsigned variant=clip==MOTION_CLOSE?HAND_CLOSE:
                     (clip>=MOTION_HIT && clip<=MOTION_BREAK)?HAND_FREE:HAND_HELD;
    mesh(p,(const Scene *)(bytes(p)+model),poses[role].current,cam,lights,role==2?gloss:NULL,variant);
}

static float head_height(const Pack *p,int role) {
    const Rig *r=rig_at(p,role==2?p->enemy:p->actor);
    return transformed(poses[role].current+r->head,r->head_bind).y;
}

static void draw_game(const Pack *p, const Game *g, bool sound_ok) {
    sceGuStart(GU_DIRECT,list);
    sceGuClearColor(0xff281908);
    sceGuClearDepth(0);
    sceGuClear(GU_COLOR_BUFFER_BIT | GU_DEPTH_BUFFER_BIT);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_DEPTH_TEST);
    Progress pos=g->pos;
    bool enemy=g->stage!=QUIET && g->stage!=CLEAR;
    for (int role=0;role<(enemy?3:2);role++) evaluate_pose(&poses[role],g,p,role);
    if (!enemy) poses[2].valid=false;
    Camera view=camera(g,p,head_height(p,0),enemy?head_height(p,2):0);
    const Scene *s=area(p,pos.room);
    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    float fov=view.first_person?38:enemy?48-9*view.tight:pos.room==0?49:53;
    sceGumPerspective(fov,(float)W/H,
                      view.first_person?.105f:pos.room>=3?.14f:.11f,58);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    ScePspFVector3 eye={view.eye.x,view.eye.y,view.eye.z};
    ScePspFVector3 focus={view.focus.x,view.focus.y,view.focus.z};
    ScePspFVector3 up={view.up.x,view.up.y,view.up.z};
    sceGumLookAt(&eye,&focus,&up);
    sceGumMatrixMode(GU_MODEL);
    sceGumLoadIdentity();
    sceGuEnable(GU_FOG);
    if (pos.room==6) sceGuFog(3,14,0xff15100e);
    else sceGuFog(2,16,0xff281908);
    float fx=focus.x-eye.x, fz=focus.z-eye.z, len=sqrtf(squared(fx,fz));
    Frustum cam={eye.x,eye.z,fx/len,fz/len};
    submitted=cursor=gloss_count=0;
    mesh(p,s,NULL,cam,NULL,NULL,0);
    hatches(g);
    shadow(g);
    sceGuDisable(GU_FOG);
    if (pos.room==6) galley_lamp();
    sceGuEnable(GU_FRAGMENT_2X);
    if (view.first_person || view.distance>.55f || (view.tight && view.distance>.36f))
        draw_actor(p,cam,0,(Agent){pos.x,pos.z,g->y,pos.yaw,0,false},p->actor);
    if (view.tight<.5f && squared(g->parker.x-pos.x,g->parker.z-pos.z)>.46f &&
        squared(g->parker.x-eye.x,g->parker.z-eye.z)>1.35f)
        draw_actor(p,cam,1,g->parker,p->partner);
    if (enemy) draw_actor(p,cam,2,g->ooze,p->enemy);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_FRAGMENT_2X);
    if (enemy) vignette(g);
    ui_game(g,p,sound_ok);
    sceGuFinish();
    sceGuSync(0,0);
}
