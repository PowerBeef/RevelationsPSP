#pragma once
#include "pages.h"
#include <pspge.h>

// Raw pages live in the PBP's PSAR or the disc's ROOMS.BIN. Seek and verify
// on one lower-priority thread. Only the main thread publishes pages.
static PageCache room_cache;
static PagePlan transfer;
static SceUID pool_id=-1,loader=-1,load_signal=-1,load_done=-1;
static const char *archive_path;
static unsigned archive_start,load_elapsed,load_serial,load_started;
static volatile unsigned wanted_serial;
static volatile bool exiting_loader;
static bool waiting_page,load_result,flush_textures;
#define EPISODE_STREAM
static int failed_room=-1;
static const char *boot_message;
static unsigned load_count;
static const uint8_t *resource(const Pack *p,unsigned offset) {
    return page_address(p,&room_cache,offset);
}
// Only the always-resident lead actor maps are copied. Two 565 buffers
// and depth end at 0xcc000. Keep 336 KiB beyond these hot pages unassigned.
enum { HOT_BYTES=896*1024, HOT_START=3*BUFFER };
_Static_assert(HOT_START+HOT_BYTES<=2*1024*1024,"GE memory partition");
typedef struct { unsigned key,length; uint8_t *base; } HotTexture;
static HotTexture hot[16];
static unsigned hot_n,hot_bytes;
static bool lead_map_pending;
static void stage_maps(void) {
    lead_map_pending=true;
    hot_bytes=hot_n=0;
#ifndef DIRECT_MAPS
    uint8_t *vram=sceGeEdramGetAddr();
    if (!vram || sceGeEdramGetSize()<HOT_START+HOT_BYTES) return;
    const Scene *s=(const Scene *)(episode_data+episode.actor);
    for (unsigned i=0;i<s->count && hot_n<16;i++) {
        const Batch *b=s->batch+i;
        bool found=false;
        for (unsigned k=0;k<hot_n;k++) if (hot[k].key==b->tex) found=true;
        if (found) continue;
        unsigned length=0;
        for (unsigned m=0;m<=(b->max_level&255);m++) length+=2*(b->w>>m)*(b->h>>m);
        if (b->max_level&SUIT_MAP) length+=length/16;
        if (length>HOT_BYTES-hot_bytes || b->tex>=episode.resident ||
            length>episode.resident-b->tex) continue;
        uint8_t *dest=vram+HOT_START+hot_bytes;
        memcpy(dest,episode_data+b->tex,length);
        sceKernelDcacheWritebackInvalidateRange(dest,length);
        hot[hot_n++]=(HotTexture){b->tex,length,dest};
        hot_bytes+=length;
    }
    flush_textures=true;
#endif
}
static const uint8_t *texture_base(const Pack *p,unsigned offset) {
    for (unsigned k=0;k<hot_n;k++) {
        if (hot[k].key==offset) {
            MEASURE(++sample.tex_hits);
            return hot[k].base;
        }
    }
    return resource(p,offset);
}
static bool room_ready(const Pack *p,unsigned room) {
    return page_has(p,&room_cache,room);
}
static bool archive_at(const char *path) {
    if (!path || !*path) return false;
    SceUID fd=sceIoOpen(path,PSP_O_RDONLY,0);
    if (fd<0) return false;
#ifdef EPISODE_DISC
    // Disc files start at byte zero. Movies are siblings of the room archive.
    bool ok=sceIoLseek32(fd,0,PSP_SEEK_END)==(int)(episode.size-episode.resident);
    sceIoClose(fd);
    if (ok) { archive_path=path; archive_start=0; }
#else
    uint32_t pbp[10];
    bool ok=sceIoRead(fd,pbp,sizeof pbp)==sizeof pbp && pbp[0]==0x50425000 &&
        pbp[9]>sizeof pbp && pbp[9]<(64u<<20) &&
        sceIoLseek32(fd,0,PSP_SEEK_END)==(int)(pbp[9]+episode.size-episode.resident);
    sceIoClose(fd);
    if (ok) { archive_path=path; archive_start=pbp[9]; }
#endif
    return ok;
}
static bool load_pages(void) {
    SceUID fd=sceIoOpen(archive_path,PSP_O_RDONLY,0);
    if (fd<0) return false;
    bool ok=true;
#ifdef SLOW_STORAGE
    if (load_count) sceKernelDelayThread(850000);
#endif
    for (unsigned i=0;ok && i<episode.pages;i++) {
        if (!transfer.fetch[i]) continue;
        const Page *d=page_dir(&episode)+i;
        int pos=archive_start+d->offset-episode.resident;
        uint8_t *dest=room_cache.pool+d->slot;
        if (sceIoLseek32(fd,pos,PSP_SEEK_SET)!=pos) { ok=false; break; }
        unsigned crc=~0u;
        for (unsigned j=0;j<d->size;j+=PAGE_BLOCK) {
            unsigned n=d->size-j<PAGE_BLOCK?d->size-j:PAGE_BLOCK;
            if (load_serial!=wanted_serial || sceIoRead(fd,dest+j,n)!=(int)n) {
                ok=false;
                break;
            }
            crc=page_crc(crc,dest+j,n);
            transfer.bytes+=n;
        }
        if (!ok || ~crc!=d->crc) { ok=false; break; }
        (sceKernelDcacheWritebackRange)(dest,d->size);
    }
    sceIoClose(fd);
    return ok;
}
static int load_worker(SceSize size,void *arg) {
    (void)size; (void)arg;
    while (sceKernelWaitSema(load_signal,1,NULL)>=0 && !exiting_loader) {
        load_started=sceKernelGetSystemTimeLow();
        load_result=load_pages();
        load_elapsed=sceKernelGetSystemTimeLow()-load_started;
        sceKernelSignalSema(load_done,1);
    }
    return 0;
}
static void reap_pages(bool wait) {
    if (!waiting_page) return;
    int status=wait?sceKernelWaitSema(load_done,1,NULL):sceKernelPollSema(load_done,1);
    if (status<0) return;
    waiting_page=false;
    ++load_count;
    MEASURE(sample.io_us+=load_elapsed; sample.io_bytes+=transfer.bytes;
            sample.load_room=transfer.room+1;
            sample.load_serial=load_serial; sample.load_start_us=load_started; sample.load_us=load_elapsed;
            for (unsigned i=0;i<episode.pages;i++) if (transfer.fetch[i])
                sample.page_bits[i/32]|=1u<<(i%32);
            if (load_serial!=wanted_serial) sample.flags2|=16;
            else if (!load_result) sample.flags2|=32);
    if (load_serial!=wanted_serial) return;
    if (!load_result) { failed_room=(int)transfer.room; return; }
    page_publish(&episode,&room_cache,&transfer);
    failed_room=-1;
    flush_textures=true;
}
static bool require_room(unsigned room,int keep,bool wait) {
    reap_pages(false);
    if (room_ready(&episode,room)) return true;
    if (waiting_page) {
        if (transfer.room!=room) ++wanted_serial;
        if (!wait) return false;
        reap_pages(true);
        if (waiting_page) return false;
        if (room_ready(&episode,room)) return true;
    }
    if (failed_room==(int)room && !wait) return false;
    if (!page_plan(&episode,&room_cache,&transfer,room,keep)) {
        failed_room=(int)room;
        return false;
    }
    load_serial=++wanted_serial;
    if (sceKernelSignalSema(load_signal,1)<0) {
        failed_room=(int)room;
        return false;
    }
    waiting_page=true;
    if (wait) reap_pages(true);
    return room_ready(&episode,room);
}
static bool start_stream(const char *path) {
    boot_message="INVALID EPISODE INDEX";
    if (!page_catalog(&episode)) return false;
    boot_message="ROOM ARCHIVE IS MISSING OR INCOMPLETE";
#ifdef EPISODE_DISC
    (void)path;
    if (!archive_at("disc0:/PSP_GAME/USRDIR/ROOMS.BIN")) return false;
#else
    if (!archive_at(path) && !archive_at("EBOOT.PBP")) return false;
#endif
    boot_message="UNABLE TO ALLOCATE ROOM CACHE";
    prepare_crc();
    stage_maps();
    pool_id=sceKernelAllocPartitionMemory(2,"Room cache",PSP_SMEM_Low,episode.arena+127,NULL);
    if (pool_id<0) return false;
    room_cache.pool=(uint8_t *)(((uintptr_t)sceKernelGetBlockHeadAddr(pool_id)+63)&~(uintptr_t)63);
    if (!room_cache.pool) return false;
    memset(room_cache.pool+episode.arena,0xa5,64);
    boot_message="UNABLE TO START ROOM LOADER";
    load_signal=sceKernelCreateSema("Request pages",0,0,1,NULL);
    load_done=sceKernelCreateSema("Pages ready",0,0,1,NULL);
    if (load_signal<0 || load_done<0) return false;
    loader=sceKernelCreateThread("Read room pages",load_worker,0x22,16384,PSP_THREAD_ATTR_USER,NULL);
    if (loader<0) return false;
    if (sceKernelStartThread(loader,0,NULL)<0) {
        sceKernelDeleteThread(loader);
        loader=-1;
        return false;
    }
    boot_message="ROOM READ OR CHECKSUM FAILED";
    return true;
}
static void stop_stream(void) {
    if (loader>=0) {
        ++wanted_serial;
        reap_pages(true);
        exiting_loader=true;
        sceKernelSignalSema(load_signal,1);
        sceKernelWaitThreadEnd(loader,NULL);
        sceKernelDeleteThread(loader);
    }
    if (load_signal>=0) sceKernelDeleteSema(load_signal);
    if (load_done>=0) sceKernelDeleteSema(load_done);
    if (pool_id>=0) sceKernelFreePartitionMemory(pool_id);
}

