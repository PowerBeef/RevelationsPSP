#pragma once
// EP16. Source units are converted once. Each room has at most twelve
// analytical lights, so this pass evaluates them once per actor, not vertex.
typedef struct { unsigned tick; Vec color; } ColorKey;
typedef struct {
    Vec center;
    float start,end;
    Vec axis;
    float inner,outer;
    Vec rgb;
    unsigned type,keys,count;
} Lamp;
// Only the submitted geometry is room-relative. Lighting, obstacles,
// saved positions and navigation all stay in stage space.
typedef struct { unsigned count,environment; Point2 origin; Lamp lamps[]; } LightBank;
typedef struct {
    float start,end,density;
    unsigned fog;
    Vec tint;
    unsigned black;
} Grade;
typedef struct {
    Grade base,inside;
    Vec lo,hi,shadow,key;
    float spot_start,spot_end,point_start,point_end,cone,spread;
    unsigned spot,point,flash,volume,key_color,bloom;
} Environment;
_Static_assert(sizeof(Grade)==32 && sizeof(Environment)==160,"EP16 zone layout");
typedef struct { Vec dir; unsigned r,g,b; } ActorLight;
_Static_assert(sizeof(Lamp)==64 && sizeof(ColorKey)==16 && sizeof(LightBank)==16,"EP16 light layout");

static inline const LightBank *light_bank(const Pack *p,const Scene *s) {
    return (const LightBank *)(bytes(p)+s->lighting);
}
static inline const Environment *environment(const Pack *p,const Scene *s) {
    return (const Environment *)(bytes(p)+light_bank(p,s)->environment);
}
static inline bool grade_valid(const Grade *g) {
    return !(g->black&0xfff0f0f0u) && !(g->fog&0xff000000u) &&
           g->start>=0 && g->end>g->start && g->end<=58.f && g->density>=0 &&
           g->density<=1 && g->tint.x>0 && g->tint.x<=1.2f && g->tint.y>0 &&
           g->tint.y<=1.2f && g->tint.z>0 && g->tint.z<=1.2f;
}
static inline float light_length2(Vec v) { return squared(v.x,v.z)+v.y*v.y; }
static inline bool light_bank_valid(const Pack *p,const Scene *s) {
    if (s->lighting<sizeof(Pack) || (s->lighting&15) || s->lighting>p->resident-sizeof(LightBank))
        return false;
    const LightBank *bank=light_bank(p,s);
    if (!(fabsf(bank->origin.x)<=24 && bank->origin.z>=96 && bank->origin.z<=192)) return false;
    if (bank->environment<sizeof(Pack) || (bank->environment&15) ||
        bank->environment>p->resident-sizeof(Environment)) return false;
    const Environment *e=environment(p,s);
    if (!grade_valid(&e->base) || !grade_valid(&e->inside) || e->volume>1 || e->flash>1 ||
        !(.3f<=e->spot_start && e->spot_start<e->spot_end && e->spot_end<=50 &&
          .3f<=e->point_start && e->point_start<e->point_end && e->point_end<=50 &&
          0<e->cone && e->cone<=e->spread && e->spread<4) ||
        !(light_length2(e->shadow)>.90f && light_length2(e->shadow)<1.1f &&
          e->shadow.y>0 && light_length2(e->key)>.90f && light_length2(e->key)<1.1f) ||
        (e->volume && !(e->lo.x<e->hi.x && e->lo.y<e->hi.y && e->lo.z<e->hi.z))) return false;
    if (!bank->count || bank->count>12 ||
        bank->count>(p->resident-s->lighting-sizeof(*bank))/sizeof(Lamp)) return false;
    for (unsigned i=0;i<bank->count;i++) {
        const Lamp *a=bank->lamps+i;
        if (!a->type || a->type>3 ||
            (a->type==1 && !(a->start>=0 && a->end>a->start && a->end<200.f)))
            return false;
        if (!a->count) continue;
        if (a->count<2 || a->count>16 || a->keys<sizeof(Pack) || (a->keys&15) ||
            a->keys>p->resident-a->count*sizeof(ColorKey)) return false;
        const ColorKey *keys=(const ColorKey *)(bytes(p)+a->keys);
        if (keys[0].tick) return false;
        for (unsigned j=1;j<a->count;j++) if (keys[j].tick<=keys[j-1].tick) return false;
    }
    return true;
}
static inline unsigned mix_rgb(unsigned a,unsigned b,float f) {
    unsigned v=0;
    for (unsigned s=0;s<=16;s+=8) {
        float low=(a>>s)&255,high=(b>>s)&255;
        v|=(unsigned)(low+f*(high-low)+.5f)<<s;
    }
    return v;
}
static inline Grade grade_at(const Environment *e,Vec pos) {
    if (!e->volume) return e->base;
    float d=fminf(fminf(pos.x-e->lo.x,e->hi.x-pos.x),fminf(pos.z-e->lo.z,e->hi.z-pos.z));
    d=fminf(d,fminf(pos.y-e->lo.y,e->hi.y-pos.y));
    if (d<=-.75f) return e->base;
    if (d>=.75f) return e->inside;
    float f=d/1.5f+.5f;
    f=f*f*(3-2*f);
    Grade a=e->base,b=e->inside;
    return (Grade){a.start+f*(b.start-a.start),a.end+f*(b.end-a.end),
        a.density+f*(b.density-a.density),mix_rgb(a.fog,b.fog,f),
        {a.tint.x+f*(b.tint.x-a.tint.x),a.tint.y+f*(b.tint.y-a.tint.y),
         a.tint.z+f*(b.tint.z-a.tint.z)},mix_rgb(a.black,b.black,f)};
}
static inline float fog_end(Grade g) {
    return g.density>.001f?g.start+(g.end-g.start)/g.density:5000.f;
}
// Cast the back half of the contact ellipse away from the room's key.
// A bounded throw avoids projecting a low light through a stair riser.
static inline Point2 shadow_throw(Vec light) {
    float a=fminf(.62f,.44f/fmaxf(.25f,light.y));
    return (Point2){-light.x*a,-light.z*a};
}
static inline Point2 shadow_project(Point2 offset,Point2 cast,float size) {
    float depth=limit((cast.x*offset.x+cast.z*offset.z)/(size*.44f),0,1);
    return (Point2){offset.x+depth*cast.x,offset.z+depth*cast.z};
}
static inline Vec source_color(const Pack *p,const Lamp *a,unsigned tick) {
    if (!a->count) return a->rgb;
    const ColorKey *keys=(const ColorKey *)(bytes(p)+a->keys);
    unsigned frame=tick%keys[a->count-1].tick;
    unsigned i=1;
    while (keys[i].tick<frame) ++i;
    const ColorKey *l=&keys[i-1],*r=&keys[i];
    float t=(float)(frame-l->tick)/(r->tick-l->tick);
    return (Vec){l->color.x+(r->color.x-l->color.x)*t,
                 l->color.y+(r->color.y-l->color.y)*t,
                 l->color.z+(r->color.z-l->color.z)*t};
}

