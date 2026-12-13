#pragma once
// Sky and the opaque room use different depth ranges. A sky never writes
// depth, so changing the far plane here cannot reduce precision on a stair.
static void sky_layer(const Pack *p,const Scene *s,Camera view,float fov,float near_z) {
    if (!(s->batch[0].max_level&WORLD_SKY)) return;
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDepthMask(GU_TRUE);
    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(fov,(float)W/H,near_z,5000);
    sceGumMatrixMode(GU_MODEL);
    ViewVolume sky=view_volume(view.eye,view.focus,view.up,fov,near_z,5000);
    draw_world(p,s,&sky,SKY_LAYER);
    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(fov,(float)W/H,near_z,58);
    sceGumMatrixMode(GU_MODEL);
    sceGuDepthMask(GU_FALSE);
    sceGuEnable(GU_DEPTH_TEST);
}

// Four depth bands approximate a flashlight without re-submitting
// the entire room. A 2D sprite at a known reversed-Z value affects only the
// closest already drawn geometry. Sky, actors, particles and UI are excluded.
enum { LENS=64 };
static uint32_t spot[LENS*LENS] __attribute__((aligned(64)));
static void build_lens(void) {
    for (int j=0;j<LENS;j++) for (int i=0;i<LENS;i++) {
        float r2=squared((2*i+1-LENS)/(float)LENS,(2*j+1-LENS)/(float)LENS);
        float edge=limit((.97f-r2)*1.32f,0,1);
        float t=edge*edge*(3-2*edge)*(1-.52f*r2);
        unsigned pixel=(unsigned)(255*t+.5f);
        unsigned k=((j/8)*(LENS/4)+i/4)*32+(j%8)*4+i%4;
        spot[k]=pixel*0x01010101u;
    }
    sceKernelDcacheWritebackRange(spot,sizeof spot);
}
typedef struct { short u,v; unsigned color; short x,y,z,pad; } LightSprite;
_Static_assert(sizeof(LightSprite)==16,"GU lit sprite stride");
static unsigned beam_tint(unsigned tint,float r,float g,float b) {
    return 0xff000000u|(unsigned)((tint&255)*r)|
           ((unsigned)((tint>>8&255)*g)<<8)|((unsigned)((tint>>16&255)*b)<<16);
}
static void flashlight(const Game *g,float near_z,float fov,const Environment *e) {
    if (!e->flash) return;
    // PSP approximation of the source cone and nearby point fill. The
    // outer radius uses the authored feather and the current projection.
    float near=e->spot_start,far=e->spot_end;
    float projection=(H*.5f)/tanf(fov*pi/360);
    float radius=limit(projection*(e->cone*.56f+e->spread*.44f),92,184);
    float gain=g->pos.room==4?1.16f:g->pos.room==2?.53f:.65f;
    float distances[]={near+.33f*(far-near),far,near,e->point_end};
    unsigned gains[]={beam_tint(e->spot,.73f*gain,.84f*gain,.79f*gain),
                      beam_tint(e->spot,.056f*gain,.103f*gain,.114f*gain),
                      beam_tint(e->spot,.126f*gain,.157f*gain,.139f*gain),
                      beam_tint(e->point,.027f,.04f,.035f)};
    int x=224+(int)(sinf(g->stride*(2*pi))*7);
    int y=112+(int)(sinf(g->stride*(4*pi))*4);
    LightSprite *v=sceGuGetMemory(8*sizeof(LightSprite));
    for (unsigned i=0;i<4;i++) {
        int size=(int)(i==3?radius*(1+.4f*e->point_start/e->point_end):radius-8*i);
        short z=(short)(.5f+65535*near_z*(58.f/distances[i]-1)/(58.f-near_z));
        v[2*i]=(LightSprite){0,0,gains[i],x-size,y-size,z,0};
        v[2*i+1]=(LightSprite){LENS,LENS,gains[i],x+size,y+size,z,0};
    }
    sceGuDisable(GU_FOG);
    // The room was already dithered. Applying the same ordered pattern
    // to every additive layer amplifies it four times on nearby walls.
    sceGuEnable(GU_ALPHA_TEST);
    sceGuAlphaFunc(GU_GREATER,1,255);
    sceGuTexMode(GU_PSM_8888,0,0,GU_TRUE);
    sceGuTexImage(0,LENS,LENS,LENS,spot);
    MEASURE(++sample.binds);
    sceGuTexWrap(GU_CLAMP,GU_CLAMP);
    sceGuTexFilter(GU_LINEAR,GU_LINEAR);
    sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD,GU_OTHER_COLOR,GU_FIX,0,0xffffff);
    sceGuDepthMask(GU_TRUE);
    sceGuDepthFunc(GU_LEQUAL);
    int flags=GU_TEXTURE_16BIT|GU_COLOR_8888|GU_VERTEX_16BIT|GU_TRANSFORM_2D;
    MEASURE(sample.effect_draws+=2; sample.effect_vertices+=8);
    sceGuDrawArray(GU_SPRITES,flags,2,NULL,v);
    sceGuBlendFunc(GU_ADD,GU_ONE_MINUS_OTHER_COLOR,GU_FIX,0,0xffffff);
    sceGuDrawArray(GU_SPRITES,flags,6,NULL,v+2);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGB);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuDepthMask(GU_FALSE);
    sceGuDisable(GU_BLEND);
    sceGuTexWrap(GU_REPEAT,GU_REPEAT);
    sceGuTexFilter(GU_LINEAR_MIPMAP_NEAREST,GU_LINEAR);
    sceGuEnable(GU_FOG);
}

