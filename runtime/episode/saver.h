#pragma once
// Main owns submission and acknowledgement. One worker serializes the two
// alternating slots. The collision catalog used by commit stays resident.
enum { SAVE_DEPTH=4 };
typedef struct { Game state; bool read,success; unsigned elapsed; } PendingSave;
static Record requested_slot;
static bool reading_slot,slot_ok;
static PendingSave pending[SAVE_DEPTH];
static unsigned issued,retired;
static SceUID save_thread=-1, requests=-1, replies=-1;
static volatile bool ending_saves;

static bool persist(const Game *g) {
    sceIoMkdir("ms0:/PSP",0777);
    sceIoMkdir("ms0:/PSP/SAVEDATA",0777);
    sceIoMkdir(FOLDER,0777);
    return commit(slots,&episode,g);
}

static int save_owner(SceSize count,void *unused) {
    (void)count; (void)unused;
    unsigned next=0;
    while (sceKernelWaitSema(requests,1,NULL)>=0 && !ending_saves) {
        PendingSave *job=&pending[next++%SAVE_DEPTH];
        unsigned begin=sceKernelGetSystemTimeLow();
        job->success=job->read?newest(slots,&episode,&requested_slot)>=0:persist(&job->state);
        job->elapsed=sceKernelGetSystemTimeLow()-begin;
        sceKernelSignalSema(replies,1);
    }
    return 0;
}

static void start_saves(void) {
    requests=sceKernelCreateSema("Save requests",0,0,SAVE_DEPTH,NULL);
    replies=sceKernelCreateSema("Save replies",0,0,SAVE_DEPTH,NULL);
    if (requests<0 || replies<0) return;
    save_thread=sceKernelCreateThread("Checkpoint",save_owner,0x20,16384,PSP_THREAD_ATTR_USER,NULL);
    if (save_thread>=0 && sceKernelStartThread(save_thread,0,NULL)<0) {
        sceKernelDeleteThread(save_thread);
        save_thread=-1;
    }
}
static void acknowledge(Game *g,bool ok) {
    if (ok) {
        MEASURE(++save_confirmed);
        ++sounds.saved;
        g->saved=65;
        g->failed=0;
    } else {
        g->saved=0;
        g->failed=120;
    }
}
static void poll_saves(Game *g,bool wait) {
    while (retired!=issued) {
        int status=wait?sceKernelWaitSema(replies,1,NULL):sceKernelPollSema(replies,1);
        if (status<0) break;
        PendingSave *job=&pending[retired++%SAVE_DEPTH];
        MEASURE(sample.checkpoint_us+=job->elapsed;
                sample.io_us+=job->elapsed; sample.io_bytes+=sizeof(Record));
        if (job->read) {
            slot_ok=job->success;
            reading_slot=false;
        } else acknowledge(g,job->success);
    }
}
static void save_game(Game *g) {
    MEASURE(++save_requested);
    if (save_thread<0) {
        // If the worker could not start, preserve checkpoint functionality.
        acknowledge(g,persist(g));
        return;
    }
    poll_saves(g,issued-retired>=SAVE_DEPTH);
    if (issued-retired>=SAVE_DEPTH) { acknowledge(g,false); return; }
    pending[issued%SAVE_DEPTH].read=false;
    pending[issued%SAVE_DEPTH].state=*g;
    if (sceKernelSignalSema(requests,1)<0) acknowledge(g,false);
    else ++issued;
}
#ifndef CAPTURE
static void request_slot(Game *g) {
    // Queue behind any outstanding saves so a reload can never see a torn
    // checkpoint. Return to the loading view while the same worker reads.
    slot_ok=false;
    if (save_thread<0) {
        slot_ok=newest(slots,&episode,&requested_slot)>=0;
        return;
    }
    poll_saves(g,false);
    if (issued-retired>=SAVE_DEPTH) return;
    pending[issued%SAVE_DEPTH].read=true;
    if (sceKernelSignalSema(requests,1)<0) return;
    reading_slot=true;
    ++issued;
}
#endif
static void stop_saves(Game *g) {
    poll_saves(g,true);
    if (save_thread>=0) {
        ending_saves=true;
        sceKernelSignalSema(requests,1);
        sceKernelWaitThreadEnd(save_thread,NULL);
        sceKernelDeleteThread(save_thread);
    }
    if (requests>=0) sceKernelDeleteSema(requests);
    if (replies>=0) sceKernelDeleteSema(replies);
}
