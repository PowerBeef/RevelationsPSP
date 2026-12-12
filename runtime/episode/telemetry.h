#pragma once
// Little-endian, append-only flight recorder. No screenshots on timing builds.
// A complete trace has a header, N fixed-size records and an explicit trailer.
#include "game.h"
#ifdef PROFILE
#include <pspsysmem.h>
#include <string.h>
#define MEASURE(...) do { __VA_ARGS__; } while(0)
typedef struct {
    uint32_t frame, begin_us, swap_us, vblanks, ticks, game_tick, room, stage, flags;
    uint32_t sequence, command, step_us, pose_us, world_us, actors_us, hud_us, fence_us;
    uint32_t list_bytes, draws, world_draws, world_tri, prop_draws, binds, skin, gloss;
    uint32_t wb_bytes, clip_vertices, errors, free_mem, largest, stack_free, audio_stack;
    uint32_t samples, mix_late, save_request, saved, io_us, io_bytes, resident, debt, input_age;
    uint32_t hp, ammo, taps, timer, assists, x_bits, z_bits, yaw_bits, pose_ids, state;
    uint32_t cpu, bus, vcount, hot_bytes, tex_hits, cache_flush, flags2;
    uint32_t clip_tests, replaced, fallbacks, clip_us;
    uint32_t transforms,reused,rigid,ui_vertices,writebacks,skin_limit,gloss_limit,ui_limit;
    uint32_t loader_stack,save_stack,trace_stack,queue_pages,trace_pages,trace_us;
    uint32_t actor_draws,actor_indices,prop_indices,effect_draws,effect_vertices,actors_culled,shade_reuse;
    uint32_t idle_us,ready_wall_us,pad_stamp,sample_to_swap_us,edges;
    uint32_t load_room,load_serial,load_start_us,load_us,page_bits[3],checkpoint_us;
} Sample;
_Static_assert(sizeof(Sample)==96*4,"trace ABI");

