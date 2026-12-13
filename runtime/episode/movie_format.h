#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "crc.h"

// Little-endian RVM1. The audio timeline includes any leading black or
// trailing hold. Subtitles are half-open intervals on that same clock.
enum { FILM_WIDTH=400, FILM_HEIGHT=240, FILM_FPS=30, FILM_RATE=44100,
       FILM_SAMPLES=FILM_RATE/FILM_FPS, FILM_LIMIT=18000, FILM_JPEG=65536,
       FILM_CAPTIONS=64, FILM_RING=10, FILM_BLOCK=1024 };
typedef struct {
    char magic[4],clip[8];
    uint32_t width,height,fps,rate,frames,samples,ticks,captions,lead,bytes,largest,text_crc,crc;
} FilmHeader;
typedef struct { uint32_t begin,end; char text[120]; } FilmCaption;
typedef struct { uint32_t index,jpeg,valid,crc; } FilmPacket;
typedef struct {
    // Keep the decoder input cache-line aligned without any disk padding.
    uint8_t alignment[56];
    FilmPacket packet;
    int16_t pcm[FILM_SAMPLES*2];
    uint8_t jpeg[FILM_JPEG];
} FilmSlot;

_Static_assert(sizeof(FilmHeader)==64 && sizeof(FilmCaption)==128 && sizeof(FilmPacket)==16,
               "RVM1 layout");
_Static_assert(offsetof(FilmSlot,jpeg)%64==0 && sizeof(FilmSlot)%64==0,"JPEG alignment");

static inline uint32_t film_crc(const void *data,size_t bytes) {
    return ~page_crc(~0u,data,bytes);
}
static inline bool film_header(const FilmHeader *h,const char *expected,uint32_t length) {
    if (memcmp(h->magic,"RVM1",4) || memcmp(h->clip,expected,8) ||
        h->crc!=film_crc(h,offsetof(FilmHeader,crc)) ||
        h->width!=FILM_WIDTH || h->height!=FILM_HEIGHT || h->fps!=FILM_FPS ||
        h->rate!=FILM_RATE || !h->frames || h->frames>FILM_LIMIT || h->lead>FILM_FPS ||
        !h->samples || h->samples>FILM_LIMIT*FILM_SAMPLES ||
        h->ticks>FILM_LIMIT || h->captions>FILM_CAPTIONS ||
        h->bytes!=length || length>=(1u<<30) || !h->largest || h->largest>FILM_JPEG)
        return false;
    unsigned audio=(h->samples+FILM_SAMPLES-1)/FILM_SAMPLES,video=h->lead+h->frames;
    unsigned base=sizeof *h+h->captions*sizeof(FilmCaption)+h->ticks*(sizeof(FilmPacket)+FILM_SAMPLES*4);
    return h->ticks==(audio>video?audio:video) && length>=base+h->largest &&
           length<=base+h->frames*h->largest;
}

static inline bool film_captions(const FilmHeader *h,const FilmCaption *c) {
    if (h->captions>FILM_CAPTIONS || film_crc(c,h->captions*sizeof *c)!=h->text_crc) return false;
    unsigned last=h->lead;
    for (unsigned i=0;i<h->captions;i++) {
        if (c[i].begin<last || c[i].begin>=c[i].end || c[i].end>h->frames+h->lead) return false;
        unsigned lines=1,k=0;
        for (;k<sizeof c[i].text && c[i].text[k];k++) {
            unsigned ch=(uint8_t)c[i].text[k];
            if (ch=='\n') {
                if (!k || c[i].text[k-1]=='\n' || ++lines>3) return false;
            } else if (ch<32 || ch>126) return false;
        }
        if (!k || k==sizeof c[i].text || c[i].text[k-1]=='\n') return false;
        last=c[i].end;
    }
    return true;
}

static inline bool film_packet(const FilmHeader *h,const FilmPacket *p,unsigned i) {
    if (p->index!=i || i>=h->ticks || p->jpeg>h->largest || p->jpeg>FILM_JPEG ||
        !!p->jpeg!=(i>=h->lead && i<h->lead+h->frames)) return false;
    unsigned cursor=i*FILM_SAMPLES;
    unsigned left=h->samples>cursor?h->samples-cursor:0;
    return p->valid==(left>FILM_SAMPLES?FILM_SAMPLES:left);
}

// Restrict the decoder to the baseline, single-scan 4:2:0 JPEG profile
// emitted by the converter. Verify the real dimensions before decoding.
static inline bool film_jpeg(const uint8_t *p,unsigned n) {
    if (n<4 || n>FILM_JPEG || p[0]!=255 || p[1]!=216 || p[n-2]!=255 || p[n-1]!=217)
        return false;
    bool size=false,quant=false,huffman=false;
    for (unsigned i=2;i+4<=n-2;) {
        if (p[i++]!=255) return false;
        unsigned marker=p[i++],bytes=256*p[i]+p[i+1];
        if (bytes<2 || bytes>n-2-i) return false;
        if (marker==0xc0) {
            if (size || bytes!=17 || p[i+2]!=8 || 256*p[i+3]+p[i+4]!=FILM_HEIGHT ||
                256*p[i+5]+p[i+6]!=FILM_WIDTH || p[i+7]!=3 || p[i+9]!=0x22 ||
                p[i+12]!=0x11 || p[i+15]!=0x11) return false;
            size=true;
        } else if (marker==0xda) {
            return size && quant && huffman && bytes==12 && p[i+2]==3 && i+bytes<n-2;
        } else if (marker==0xdb) quant=true;
        else if (marker==0xc4) huffman=true;
        else if (marker!=0xfe && marker!=0xe0) return false;
        i+=bytes;
    }
    return false;
}

static inline bool film_payload(const FilmSlot *s) {
    unsigned n=s->packet.jpeg;
    if (n>FILM_JPEG || s->packet.valid>FILM_SAMPLES || (n && !film_jpeg(s->jpeg,n)))
        return false;
    uint32_t crc=page_crc(~0u,(const uint8_t *)s->pcm,sizeof s->pcm);
    if (~page_crc(crc,s->jpeg,n)!=s->packet.crc) return false;
    for (unsigned i=s->packet.valid*2;i<FILM_SAMPLES*2;i++) if (s->pcm[i]) return false;
    return true;
}

// The caller publishes only complete, checked packets. Never consume a
// partial audio block on starvation. A late picture can be skipped without
// advancing the audio clock by an extra tick.
static inline unsigned film_pcm(const FilmSlot *ring,unsigned published,unsigned ticks,
                                unsigned cursor,int16_t *out) {
    unsigned total=ticks*FILM_SAMPLES;
    if (cursor>=total) return 0;
    unsigned n=total-cursor;
    if (n>FILM_BLOCK) n=FILM_BLOCK;
    if (cursor+n>published*FILM_SAMPLES) return 0;
    unsigned block=cursor/FILM_SAMPLES,offset=cursor%FILM_SAMPLES;
    unsigned first=FILM_SAMPLES-offset;
    if (first>n) first=n;
    memcpy(out,ring[block%FILM_RING].pcm+offset*2,first*4);
    if (first<n) memcpy(out+first*2,ring[(block+1)%FILM_RING].pcm,(n-first)*4);
    if (n<FILM_BLOCK) memset(out+n*2,0,(FILM_BLOCK-n)*4);
    return n;
}
