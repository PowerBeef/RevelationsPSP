// Exercise the exact stream parser, packet boundaries and mixer used on PSP.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../runtime/episode/movie_format.h"

static FilmSlot ring[FILM_RING];
static int16_t block[2*FILM_BLOCK];

static void negative_controls(void) {
    FilmHeader h={.width=400,.height=240,.fps=30,.rate=44100,
                  .frames=1,.samples=3,.ticks=1,.lead=0,.largest=61,
                  .bytes=64+16+4*1470+61};
    memcpy(h.magic,"RVM1",4);
    memcpy(h.clip,"12345678",8);
    h.crc=film_crc(&h,60);
    assert(film_header(&h,"12345678",h.bytes));
    assert(!film_header(&h,"12345679",h.bytes));
    assert(!film_header(&h,"12345678",h.bytes-1));
    h.width++;
    assert(!film_header(&h,"12345678",h.bytes));
    h.crc=film_crc(&h,60);
    assert(!film_header(&h,"12345678",h.bytes));
    h.width=400;
    h.samples=0xffffffffu;
    h.crc=film_crc(&h,60);
    assert(!film_header(&h,"12345678",h.bytes));
    h.samples=3;
    FilmPacket p={0,61,3,0};
    assert(film_packet(&h,&p,0));
    assert(!film_packet(&h,&p,1));
    p.valid=4;
    assert(!film_packet(&h,&p,0));
    p.valid=3;
    p.jpeg=FILM_JPEG+1;
    assert(!film_packet(&h,&p,0));
    FilmCaption c={0,1,"Two\nlines"};
    h.captions=1;
    h.text_crc=film_crc(&c,sizeof c);
    assert(film_captions(&h,&c));
    c.end=2;
    h.text_crc=film_crc(&c,sizeof c);
    assert(!film_captions(&h,&c));
    c.end=1;
    memset(c.text,'x',sizeof c.text);
    h.text_crc=film_crc(&c,sizeof c);
    assert(!film_captions(&h,&c));
    // An underrun must not move the cursor. The next call straddles the
    // wrap between the last and first slots, followed by a padded tail.
    for (unsigned i=0;i<2*FILM_SAMPLES;i++) {
        ring[FILM_RING-1].pcm[i]=i;
        ring[0].pcm[i]=-(int)i;
    }
    unsigned cursor=FILM_RING*FILM_SAMPLES-1;
    assert(!film_pcm(ring,FILM_RING,FILM_RING+1,cursor,block));
    assert(film_pcm(ring,FILM_RING+1,FILM_RING+1,cursor,block)==FILM_BLOCK);
    assert(block[0]==2938 && block[1]==2939 && block[2]==0 && block[3]==-1);
    cursor+=FILM_BLOCK;
    assert(film_pcm(ring,FILM_RING+1,FILM_RING+1,cursor,block)==447);
    assert(block[0]==-2046 && block[893]==-2939 && !block[894] && !block[2047]);
}

static int verify(const char *path,const char *id) {
    FILE *f=fopen(path,"rb");
    if (!f || fseek(f,0,SEEK_END)) return 1;
    long length=ftell(f);
    if (length<64 || length>=(1<<30) || fseek(f,0,SEEK_SET)) return 1;
    FilmHeader h;
    FilmCaption captions[FILM_CAPTIONS];
    if (strlen(id)!=8 || fread(&h,sizeof h,1,f)!=1 || !film_header(&h,id,(unsigned)length) ||
        fread(captions,sizeof *captions,h.captions,f)!=h.captions || !film_captions(&h,captions)) return 1;
    unsigned cursor=0,peak=0,frames=0;
    uint32_t ref=~0u,heard=~0u;
    for (unsigned i=0;i<h.ticks;i++) {
        FilmSlot *s=&ring[i%FILM_RING];
        if (fread(&s->packet,sizeof(FilmPacket),1,f)!=1 || !film_packet(&h,&s->packet,i) ||
            fread(s->pcm,1,sizeof s->pcm,f)!=sizeof s->pcm ||
            fread(s->jpeg,1,s->packet.jpeg,f)!=s->packet.jpeg || !film_payload(s)) return 1;
        if (s->packet.jpeg>peak) peak=s->packet.jpeg;
        if (s->packet.jpeg) frames++;
        ref=page_crc(ref,(const uint8_t *)s->pcm,sizeof s->pcm);
        unsigned n;
        while ((n=film_pcm(ring,i+1,h.ticks,cursor,block))!=0) {
            heard=page_crc(heard,(const uint8_t *)block,n*4);
            cursor+=n;
        }
    }
    if (ftell(f)!=length || fclose(f) || peak!=h.largest || frames!=h.frames ||
        cursor!=h.ticks*FILM_SAMPLES || heard!=ref) return 1;
    printf("%s %u images, %u samples, %u captions, padded stereo CRC %08x\n",
           id,frames,h.samples,h.captions,~ref);
    return 0;
}

int main(int argc,char **argv) {
    prepare_crc();
    negative_controls();
    if (argc==1) {
        puts("Movie header, bounds, subtitles, starvation, wrap and tail passed");
        return 0;
    }
    if (argc%2==0) return 2;
    for (int i=1;i<argc;i+=2) if (verify(argv[i],argv[i+1])) {
        fprintf(stderr,"Invalid movie %s\n",argv[i]);
        return 1;
    }
    return 0;
}