// A 48 KiB page takes 128 frames to fill. One writer owns the file while
// playing. Never block simulation or recycle an in-flight page. A full
// ring or a short write leaves an incomplete take without a valid trailer.
enum { LOG_PAGES=3, PAGE_SAMPLES=128 };
static Sample log_pages[LOG_PAGES][PAGE_SAMPLES] __attribute__((aligned(64))),sample;
static unsigned page_count,logged,last_swap,trace_hash,last_clock;
static volatile unsigned audio_samples,mix_late;
static unsigned save_requested,save_confirmed;
static SceUID trace_fd=-1,trace_thread=-1,trace_sema=-1;
static volatile unsigned sent_pages,written_pages,flush_cost;
static volatile bool trace_failed,trace_end;
static inline unsigned now_us(void) { return sceKernelGetSystemTimeLow(); }
static inline uint32_t as_bits(float x) { uint32_t u; memcpy(&u,&x,4); return u; }
static inline void hash_trace(const void *data,unsigned length) {
    const unsigned char *raw=data;
    for (unsigned i=0;i<length;i++) trace_hash=(trace_hash^raw[i])*16777619u;
}
static void write_trace(const void *data,unsigned size) {
    if (!trace_failed && size && sceIoWrite(trace_fd,data,size)!=(int)size) trace_failed=true;
}
static int trace_writer(SceSize n,void *arg) {
    (void)n; (void)arg;
    for (;;) {
        if (sceKernelWaitSema(trace_sema,1,NULL)<0) { trace_failed=true; break; }
        if (trace_end && written_pages==sent_pages) break;
        unsigned begin=now_us();
        write_trace(log_pages[written_pages%LOG_PAGES],sizeof log_pages[0]);
        flush_cost=now_us()-begin;
        ++written_pages;
    }
    return 0;
}
static void trace_open(const Pack *p,unsigned mode,unsigned boot_cost) {
    sceIoMkdir("ms0:/PSP",0777);
    sceIoMkdir("ms0:/PSP/REVTRACE",0777);
    char name[64];
    for (unsigned i=0;i<1024 && trace_fd<0;i++) {
        snprintf(name,sizeof name,"ms0:/PSP/REVTRACE/T%07u.BIN",i);
        SceIoStat stat;
        if (sceIoGetstat(name,&stat)>=0) continue;
        trace_fd=sceIoOpen(name,PSP_O_CREAT|PSP_O_EXCL|PSP_O_WRONLY,0666);
        if (trace_fd<0) return;
    }
    if (trace_fd<0) return;
    trace_sema=sceKernelCreateSema("Trace ready",0,0,LOG_PAGES+1,NULL);
    if (trace_sema>=0)
        trace_thread=sceKernelCreateThread("Trace archive",trace_writer,0x23,12288,PSP_THREAD_ATTR_USER,NULL);
    if (trace_thread<0 || sceKernelStartThread(trace_thread,0,NULL)<0) {
        if (trace_thread>=0) sceKernelDeleteThread(trace_thread);
        if (trace_sema>=0) sceKernelDeleteSema(trace_sema);
        sceIoClose(trace_fd);
        trace_thread=trace_sema=trace_fd=-1;
        return;
    }
    static const uint32_t marker[] __attribute__((used))={0x34545652u,0x3a474154u,TRACE_TAG};
    uint32_t header[]={0x31545652u,4,sizeof(Sample),mode,p->size,0,
        sceKernelDevkitVersion(),scePowerGetCpuClockFrequencyInt(),scePowerGetBusClockFrequencyInt(),
        sceKernelTotalFreeMemSize(),sceKernelMaxFreeMemSize(),LIST_BYTES,
        0,0,0,0,boot_cost,sample.io_us,sample.io_bytes,p->arena};
    memcpy(&header[5],p->magic,4);
    memcpy(header+12,marker+2,16);
    trace_hash=2166136261u;
    hash_trace(header,sizeof header);
    write_trace(header,sizeof header);
    last_swap=now_us();
}
static inline unsigned trace_stack_free(SceUID thread) {
    int rest=thread>=0?sceKernelGetThreadStackFreeSize(thread):-1;
    return rest>=0?(unsigned)rest:0;
}
static void trace_begin(SceUID loader,SceUID saver) {
    static unsigned avail,largest,stack,audio_stack,cpu,bus,loader_stack,save_stack,trace_stack;
    memset(&sample,0,sizeof sample);
    sample.frame=logged+1;
    if (!(logged%30)) {
        avail=sceKernelTotalFreeMemSize();
        largest=sceKernelMaxFreeMemSize();
        stack=trace_stack_free(sceKernelGetThreadId());
        audio_stack=trace_stack_free(worker);
        loader_stack=trace_stack_free(loader);
        save_stack=trace_stack_free(saver);
        trace_stack=trace_stack_free(trace_thread);
        cpu=scePowerGetCpuClockFrequencyInt();
        bus=scePowerGetBusClockFrequencyInt();
    }
    sample.free_mem=avail; sample.largest=largest;
    sample.stack_free=stack; sample.audio_stack=audio_stack;
    sample.loader_stack=loader_stack; sample.save_stack=save_stack; sample.trace_stack=trace_stack;
    sample.trace_pages=written_pages; sample.queue_pages=sent_pages-sample.trace_pages;
    sample.trace_us=flush_cost;
    sample.cpu=cpu; sample.bus=bus;
    sample.ticks=1;
    sample.begin_us=last_clock=now_us();
}
static inline unsigned trace_lap(void) {
    unsigned at=now_us(), elapsed=at-last_clock;
    last_clock=at;
    return elapsed;
}
static void trace_command(Command c) {
    sample.command=c.run|(c.strafe<<1)|(c.use<<2)|(c.reverse<<3)|(c.pause<<4)|
        (c.map<<5)|(c.fire<<6)|(c.focus<<7)|((uint32_t)(128+127*c.horizontal)<<8)|
        ((uint32_t)(128+127*c.forward)<<16);
}
static void trace_present(const Game *g,unsigned blanks,unsigned vc,unsigned clips) {
    unsigned at=now_us();
    sample.swap_us=at-last_swap;
    last_swap=at;
    sample.vblanks=blanks; sample.vcount=vc;
    sample.game_tick=g->tick; sample.room=g->pos.room; sample.stage=g->stage;
    sample.flags=g->unlocked|(g->door<<1)|(g->save<<2)|(g->paused<<3)|(g->map<<4)|
        ((g->fade!=0)<<5)|(g->pos.done<<6)|(g->fired<<7)|(g->assisted<<8)|
        (g->close_hit<<9)|(g->damaged<<10)|(g->step<<11)|(g->partner_clear<<12)|
        (g->lock_focus<<13)|(g->release<<14);
    sample.hp=g->hp; sample.ammo=g->ammo; sample.assists=g->assists;
    sample.taps=g->taps; sample.timer=g->timer;
    sample.x_bits=as_bits(g->pos.x); sample.z_bits=as_bits(g->pos.z);
    sample.yaw_bits=as_bits(g->pos.yaw); sample.pose_ids=clips;
    sample.samples=audio_samples; sample.mix_late=mix_late;
    sample.save_request=save_requested; sample.saved=save_confirmed;
    if (audio_error) sample.errors|=1u;
    if (sample.list_bytes>=LIST_BYTES-2048) sample.errors|=2u;
    // The list is written through the GU's direct mapping. Inspect a
    // separate aligned cache line after the frame fence.
    sceKernelDcacheWritebackInvalidateRange(list+LIST_WORDS,64);
    const volatile unsigned *guard=list+LIST_WORDS;
    for (unsigned i=0;i<16;i++) if (guard[i]!=LIST_SENTINEL) sample.errors|=64;
    if (sample.flags2&128) sample.sample_to_swap_us=at-sample.pad_stamp;
    // Include facing and the animated lock, even on frames without input.
    // No padding or pointers enter the fingerprint.
    uint32_t keys[]={g->tick,g->fight,g->pos.room,g->stage,g->timer,g->target,g->fade,
        g->ammo,g->reserve,g->hp,g->life,g->taps,g->shots,g->assists,g->escapes,
        g->contact,g->action,g->blade,g->kicked,g->partner_aim,g->partner_recoil,
        sample.yaw_bits,g->release,g->lock_focus,g->grab_no,g->retry_ammo,g->retry_reserve,
        g->reload,g->cooldown,g->recoil,g->tap_down,g->grab_delay,g->hurt,g->strikes,
        (unsigned)(int)(1000*g->pos.x),(unsigned)(int)(1000*g->pos.z),
        (unsigned)(int)(1000*g->parker.x),(unsigned)(int)(1000*g->parker.z),
        (unsigned)(int)(1000*g->ooze.x),(unsigned)(int)(1000*g->ooze.z),sample.flags,clips};
    sample.state=checksum(keys,sizeof keys);
    if (sent_pages-written_pages>=LOG_PAGES || trace_failed) {
        trace_failed=true;
        return;
    }
    hash_trace(&sample,sizeof sample);
    log_pages[sent_pages%LOG_PAGES][page_count++]=sample;
    ++logged;
    if (page_count==PAGE_SAMPLES) {
        ++sent_pages;
        page_count=0;
        if (sceKernelSignalSema(trace_sema,1)<0) trace_failed=true;
    }
}
static void trace_close(bool cleared,bool audio_ok) {
    if (trace_fd<0) return;
    trace_end=true;
    sceKernelSignalSema(trace_sema,1);
    sceKernelWaitThreadEnd(trace_thread,NULL);
    sceKernelDeleteThread(trace_thread);
    sceKernelDeleteSema(trace_sema);
    if (written_pages!=sent_pages) trace_failed=true;
    write_trace(log_pages[sent_pages%LOG_PAGES],page_count*sizeof(Sample));
    uint32_t trailer[]={0x21444e45,logged,0,cleared,audio_ok,save_requested,save_confirmed};
    hash_trace(trailer,sizeof trailer);
    trailer[2]=trace_hash;
    write_trace(trailer,sizeof trailer);
    if (sceIoClose(trace_fd)<0) trace_failed=true;
    trace_fd=-1;
}
// The host probe separately instruments draw decisions. Profile the actual
// user-mode build, including HUD and cache writes, without patching the SDK.
#define sceGumDrawArray(...) (sample.draws++,sceGumDrawArray(__VA_ARGS__))
#define sceGuDrawArray(...) (sample.draws++,sceGuDrawArray(__VA_ARGS__))
#define sceKernelDcacheWritebackRange(p,n) (sample.writebacks++,sample.wb_bytes+=(n),sceKernelDcacheWritebackRange(p,n))
#else
#define MEASURE(...) do {} while(0)
#endif
