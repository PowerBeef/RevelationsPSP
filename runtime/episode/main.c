#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspgu.h>
#include <pspgum.h>
#include <psppower.h>
#include <pspaudio.h>
#include <stdlib.h>
#include "save.h"
#include "audio.h"
#include "../platform.h"
#include "display.h"

PSP_MODULE_INFO("Revelations Episode 1",0,0,3);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(1024);

extern const unsigned char episode_data[];
#define episode (*(const Pack *)episode_data)
static Mixer mixer;
#ifdef CAPTURE
static volatile unsigned played;
#ifdef ENCOUNTER
static FILE *soundtrack;
#endif
#endif
static Sounds sounds;
#ifdef CAPTURE
#define FOLDER "ms0:/PSP/SAVEDATA/REVE02TEST"
#else
#define FOLDER "ms0:/PSP/SAVEDATA/REVE02"
#endif
static const char *const slots[]={FOLDER "/A.BIN",FOLDER "/B.BIN"};

static int channel, worker;
static volatile bool audio_error;
static int audio_worker(SceSize n, void *data) {
    (void)n; (void)data;
    static int16_t buf[2][1024*2] __attribute__((aligned(64)));
    unsigned page=0;
    while (!quit) {
        mix(&mixer,&sounds,&episode,buf[page],1024);
        if (sceAudioOutputBlocking(channel,PSP_AUDIO_VOLUME_MAX,buf[page])<0) {
            audio_error=true;
            break;
        }
#ifdef ENCOUNTER
        if (soundtrack && fwrite(buf[page],4,1024,soundtrack)!=1024) audio_error=true;
#endif
        page^=1;
#ifdef CAPTURE
        played+=1024;
#endif
    }
    return 0;
}

static bool sound_start(void) {
    channel=sceAudioChReserve(PSP_AUDIO_NEXT_CHANNEL,1024,PSP_AUDIO_FORMAT_STEREO);
    if (channel<0) return false;
    worker=sceKernelCreateThread("Room mix",audio_worker,0x12,8192,PSP_THREAD_ATTR_USER,NULL);
    if (worker>=0 && sceKernelStartThread(worker,0,NULL)>=0) return true;
    if (worker>=0) sceKernelDeleteThread(worker);
    sceAudioChRelease(channel);
    return false;
}

static void sound_stop(void) {
    sceKernelWaitThreadEnd(worker,NULL);
    sceKernelDeleteThread(worker);
    for (int i=0;i<60 && sceAudioGetChannelRestLen(channel)>0;i++) sceKernelDelayThread(1000);
    sceAudioChRelease(channel);
}

static void save_game(Game *g) {
    sceIoMkdir("ms0:/PSP",0777);
    sceIoMkdir("ms0:/PSP/SAVEDATA",0777);
    sceIoMkdir(FOLDER,0777);
    if (commit(slots,&episode,g)) {
        ++sounds.saved;
        g->saved=65;
        g->failed=0;
    } else g->failed=120;
}

#ifndef CAPTURE
static Command input(SceCtrlData pad, unsigned edge) {
    unsigned held=pad.Buttons;
    float x=(pad.Lx-128)/127.f, y=(128-pad.Ly)/127.f;
    float mag=sqrtf(x*x+y*y);
    float gain=mag>.18f?(fminf(1,mag)-.18f)/(.82f*mag):0;
    x*=gain; y*=gain;
    if (held&(PSP_CTRL_LEFT|PSP_CTRL_RIGHT)) x=!!(held&PSP_CTRL_RIGHT)-!!(held&PSP_CTRL_LEFT);
    if (held&(PSP_CTRL_UP|PSP_CTRL_DOWN)) y=!!(held&PSP_CTRL_UP)-!!(held&PSP_CTRL_DOWN);
    return (Command){x,y,held&PSP_CTRL_RTRIGGER,held&PSP_CTRL_LTRIGGER,
        edge&PSP_CTRL_CROSS,edge&PSP_CTRL_CIRCLE,edge&PSP_CTRL_START,edge&PSP_CTRL_SELECT,
        held&PSP_CTRL_SQUARE,held&PSP_CTRL_TRIANGLE};
}
#else
#include "replay.h"
static Command replay(Game *g) {
    if (g->stage!=QUIET) return encounter_input(g);
    static unsigned room=0, point=1;
    if (g->pos.room!=room) { room=g->pos.room; point=1; }
    if (g->fade || g->pos.done) return (Command){0};
    const Route *r=routes+room;
    while (point<r->count) {
        float dx=r->points[point].x-g->pos.x,dz=r->points[point].z-g->pos.z;
        if (squared(dx,dz)<.012f) { ++point; continue; }
        float a=atan2f(dx,-dz)-g->pos.yaw;
        a=atan2f(sinf(a),cosf(a));
        return (Command){.run=true,.horizontal=limit(a/.081f,-1,1),.forward=fabsf(a)<.12f};
    }
    if (!room && !g->unlocked) return (Command){.fire=true};
    return (Command){.use=true};
}
#endif

