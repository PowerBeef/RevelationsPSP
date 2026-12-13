#pragma once
enum { W=480, H=272, STRIDE=512, BUFFER=STRIDE*H*2 };
_Static_assert(3*BUFFER <= 2*1024*1024, "frame buffers exceed eDRAM");
enum { LIST_WORDS=32768, LIST_BYTES=LIST_WORDS*4 };
#ifdef PROFILE
enum { LIST_SENTINEL=0xd7531a87u };
static unsigned list[LIST_WORDS+16] __attribute__((aligned(64)));
#else
static unsigned list[LIST_WORDS] __attribute__((aligned(64)));
#endif
static volatile int quit;

static int request_exit(int a, int b, void *arg) {
    (void)a; (void)b; (void)arg;
    quit = 1;
    return 0;
}

static int callbacks(SceSize n, void *p) {
    (void)n; (void)p;
    sceKernelRegisterExitCallback(sceKernelCreateCallback("Exit", request_exit, NULL));
#ifdef EPISODE_POWER
    int power=sceKernelCreateCallback("Resume clock",power_event,NULL);
    if (power>=0) scePowerRegisterCallback(-1,power);
#endif
    for (;;) sceKernelSleepThreadCB();
    return 0;
}

static void graphics(void) {
#ifdef PROFILE
    for (unsigned i=0;i<16;i++) list[LIST_WORDS+i]=LIST_SENTINEL;
    sceKernelDcacheWritebackInvalidateRange(list+LIST_WORDS,64);
#endif
    sceGuInit();
    sceGuStart(GU_DIRECT, list);
    sceGuDrawBuffer(GU_PSM_5650, (void*)0, STRIDE);
    sceGuDispBuffer(W,H,(void*)BUFFER,STRIDE);
    sceGuDepthBuffer((void*)(2*BUFFER),STRIDE);
    sceGuOffset(2048-W/2,2048-H/2);
    sceGuViewport(2048,2048,W,H);
    sceGuScissor(0,0,W,H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDepthRange(65535,0);
    sceGuDepthFunc(GU_GEQUAL);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuShadeModel(GU_SMOOTH);
    sceGuTexMode(GU_PSM_5650,2,0,GU_TRUE);
    sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR_MIPMAP_NEAREST,GU_LINEAR);
    sceGuTexLevelMode(GU_TEXTURE_AUTO,0);
    sceGuTexWrap(GU_REPEAT,GU_REPEAT);
    sceGuTexScale(1,1);
    sceGuFinish();
    sceGuSync(0,0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
}

#if (defined(CAPTURE) && !defined(BENCH)) || defined(STORY_TEST)
static void capture(const char *name) {
    void *address=NULL;
    int width, format;
    if (sceDisplayGetFrameBuf(&address,&width,&format,PSP_DISPLAY_SETBUF_IMMEDIATE)<0 ||
        !address || width!=STRIDE || format!=PSP_DISPLAY_PIXEL_FORMAT_565) return;
#if defined(GALLERY) || defined(STORY_TEST)
    // A GPU-backed framebuffer may not have a CPU mirror. Ask the GE to
    // transfer the visible rectangle and fence it before the diagnostic read.
    static unsigned char copy[BUFFER] __attribute__((aligned(64)));
    sceKernelDcacheWritebackInvalidateRange(copy,BUFFER);
    sceGuStart(GU_DIRECT,list);
    sceGuCopyImage(GU_PSM_5650,0,0,W,H,STRIDE,address,0,0,STRIDE,copy);
    sceGuTexSync();
    sceGuFinish();
    sceGuSync(0,0);
    sceKernelDcacheInvalidateRange(copy,BUFFER);
    address=copy;
#endif
    FILE *out = fopen(name, "wb");
    if (out) {
        fwrite(address, 2, width*H, out);
        fclose(out);
    }
}
#endif
