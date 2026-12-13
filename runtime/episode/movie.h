#pragma once
#include <pspjpeg.h>
#include <psputility_avmodules.h>
#include "movie_format.h"

// A local, optional film runs outside the gameplay clock. Keep the room
// intact throughout so an unavailable film never blocks progression.
typedef struct { const char *name,*id; } Movie;
static const Movie intro_movie={"INTRO.RVM","11_010_0"};
static const Movie galley_movie={"GALLEY.RVM","11_088_0"};
static const Movie ending_movie={"ENDING.RVM","11_090_0"};
enum { FILM_FINISHED, FILM_SKIPPED, FILM_MISSING, FILM_REJECTED, FILM_INTERRUPTED };
typedef struct {
    FilmSlot ring[FILM_RING];
    uint32_t pixels[512*256];
    int16_t output[2][FILM_BLOCK*2];
    FilmHeader head;
    FilmCaption lines[FILM_CAPTIONS];
    SceUID file,channel;
    unsigned bytes,peak;
    volatile unsigned published,submitted,played,starved;
    volatile bool stop,paused,fault;
} Film;
typedef struct {
    unsigned result,displayed,skipped,decoded,late,paused,samples,ticks,elapsed;
    unsigned free_start,free_low,free_end;
#ifdef STORY_TEST
    unsigned audio_crc,lag,early;
#endif
    int error;
} FilmStats;
static FilmStats film_stats;
static Film *film_audio;
static inline void film_fence(void) { __asm__ volatile("sync" ::: "memory"); }

static int event_audio(SceSize size,void *argument) {
    (void)size; (void)argument;
    Film *f=film_audio;
    unsigned page=0,cursor=0,total=f->head.ticks*FILM_SAMPLES;
    while (!quit && !f->stop && cursor<total) {
        int16_t *dst=f->output[page];
        bool paused=f->paused;
        unsigned published=f->published;
        film_fence();
        unsigned count=paused?0:film_pcm(f->ring,published,f->head.ticks,cursor,dst);
        if (!count) {
            if (!paused) ++f->starved;
            memset(dst,0,FILM_BLOCK*4);
        }
        if (sceAudioOutputBlocking(f->channel,PSP_AUDIO_VOLUME_MAX,dst)<0) {
            f->fault=true;
            return 0;
        }
#ifdef STORY_TEST
        if (count) film_stats.audio_crc=~page_crc(~film_stats.audio_crc,(const uint8_t *)dst,count*4);
#endif
        f->played=cursor;
        cursor+=count;
        film_fence();
        f->submitted=cursor;
        page^=1;
    }
    for (unsigned i=0;i<80 && !quit && !f->stop &&
                       sceAudioGetChannelRestLen(f->channel)>0;i++) sceKernelDelayThread(1000);
    f->played=cursor;
    return 0;
}

// Sample the hardware queue between 1024-frame callbacks. Silence during
// a pause or a storage stall earns no time. Clamp to the last observation
// if a new block arrived between reading the two counters.
static unsigned film_clock(Film *f,unsigned prior) {
    unsigned sent=f->submitted;
    int queued=sceAudioGetChannelRestLen(f->channel);
    unsigned played=queued<0?f->played:sent>(unsigned)queued?sent-queued:0;
    return played>prior?played:prior;
}

// Only the producer changes published. A slot is recycled after the audio
// worker copied its last sample AND video retired the corresponding picture.
static bool next_packet(Film *f) {
    unsigned index=f->published;
    FilmSlot *slot=f->ring+index%FILM_RING;
    FilmPacket *p=&slot->packet;
    if (sceIoRead(f->file,p,sizeof *p)!=(int)sizeof *p || !film_packet(&f->head,p,index))
        return false;
    unsigned bytes=sizeof slot->pcm+p->jpeg;
    f->bytes+=sizeof *p+bytes;
    if (p->jpeg>f->peak) f->peak=p->jpeg;
    if (f->bytes>f->head.bytes || (index+1==f->head.ticks &&
        (f->bytes!=f->head.bytes || f->peak!=f->head.largest))) return false;
    uint8_t *payload=(uint8_t *)slot+offsetof(FilmSlot,pcm);
    if (sceIoRead(f->file,payload,bytes)!=(int)bytes || !film_payload(slot)) return false;
    film_fence();
    f->published=index+1;
    return true;
}

static bool movie_picture(Film *f,unsigned tick) {
    FilmSlot *s=&f->ring[tick%FILM_RING];
    if (s->packet.index!=tick) return false;
    if (!s->packet.jpeg) return true;
    sceKernelDcacheWritebackRange(s->jpeg,s->packet.jpeg);
    sceKernelDcacheWritebackInvalidateRange(f->pixels,FILM_WIDTH*FILM_HEIGHT*4);
    int decoded=sceJpegDecodeMJpeg(s->jpeg,s->packet.jpeg,(uint8_t *)f->pixels,0);
    if (decoded!=(FILM_WIDTH<<16|FILM_HEIGHT)) {
        film_stats.error=decoded;
        return false;
    }
    sceKernelDcacheWritebackRange(f->pixels,FILM_WIDTH*FILM_HEIGHT*4);
    ++film_stats.decoded;
    return true;
}