#ifdef ENCOUNTER
static bool write_frame(FILE *file) {
    void *buf=NULL;
    int width=0,fmt=0;
    sceDisplayGetFrameBuf(&buf,&width,&fmt,PSP_DISPLAY_SETBUF_IMMEDIATE);
    return file && buf && fmt==PSP_DISPLAY_PIXEL_FORMAT_565 && width==STRIDE &&
        fwrite(buf,1,BUFFER,file)==BUFFER;
}
#endif

int main(void) {
    int thread=sceKernelCreateThread("Exit thread",callbacks,0x11,4096,0,NULL);
    if (thread>=0) sceKernelStartThread(thread,0,NULL);
    scePowerSetClockFrequency(333,333,166);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    sceKernelDcacheWritebackAll();
    graphics();
    Game g={0};
    place(&g,&episode,start);
    Record record;
    mixer.cursor=episode.samples*441;
#ifdef ENCOUNTER
    soundtrack=fopen("ms0:/audio.s16le","wb");
    unsigned audio_start=0;
#endif
    bool sound_ok=sound_start();
#ifdef CAPTURE
    unsigned frame=0, captured=0, peak=0, cleared=0;
    bool landed=false;
#ifdef ENCOUNTER
    // Isolated checkpoint equivalent for frame-by-frame comparison. The
    // ordinary full-route smoke test keeps its own real door inventory.
    resume_fight(&g,&episode,(Progress){-2.17f,137.05f,0,6,0},6,15);
    FILE *video=fopen("ms0:/encounter.bgr565","wb");
    FILE *miss=fopen("ms0:/miss.bgr565","wb");
    FILE *failure=fopen("ms0:/miss.csv","w");
    if (failure) fprintf(failure,"event,seconds,frame,taps,hp,ammo\n");
    unsigned written=0, missed=0, wait=0, lost_frames=0;
    bool losing=true;
#endif
    FILE *trace=fopen("ms0:/fight.csv","w");
    if (trace) fprintf(trace,"frame,tick,stage,timer,grabs,escapes,taps,hp,enemy_hp,ammo,shots,assists,aim_ticks,clear,moving,player_x,player_z,enemy_x,enemy_z,partner_x,partner_z,jill_clip,enemy_clip,partner_clip,vblanks,command_cross,partner_recoil,swing_cue,close_hit\n");
    FILE *events=fopen("ms0:/events.csv","w");
    if (events) fprintf(events,"event,seconds,room,hp,enemy_hp,shots,hits,assists,damage_taken,ammo,reserve,grabs,escapes,taps\n");
#else
    unsigned last=0;
    if (newest(slots,&episode,&record)>=0) restore(&g,&episode,&record);
#endif
    unsigned tick=sceDisplayGetVcount();
    while (!quit) {
        unsigned previous_tick=g.tick;
#ifndef CAPTURE
        SceCtrlData pad={.Lx=128,.Ly=128};
        sceCtrlPeekBufferPositive(&pad,1);
        unsigned edge=pad.Buttons&~last;
        last=pad.Buttons;
        if (g.paused && (edge&PSP_CTRL_UP)) {
            place(&g,&episode,doors[10].landing);
        } else if (g.paused && (edge&PSP_CTRL_SQUARE)) {
            if (newest(slots,&episode,&record)>=0) restore(&g,&episode,&record);
            else { g.paused=false; g.failed=100; }
        } else if (g.paused && (edge&PSP_CTRL_TRIANGLE)) {
            place(&g,&episode,start);
        } else advance(&g,&episode,input(pad,edge));
#else
        unsigned before=g.stage, was_fade=g.fade;
        ++frame;
        Command controls={0};
#ifdef ENCOUNTER
        if (losing) {
            // Hold Cross across the missed prompt, then release and retry
            // through the normal game path. Keep its clock and frames separate.
            controls.use=g.stage==GRABBED || g.stage==DYING;
            if (g.stage==LOST) controls.use=++wait>12;
        } else {
            if (frame==1) audio_start=played;
            controls=replay(&g);
        }
        advance(&g,&episode,controls);
        float seconds=(frame-1)/30.f;
#else
        if (frame==8 || frame==12) { controls.map=true; advance(&g,&episode,controls); }
        else if (frame>15) { controls=replay(&g); advance(&g,&episode,controls); }
        float seconds=((int)frame-5)/30.f;
#endif
#endif
        sounds.room=g.pos.room;
        if (g.step) ++sounds.step;
        if (g.door) ++sounds.door;
        if (g.stage==QUIET && g.fired) ++sounds.burst;
        else if (previous_tick!=g.tick) combat_audio(&sounds,&g);
        if (g.damaged || (g.stage==REVEAL && g.timer==REVEAL_TICKS && !g.paused && !g.map))
            ++sounds.alarm;
        if (g.save) save_game(&g);
        draw_game(&episode,&g,sound_ok && !audio_error);
        do { sceDisplayWaitVblankStart(); } while (sceDisplayGetVcount()-tick<2);
#ifdef CAPTURE
        unsigned vblanks=sceDisplayGetVcount()-tick;
#endif
        tick=sceDisplayGetVcount();
        sceGuSwapBuffers();
#ifdef CAPTURE
        if (submitted>peak) peak=submitted;
#ifdef ENCOUNTER
        if (losing) {
            if (write_frame(miss)) missed++;
            const char *mark=NULL;
            if (g.stage!=before) {
                if (g.stage==GRABBED) mark="prompt";
                if (g.stage==DYING) mark="timeout";
                if (g.stage==LOST) mark="loss";
                if (g.stage==PURSUE && before==LOST) mark="retry";
            }
            if (mark && failure)
                fprintf(failure,"%s,%.4f,%u,%u,%u,%u\n",mark,seconds,frame,g.taps,g.hp,g.ammo);
            if ((g.stage==PURSUE && before==LOST) || frame>1000) {
                lost_frames=frame;
                if (miss && fclose(miss)!=0) missed=0;
                if (failure) fclose(failure);
                losing=false;
                frame=0;
            }
            continue;
        }
        if (write_frame(video)) written++;
#endif
        if (trace && g.pos.room==6 && g.stage!=QUIET)
            fprintf(trace,"%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%u,%u,%u,%u,%u,%u,%u,%u\n",
                    frame,g.fight,g.stage,g.timer,g.grab_no,g.escapes,g.taps,g.hp,g.life,g.ammo,g.shots,g.assists,
                    g.partner_aim,g.partner_clear,g.parker.moving,g.pos.x,g.pos.z,g.ooze.x,g.ooze.z,
                    g.parker.x,g.parker.z,poses[0].clip,poses[2].clip,poses[1].clip,
                    vblanks,controls.use,g.partner_recoil,
                    g.blade==BLADE_TICKS-BLADE_CUE,g.close_hit);
        if (frame==10 && !g.pos.room) capture("ms0:/chart.raw");

        if (g.pos.room==0 && g.pos.x>4 && !(captured&1)) {
            capture("ms0:/crossing.raw"); captured|=1;
        }
        if (g.pos.room==0 && g.pos.z<170 && !(captured&8)) {
            capture("ms0:/hatch.raw"); captured|=8;
        }
        if (g.pos.room==1 && !g.fade) captured|=16;
        if (g.pos.room==1 && !g.fade && g.pos.z<165 && !(captured&2)) {
            capture("ms0:/cargo.raw"); captured|=2;
        }
        if (g.pos.room==2 && !g.fade && g.pos.x< -9 && !(captured&4)) {
            capture("ms0:/hall.raw"); captured|=4;
        }
        if (g.pos.room==4 && !g.fade) {
            if (!(captured&256) && g.y< -3.2f) { capture("ms0:/descent.raw"); captured|=256; }
            if (!(captured&512) && g.pos.z<104) { capture("ms0:/north.raw"); captured|=512; }
            if (!(captured&1024) && g.pos.x> -10) { capture("ms0:/bend.raw"); captured|=1024; }
            if (!(captured&2048) && g.pos.x> -7 && g.pos.z>116) {
                capture("ms0:/return.raw"); captured|=2048;
            }
        }
        if (g.pos.room==5 && g.pos.x>3 && g.pos.z>119 && !(captured&4096)) {
            capture("ms0:/tables.raw"); captured|=4096;
        }
        const char *event=NULL;
        static const char *const entries[]={"intro","landing","passage","store","lower","dining","galley"};
        if (((frame==5 && g.pos.room==0) || (was_fade==1 && !g.fade)) && !g.pos.done) {
            event=entries[g.pos.room];
        }
        if (!g.pos.room && !(captured&32) && g.pos.x< -7.43f) { event="rail"; captured|=32; }
        if (!g.pos.room && !(captured&64) && g.pos.z<178.68f) { event="stairs"; captured|=64; }
        if (!g.pos.room && !(captured&128) && g.pos.z<171.3f) { event="crates"; captured|=128; }
        if (before!=g.stage) {
            if (g.stage==REVEAL) event="inspect";
            if (g.stage==PURSUE && before==REVEAL) event="ooze";
            if (g.stage==CATCHING && g.grab_no==2) event="attack";
            if (g.stage==GRABBED) event=g.grab_no==1?"prompt1":g.grab_no==2?"damage":"prompt3";
            if (g.stage==RELEASING) event=g.escapes==1?"release1":g.escapes==2?"escape":"release3";
            if (g.stage==FALL) event="defeat";
            if (g.stage==CLEAR) event="victory";
        }
        if (g.stage==GRABBED && g.grab_no==2 && g.timer==GRAB_TICKS-48) event="struggle";
        if (g.stage==GRABBED && g.grab_no==3 && g.timer==GRAB_TICKS-144) event="late";
        if (g.kicked && g.escapes==2) event="kick";
        if (g.stage==FALL && !landed && head_height(&episode,2)<.35f) {
            event="down"; landed=true;
        }
        if (g.stage==RECOVER && g.damaged && g.strikes==1) event="swipe";
        if (g.stage==WINDUP && g.slash && g.escapes==3 && g.timer==18 && g.partner_clear && g.partner_aim) event="support";
        if (!g.unlocked && near_door(g.pos)==0 && !(captured&8192)) { event="lock"; captured|=8192; }
        if (g.fired && g.shots>0 && g.shots<=3) event=g.shots==1?"fire":g.shots==2?"fire2":"fire3";
        if (event) {
            char path[64];
            snprintf(path,sizeof path,"ms0:/%s.raw",event);
            capture(path);
            if (events) fprintf(events,"%s,%.4f,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",event,seconds,
                g.pos.room,g.hp,g.life,g.shots,g.hits,g.assists,g.blows,g.ammo,g.reserve,g.grab_no,g.escapes,g.taps);
        }
        if ((g.pos.done && ++cleared>12) || frame>4500 || g.stage==LOST) {
            if (events) fclose(events);
            if (trace) fclose(trace);
#ifdef ENCOUNTER
            if (video && fclose(video)!=0) written=0;
#endif
            capture("ms0:/end.raw");
            int slot=newest(slots,&episode,&record);
            Game reload;
            bool loaded=slot>=0 && record.pos.done && restore(&reload,&episode,&record) &&
                        reload.pos.room==6 && reload.y< -5.9f && reload.ammo==g.ammo && reload.reserve==g.reserve;
            FILE *out=fopen("ms0:/route.txt","w");
            if (out) {
                fprintf(out,"frames %u captures %u room %u done %u saved %d audio %u samples %u peak_world_triangles %u\n",
                    frame,captured,g.pos.room,g.pos.done,loaded,sound_ok && !audio_error,played,peak);
#ifdef ENCOUNTER
                fprintf(out,"video_frames %u missed_frames %u missed_written %u audio_start %u\n",written,lost_frames,missed,audio_start);
#endif
                fclose(out);
            }
            quit=1;
        }
#endif
    }
    if (sound_ok) sound_stop();
#ifdef ENCOUNTER
    if (soundtrack) fclose(soundtrack);
#endif
    sceGuTerm();
    sceKernelExitGame();
    return 0;
}