static inline Vec unit_light(Vec d) {
    float len=d.x*d.x+d.y*d.y+d.z*d.z;
    if (len<.0001f) return (Vec){0,1,0};
    float a=1.f/sqrtf(len);
    return (Vec){a*d.x,a*d.y,a*d.z};
}
static inline ActorLight sample_light(const Pack *p,const Scene *s,unsigned tick,Agent actor,
                                      bool enemy,Vec key) {
    const LightBank *bank=light_bank(p,s);
    const Environment *e=environment(p,s);
    Grade grade=grade_at(e,(Vec){actor.x,actor.y,actor.z});
    Vec tint=enemy?(Vec){.74f,.69f,.70f}:(Vec){.76f,.85f,.91f};
    if (!enemy) {
        // The original group 4 infinite light supplies a stable direction
        // as the actor turns. Keep some camera fill in unlit corners.
        key.x+=e->key.x*.44f;
        key.y+=e->key.y*.44f;
        key.z+=e->key.z*.44f;
        tint.x+=(e->key_color&255)*.0002f;
        tint.y+=(e->key_color>>8&255)*.0002f;
        tint.z+=(e->key_color>>16&255)*.0002f;
    }
    for (unsigned i=0;i<bank->count;i++) {
        const Lamp *a=bank->lamps+i;
        Vec rgb=source_color(p,a,tick);
        Vec dir=a->axis;
        float gain=.20f;
        if (a->type==1) {
            Vec to={a->center.x-actor.x,a->center.y-actor.y-1.14f,a->center.z-actor.z};
            float d2=to.x*to.x+to.y*to.y+to.z*to.z;
            if (d2>=a->end*a->end) continue;
            float d=sqrtf(d2);
            dir=unit_light(to);
            float f=limit((a->end-d)/(a->end-a->start),0,1);
            if (a->inner>a->outer && d>.001f) {
                float dot=-dir.x*a->axis.x-dir.y*a->axis.y-dir.z*a->axis.z;
                f*=limit((dot-a->outer)/(a->inner-a->outer),0,1);
            }
            gain=f*f*(3-2*f)*.32f;
        } else if (!enemy) continue;
        else if (a->type==3) gain=.12f;
        key.x+=dir.x*gain; key.y+=dir.y*gain; key.z+=dir.z*gain;
        tint.x+=gain*rgb.x; tint.y+=gain*rgb.y; tint.z+=gain*rgb.z;
    }
    tint.x*=grade.tint.x*(enemy?1.37f:1.12f);
    tint.y*=grade.tint.y*(enemy?.93f:1.06f);
    tint.z*=grade.tint.z*(enemy?.92f:.98f);
    return (ActorLight){unit_light(key),(unsigned)(256*limit(tint.x,.50f,1.28f)),
        (unsigned)(256*limit(tint.y,.50f,1.28f)),(unsigned)(256*limit(tint.z,.50f,1.28f))};
}
static inline unsigned light_channel(unsigned src,unsigned tint) {
    unsigned k=src*tint>>8;
    return k>255?255:k;
}
static inline unsigned light_color(unsigned rgba,ActorLight tint) {
    return 0xff000000u|light_channel(rgba&255,tint.r)|(light_channel(rgba>>8&255,tint.g)<<8)|
        (light_channel(rgba>>16&255,tint.b)<<16);
}
