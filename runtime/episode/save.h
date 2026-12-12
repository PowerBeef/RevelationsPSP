#pragma once
#include "game.h"
#include <stdio.h>
#include <string.h>

// Version 1 ends immediately after the position with its checksum.
typedef struct {
    uint32_t magic, version, generation;
    Progress pos;
    uint8_t ammo, reserve, unlocked, battle;
    uint32_t sum;
} Record;
_Static_assert(sizeof(Record)==40 && offsetof(Record,ammo)==32 && sizeof(float)==4,"checkpoint layout");

static uint32_t checksum(const Record *r, size_t length) {
    uint32_t h=2166136261u;
    const unsigned char *data=(const unsigned char*)r;
    for (size_t i=0; i<length; i++) h=(h^data[i])*16777619u;
    return h;
}
static bool read_record(const char *path, const Pack *p, Record *r) {
    FILE *f=fopen(path,"rb");
    if (!f) return false;
    size_t size=fread(r,1,sizeof *r,f);
    bool complete=fgetc(f)==EOF && !ferror(f);
    fclose(f);
    if (!complete || size<36 || r->magic!=0x31564552) return false;
    if (r->version==1 && size==36) {
        uint32_t old;
        memcpy(&old,&r->ammo,sizeof old);
        if (old!=checksum(r,offsetof(Record,ammo))) return false;
        r->ammo=10;
        r->reserve=15;
        r->unlocked=1; // The old deck had no padlock.
        r->battle=0;
        r->sum=old;
    } else if (size!=sizeof *r || r->version!=2 ||
               r->sum!=checksum(r,offsetof(Record,sum))) return false;
    float y;
    return r->ammo<=10 && r->reserve<=15 && r->unlocked<=1 && r->battle<=1 &&
           (r->unlocked || (!r->pos.room && !r->pos.done && r->ammo)) &&
           (!r->battle || (!r->pos.done && at_drain(&(Game){.pos=r->pos}))) &&
           legal(p,r->pos,&y);
}
static bool restore(Game *g,const Pack *p,const Record *r) {
    if (r->battle) return resume_fight(g,p,r->pos,r->ammo,r->reserve);
    if (!place(g,p,r->pos)) return false;
    g->unlocked=r->unlocked;
    g->ammo=r->ammo;
    g->reserve=r->reserve;
    return true;
}
static int newest(const char *const paths[2], const Pack *p, Record *best) {
    Record a,b;
    bool va=read_record(paths[0],p,&a), vb=read_record(paths[1],p,&b);
    if (vb && (!va || (int32_t)(b.generation-a.generation)>0)) { *best=b; return 1; }
    if (va) { *best=a; return 0; }
    return -1;
}
static bool commit(const char *const paths[2], const Pack *p, const Game *g) {
    float y;
    if (!legal(p,g->pos,&y) || g->ammo>10 || g->reserve>15) return false;
    Record last={0}, verify;
    int slot=newest(paths,p,&last)==0?1:0;
    Record r={0x31564552,2,last.generation+1,g->pos,g->ammo,g->reserve,g->unlocked,g->stage==PURSUE,0};
    r.sum=checksum(&r,offsetof(Record,sum));
    FILE *f=fopen(paths[slot],"wb");
    if (!f) return false;
    bool ok=fwrite(&r,1,sizeof r,f)==sizeof r && fflush(f)==0;
    if (fclose(f)!=0) ok=false;
    return ok && read_record(paths[slot],p,&verify) && !memcmp(&verify,&r,sizeof r);
}