static void translucent_start(void) {
    sceGuDisable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
    sceGuDepthMask(GU_TRUE);
}
static void translucent_end(void) {
    sceGuDepthMask(GU_FALSE);
    sceGuDisable(GU_BLEND);
    sceGuEnable(GU_TEXTURE_2D);
}

// Sample the original walk mesh, including slopes. Pull back the ring
// at steps, walls and room thresholds, with a soft, depth-tested perimeter.
static void contact_shadow(const Pack *p,const Scene *s,Agent a,float radius,float length) {
    static const Point2 ring[]={
        {1,0},{.866f,.5f},{.5f,.866f},{0,1},{-.5f,.866f},{-.866f,.5f},
        {-1,0},{-.866f,-.5f},{-.5f,-.866f},{0,-1},{.5f,-.866f},{.866f,-.5f}
    };
    float y;
    if (!floor_at(p,s,a.x,a.z,&y) || fabsf(y-a.y)>.35f) return;
    Lit *q=sceGuGetMemory(14*sizeof *q);
    q[0]=(Lit){0xb8070605,a.x-render_origin.x,y+.023f,a.z-render_origin.z};
    float co=cosf(a.yaw),si=sinf(a.yaw);
    Point2 cast=shadow_throw(environment(p,s)->shadow);
    for (int i=0;i<12;i++) {
        float rx=radius*ring[i].x,rz=length*ring[i].z;
        Point2 foot={co*rx-si*rz,si*rx+co*rz};
        Point2 end=shadow_project(foot,cast,radius);
        float x=a.x+end.x,z=a.z+end.z,h;
        if (!floor_at(p,s,x,z,&h) || fabsf(h-y)>.22f || blocked(p,s,x,z,h+.1f,h+.32f,.035f)) {
            x=a.x+foot.x*.75f; z=a.z+foot.z*.75f;
            if (!floor_at(p,s,x,z,&h) || fabsf(h-y)>.22f || blocked(p,s,x,z,h+.1f,h+.32f,.035f)) {
                x=a.x; z=a.z; h=y;
            }
        }
        q[i+1]=(Lit){0x00070605,x-render_origin.x,h+.024f,z-render_origin.z};
    }
    q[13]=q[1];
    MEASURE(++sample.effect_draws; sample.effect_vertices+=14);
    sceGumDrawArray(GU_TRIANGLE_FAN,GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D,14,NULL,q);
}

// A tiled 12 m volume drifts continuously at simulation time. Depth-test
// streaks after the actors so nearby railings and clothing occlude the rain.
static void rain(const Game *g,Vec eye) {
    enum { DROPS=256 };
    Lit *v=sceGuGetMemory(2*DROPS*sizeof *v);
    unsigned count=0;
    for (unsigned i=0;i<DROPS;i++) {
        unsigned h=i*2654435761u;
        unsigned t=(g->tick*(43+(h>>29)))&1023;
        float x=((h&1023)*12.f/1024)+((12.f/256)*(g->tick&255));
        float z=((h>>10&1023)*12.f/1024);
        float y=eye.y-2.5f+(((h>>20)-t)&1023)*(5.f/1024);
        x-=12*floorf((x-eye.x+6)/12);
        z-=12*floorf((z-eye.z+6)/12);
        if (squared(x-eye.x,z-eye.z)<.56f) continue;
        float length=.07f+.013f*(h>>29);
        x-=render_origin.x; z-=render_origin.z;
        v[count++]=(Lit){0x04bca99a,x,y,z};
        v[count++]=(Lit){0x34c9b5a3,x+.22f*length,y-length,z};
    }
    translucent_start();
    MEASURE(if (count) { ++sample.effect_draws; sample.effect_vertices+=count; });
    if (count) sceGumDrawArray(GU_LINES,GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D,count,NULL,v);
    translucent_end();
}