// At most one neighbor is speculative. Facing wins when the two doors in
// a small room are both close. Retain any nonoverlapping pages on reversal.
static void prefetch(const Game *g) {
    reap_pages(false);
    if (g->paused || g->map || g->pos.done || g->stage!=QUIET) return;
    if (g->fade) {
        if (g->fade>12) require_room(doors[g->target].landing.room,g->pos.room,false);
        return;
    }
    float best=36.f;
    int target=-1;
    for (unsigned i=0;i<DOOR_COUNT;i++) {
        const Door *d=doors+i;
        if (d->room!=g->pos.room) continue;
        float x=d->x-g->pos.x,z=d->z-g->pos.z,dist=squared(x,z);
        if (x*sinf(g->pos.yaw)-z*cosf(g->pos.yaw)<0) dist+=9;
        if (dist<best) { best=dist; target=d->landing.room; }
    }
#ifdef SLOW_STORAGE
    // Force the diagnostic build to reach a door before its pages arrive.
    (void)target;
#else
    if (target>=0) require_room((unsigned)target,g->pos.room,false);
#endif
}

static void cancel_crossing(Game *g) {
    g->fade=0;
    g->door=g->save=g->step=g->fired=false;
    g->read_error=120;
    MEASURE(sample.flags2|=8);
}
static void game_step(Game *g,Command command) {
    prefetch(g);
#ifdef CAPTURE
    // Offline capture emits exactly one sample per step, including a late
    // load. Live play yields to the loading view until the same data is ready.
    if (g->fade==13) {
        unsigned next=doors[g->target].landing.room;
        if (!room_ready(&episode,next)) {
            bool ok=require_room(next,g->pos.room,true);
            MEASURE(sample.flags2|=1);
            if (!ok) {
                cancel_crossing(g);
                return;
            }
        }
    }
#endif
    advance(g,&episode,command);
    if (g->door && failed_room==(int)doors[g->target].landing.room)
        failed_room=-1; // One explicit retry. Never spin on a failed prefetch.
}

static void stream_fence(void) {
    if (flush_textures) {
        sceGuTexFlush();
        flush_textures=false;
        MEASURE(++sample.cache_flush);
    }
    MEASURE(sample.resident=page_use(&episode,&room_cache);
            sample.hot_bytes=hot_bytes;
            for (unsigned k=0;k<64;k++) if (room_cache.pool[episode.arena+k]!=0xa5)
                sample.errors|=16);
}
