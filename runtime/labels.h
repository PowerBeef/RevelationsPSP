#pragma once

// A single batch of solid rectangles, including a compact 3x5 diagnostic alphabet.
typedef struct { unsigned color; short x, y, z, pad; } Point;
static Point ui[12288] __attribute__((aligned(16)));
static unsigned used,ui_overflow;

static void rect(int x, int y, int w, int h, unsigned color) {
    if (used+2 > sizeof(ui)/sizeof(*ui)) { ++ui_overflow; return; }
    ui[used++] = (Point){color, x, y, 0, 0};
    ui[used++] = (Point){color, x+w, y+h, 0, 0};
}

static inline void label(int x, int y, const char *s, unsigned color) {
    static const unsigned short glyph[] = {
        0x2bea,0x6bae,0x3923,0x6b6e,0x79a7,0x79a4,0x396b,0x5bed,0x7497,
        0x124a,0x5bad,0x4927,0x5fed,0x5ffd,0x2b6a,0x6ba4,0x2b7b,0x6bad,
        0x79cf,0x7492,0x5b6f,0x5b6a,0x5bfd,0x5aad,0x5a92,0x72a7
    };
    for (; *s; ++s, x+=8) {
        if (*s < 'A' || *s > 'Z') continue;
        int bits = glyph[*s-'A'];
        for (int i=0; i<15; i++)
            if (bits & (1 << (14-i))) rect(x+2*(i%3), y+2*(i/3), 2, 2, color);
    }
}

static void flush_ui(void) {
    if (!used) return;
    sceKernelDcacheWritebackRange(ui, used*sizeof(Point));
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuDrawArray(GU_SPRITES, GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_2D,
                   used, NULL, ui);
    sceGuDisable(GU_BLEND);
}
