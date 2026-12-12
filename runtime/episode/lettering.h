#pragma once
// The English card font and the cockpit number strip share a 16-entry
// coverage palette. Submit every glyph in one batch after the solid shapes.
typedef struct { short u,v; unsigned color; short x,y,z,pad; } Character;
static Character lettering[1024] __attribute__((aligned(64)));
static unsigned letter_count;
static const Typeface *typeface;
_Static_assert(sizeof(Character)==16,"2D glyph stride");

static void character(int x,int y,unsigned u,unsigned v,unsigned w,unsigned h,unsigned color) {
    if (letter_count+2>sizeof lettering/sizeof *lettering) { ++ui_overflow; return; }
    lettering[letter_count++]=(Character){u,v,color,x,y,0,0};
    lettering[letter_count++]=(Character){u+w,v+h,color,x+(int)w,y+(int)h,0,0};
}
static int text_width(const char *s) {
    int width=0;
    for (;*s;++s)
        if (*s>=32 && *s<=126) width+=typeface->glyphs[*s-32].advance&127;
    return width;
}
static void caption(int x,int y,const char *s,unsigned color) {
    for (;*s;++s) {
        if (*s<32 || *s>126) continue;
        Glyph ch=typeface->glyphs[*s-32];
        if (*s!=' ') character(x-(ch.advance>>7),y-5,ch.x,ch.y,ch.w,24,color);
        x+=ch.advance&127;
    }
}
static void numbers(int right,int y,unsigned value,unsigned color) {
    do {
        right-=12;
        character(right,y,(value%10)*12,96,12,14,color);
        value/=10;
    } while (value);
}
static void draw_interface(void) {
    flush_ui();
    if (!letter_count) return;
    sceKernelDcacheWritebackRange(lettering,letter_count*sizeof(Character));
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuClutMode(GU_PSM_8888,0,15,0);
    sceGuClutLoad(2,typeface->colors);
    sceGuTexMode(GU_PSM_T4,0,0,GU_TRUE);
    sceGuTexImage(0,256,128,256,typeface->sheet);
    MEASURE(++sample.binds);
    sceGuTexFilter(GU_NEAREST,GU_NEAREST);
    sceGuTexWrap(GU_CLAMP,GU_CLAMP);
    sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGBA);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD,GU_SRC_ALPHA,GU_ONE_MINUS_SRC_ALPHA,0,0);
    sceGuDrawArray(GU_SPRITES,GU_TEXTURE_16BIT|GU_COLOR_8888|GU_VERTEX_16BIT|GU_TRANSFORM_2D,
                   letter_count,NULL,lettering);
    sceGuDisable(GU_BLEND);
    sceGuTexWrap(GU_REPEAT,GU_REPEAT);
    sceGuTexFilter(GU_LINEAR_MIPMAP_NEAREST,GU_LINEAR);
    sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGB);
}