static void film_text(const FilmCaption *line) {
    char text[120];
    memcpy(text,line->text,sizeof text);
    unsigned rows=1;
    for (char *s=text;*s;s++) if (*s=='\n') rows++;
    int y=246-18*(rows-1);
    for (char *s=text;s;) {
        char *next=strchr(s,'\n');
        if (next) *next++=0;
        int width=text_width(s);
        if (width<=420) {
            int x=(W-width)/2;
            rect(x-6,y-1,width+12,18,0xa4090806);
            caption(x+1,y+1,s,0xff000000);
            caption(x,y,s,white);
        }
        y+=18;
        s=next;
    }
}

static void film_present(Film *f,unsigned tick) {
    sceGuStart(GU_DIRECT,list);
    sceGuClearColor(0xff000000);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    sceGuDisable(GU_FOG);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_ALPHA_TEST);
    sceGuDisable(GU_BLEND);
    if (tick>=f->head.lead && film_stats.decoded) {
        sceGuEnable(GU_TEXTURE_2D);
        sceGuTexFlush();
        sceGuTexMode(GU_PSM_8888,0,0,GU_FALSE);
        sceGuTexImage(0,512,256,FILM_WIDTH,f->pixels);
        sceGuTexWrap(GU_CLAMP,GU_CLAMP);
        sceGuTexFilter(GU_LINEAR,GU_LINEAR);
        sceGuTexFunc(GU_TFX_REPLACE,GU_TCC_RGB);
        // Sixteen narrow strips keep texture reuse high and share exact
        // boundaries. Fit the full top screen inside 480 by 272.
        typedef struct { float u,v; short x,y,z,pad; } Strip;
        Strip *v=sceGuGetMemory(32*sizeof *v);
        for (int i=0;i<16;i++) {
            int x=13+(454*i+8)/16,right=13+(454*(i+1)+8)/16;
            v[2*i]=(Strip){(x-13)*(400.f/454),0,x,0,0,0};
            v[2*i+1]=(Strip){(right-13)*(400.f/454),240,right,H,0,0};
        }
        sceGuDrawArray(GU_SPRITES,GU_TEXTURE_32BITF|GU_VERTEX_16BIT|GU_TRANSFORM_2D,32,NULL,v);
    }
    used=ui_overflow=letter_count=0;
    typeface=(const Typeface *)(bytes(&episode)+episode.lettering);
    for (unsigned i=0;i<f->head.captions;i++) {
        const FilmCaption *c=f->lines+i;
        if (tick>=c->begin && tick<c->end) film_text(c);
    }
    if (f->paused) {
        rect(84,14,312,28,0xde18110d);
        caption(99,21,"Start   Resume          Cross   Skip",white);
    }
    draw_interface();
    sceGuTexWrap(GU_REPEAT,GU_REPEAT);
    sceGuTexFilter(GU_LINEAR_MIPMAP_NEAREST,GU_LINEAR);
    sceGuTexFunc(GU_TFX_MODULATE,GU_TCC_RGB);
    sceGuFinish();
    sceGuSync(0,0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
}

static SceUID film_open(const char *name) {
    char path[512];
    const char *last=strrchr(archive_path,'/');
    unsigned prefix=last?(unsigned)(last-archive_path+1):0;
    if (prefix+strlen(name)>=sizeof path) return -1;
    memcpy(path,archive_path,prefix);
    strcpy(path+prefix,name);
    return sceIoOpen(path,PSP_O_RDONLY,0);
}

static unsigned film_buttons(void) {
    SceCtrlData pad={0};
    sceCtrlPeekBufferPositive(&pad,1);
    return pad.Buttons;
}

#ifdef STORY_TEST
static unsigned test_buttons(unsigned tick,bool paused);
static void sample_picture(unsigned tick);
#endif

