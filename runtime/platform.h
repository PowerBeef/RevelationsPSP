#pragma once
enum { W=480, H=272, STRIDE=512, BUFFER=STRIDE*H*2 };
_Static_assert(3*BUFFER <= 2*1024*1024, "frame buffers exceed eDRAM");
static unsigned list[32768] __attribute__((aligned(16)));
static volatile int quit;

static int request_exit(int a, int b, void *arg) {
    (void)a; (void)b; (void)arg;
    quit = 1;
    return 0;
}

static int callbacks(SceSize n, void *p) {
    (void)n; (void)p;
    sceKernelRegisterExitCallback(sceKernelCreateCallback("Exit", request_exit, NULL));
    sceKernelSleepThreadCB();
    return 0;
}

static void graphics(void) {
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

#ifdef CAPTURE
static void capture(const char *name) {
    void *address;
    int width, format;
    sceDisplayGetFrameBuf(&address, &width, &format, PSP_DISPLAY_SETBUF_IMMEDIATE);
    FILE *out = fopen(name, "wb");
    if (out) {
        fwrite(address, 2, width*H, out);
        fclose(out);
    }
}
#endif
