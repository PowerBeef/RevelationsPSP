#pragma once
// Gallery diagnostic only. Assign one exact 565 value to each world index
// buffer, in catalog order, independent of which cells the camera rejects.
// The real vertices, indices, clipping, depth tests and batching are retained.
#if !defined(GALLERY) || !defined(CAPTURE)
#error World coverage requires a gallery build
#endif
enum { SURFACE_LIMIT=256 };
static unsigned geometry_ids[SURFACE_LIMIT],geometry_count;
static uint16_t labels[SURFACE_LIMIT][64] __attribute__((aligned(64)));
static bool coverage_error;
enum { INDEXED_LIMIT=24 };
static unsigned clut_ids[INDEXED_LIMIT],clut_count;
static uint32_t cluts[INDEXED_LIMIT][256] __attribute__((aligned(64)));

static void coverage_init(const Pack *p) {
    if (geometry_count) return;
    for (int room=0;room<7;room++) {
        const Scene *s=area(p,room);
        for (unsigned k=0;k<s->count;k++) {
            const Batch *b=s->batch+k;
            if (k && b->indices==b[-1].indices) continue;
            if (geometry_count==SURFACE_LIMIT) {
                coverage_error=true;
                return;
            }
            // Odd multiplier gives a distinct nonzero color for each label.
            unsigned t=geometry_count++;
            geometry_ids[t]=b->indices;
            for (unsigned j=0;j<64;j++) labels[t][j]=(uint16_t)((t+1)*40503);
        }
    }
    sceKernelDcacheWritebackRange(labels,sizeof labels);
}
static void coverage_bind(const Pack *p,const Batch *b,unsigned *last) {
    unsigned key=b->indices;
    if (*last==key) return;
    *last=key;
    unsigned n=0;
    while (n<geometry_count && geometry_ids[n]!=key) ++n;
    if (n==geometry_count) {
        coverage_error=true;
        return;
    }
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_DITHER);
    if (b->max_level&WORLD_INDEXED) {
        const uint8_t *tex=resource(p,b->tex);
        unsigned i=0;
        while (i<clut_count && clut_ids[i]!=key) ++i;
        if (i==INDEXED_LIMIT) {
            coverage_error=true;
            return;
        }
        if (i==clut_count) {
            clut_ids[clut_count++]=key;
            unsigned v=labels[n][0];
            unsigned r=v&31,g=(v>>5)&63,blue=v>>11;
            unsigned rgb=(r*255+15)/31|((g*255+31)/63)<<8|((blue*255+15)/31)<<16;
            for (unsigned j=0;j<256;j++) cluts[i][j]=rgb|((unsigned)tex[4*j+3]<<24);
            sceKernelDcacheWritebackRange(cluts[i],1024);
        }
        sceGuTexFilter(GU_LINEAR_MIPMAP_NEAREST,GU_LINEAR);
        bind_indexed(b,tex,cluts[i],GU_TFX_REPLACE);
        return;
    }
    sceGuTexMode(GU_PSM_5650,0,0,GU_TRUE);
    sceGuTexImage(0,8,8,8,labels[n]);
    sceGuTexFunc(GU_TFX_REPLACE,GU_TCC_RGB);
    sceGuTexFilter(GU_NEAREST,GU_NEAREST);
}

static void coverage_end(float visible_end,float near_z) {
    // An opaque fog endpoint has the same appearance as the clear color.
    // Only compare geometry in front of it, including the overlap metre.
    if (visible_end<58) {
        short z=(short)(.5f+65535.f*near_z*(58.f/visible_end-1.f)/(58.f-near_z));
        Point *q=sceGuGetMemory(2*sizeof *q);
        q[0]=(Point){0xff000000,0,0,z,0};
        q[1]=(Point){0xff000000,W,H,z,0};
        sceGuDisable(GU_FOG);
        sceGuDisable(GU_TEXTURE_2D);
        sceGuDepthMask(GU_TRUE);
        sceGuDrawArray(GU_SPRITES,GU_COLOR_8888|GU_VERTEX_16BIT|GU_TRANSFORM_2D,2,NULL,q);
        sceGuDepthMask(GU_FALSE);
    }
}