static int play_movie(Movie clip) {
    SceUID fd=film_open(clip.name),pool=-1,thread_id=-1;
    int result=FILM_REJECTED;
    bool muted=sounds.muted,av=false,mpeg=false,init=false,decoder=false,started=false;
    unsigned epoch=resume_epoch,held=film_buttons(),start=sceKernelGetSystemTimeLow();
    Film *f=NULL;
    FilmHeader head;
    film_stats=(FilmStats){.free_start=sceKernelTotalFreeMemSize()};
    film_stats.free_low=film_stats.free_start;
    if (fd<0) { result=FILM_MISSING; goto cleanup; }
    int length=sceIoLseek32(fd,0,PSP_SEEK_END);
    if (length<64 || sceIoLseek32(fd,0,PSP_SEEK_SET)!=0 ||
        sceIoRead(fd,&head,sizeof head)!=(int)sizeof head || !film_header(&head,clip.id,length))
        goto cleanup;
    sceGuSync(0,0);
    if (sceKernelTotalFreeMemSize()<sizeof(Film)+63+3*1024*1024) goto cleanup;
    pool=sceKernelAllocPartitionMemory(2,"Movie",PSP_SMEM_Low,sizeof(Film)+63,NULL);
    if (pool<0) goto cleanup;
    f=(Film *)(((uintptr_t)sceKernelGetBlockHeadAddr(pool)+63)&~(uintptr_t)63);
    if (!f) goto cleanup;
    memset(f,0,sizeof *f);
    f->file=fd;
    f->channel=-1;
    f->head=head;
    film_stats.ticks=head.ticks;
    unsigned text=head.captions*sizeof(FilmCaption);
    f->bytes=sizeof head+text;
    if ((text && sceIoRead(fd,f->lines,text)!=(int)text) || !film_captions(&head,f->lines))
        goto cleanup;
    while (f->published<FILM_RING && f->published<head.ticks)
        if (!next_packet(f)) goto cleanup;
#define MOVIE_INIT(flag,call) do { int status=(call); if (status<0) { film_stats.error=status; goto cleanup; } flag=true; } while(0)
    MOVIE_INIT(av,sceUtilityLoadAvModule(PSP_AV_MODULE_AVCODEC));
    MOVIE_INIT(mpeg,sceUtilityLoadAvModule(PSP_AV_MODULE_MPEGBASE));
    MOVIE_INIT(init,sceJpegInitMJpeg());
    MOVIE_INIT(decoder,sceJpegCreateMJpeg(FILM_WIDTH,FILM_HEIGHT));
    f->channel=sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL,FILM_BLOCK,PSP_AUDIO_FORMAT_STEREO);
    if (f->channel<0) goto cleanup;
    thread_id=sceKernelCreateThread("Event stereo",event_audio,0x12,8192,PSP_THREAD_ATTR_USER,NULL);
    if (thread_id<0) goto cleanup;
    film_stats.free_low=sceKernelTotalFreeMemSize();
    if (film_stats.free_low<3u*1024*1024) goto cleanup;
    sounds.muted=true;
    film_audio=f;
    MOVIE_INIT(started,sceKernelStartThread(thread_id,0,NULL));
#undef MOVIE_INIT
    unsigned next=0,clock=0;
    bool repaint=false;
    while (!quit && !f->fault) {
        if (epoch!=resume_epoch) { result=FILM_INTERRUPTED; break; }
        unsigned buttons=film_buttons();
#ifdef STORY_TEST
        buttons=test_buttons(next,f->paused);
#endif
        unsigned edge=buttons&~held;
        held=buttons;
        if (edge&PSP_CTRL_CROSS) { result=FILM_SKIPPED; break; }
        if (edge&PSP_CTRL_START) {
            f->paused=!f->paused;
            if (f->paused) ++film_stats.paused;
            repaint=true;
        }
        unsigned copied=f->submitted;
        film_fence();
        unsigned retired=copied/FILM_SAMPLES;
        if (retired>next) retired=next;
        while (f->published<head.ticks && f->published-retired<FILM_RING)
            if (!next_packet(f)) goto cleanup;
        clock=film_clock(f,clock);
        // Start work half a vblank before the desired presentation.
        unsigned tick=(clock+FILM_RATE/120)/FILM_SAMPLES;
        if (f->played>=head.ticks*FILM_SAMPLES && next>=head.ticks) { result=FILM_FINISHED; break; }
        if (tick>=f->published) tick=f->published-1;
        if (!f->paused && tick>=next) {
            if (!movie_picture(f,tick)) break;
            film_stats.skipped+=tick-next;
            ++film_stats.displayed;
            next=tick+1;
            repaint=true;
        }
        if (repaint) {
            film_present(f,next?next-1:0);
#ifdef STORY_TEST
            if (next && !f->paused) {
                unsigned target=(next-1)*FILM_SAMPLES;
                unsigned actual=film_clock(f,clock);
                if (target>actual && target-actual>film_stats.early) film_stats.early=target-actual;
                if (actual>target && actual-target>film_stats.lag) film_stats.lag=actual-target;
            }
            sample_picture(next?next-1:0);
#endif
            repaint=false;
        } else sceKernelDelayThread(1800);
    }
cleanup:
    if (f) {
        f->stop=true;
        if (started) sceKernelWaitThreadEnd(thread_id,NULL);
        if (thread_id>=0) sceKernelDeleteThread(thread_id);
        if (f->channel>=0) sceAudioChRelease(f->channel);
        film_stats.samples=f->submitted;
        film_stats.late=f->starved;
        film_audio=NULL;
    }
    sounds.muted=muted;
    if (decoder) sceJpegDeleteMJpeg();
    if (init) sceJpegFinishMJpeg();
    if (mpeg) sceUtilityUnloadAvModule(PSP_AV_MODULE_MPEGBASE);
    if (av) sceUtilityUnloadAvModule(PSP_AV_MODULE_AVCODEC);
    if (pool>=0) sceKernelFreePartitionMemory(pool);
    if (fd>=0) sceIoClose(fd);
    film_stats.elapsed=sceKernelGetSystemTimeLow()-start;
    film_stats.free_end=sceKernelTotalFreeMemSize();
    film_stats.result=result;
    return result;
}
