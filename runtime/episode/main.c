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
#ifndef CAPTURE
#define EPISODE_POWER
#include "controls.h"
#endif
#include "../platform.h"


PSP_MODULE_INFO("Revelations Episode 1",0,0,3);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(1024);

extern const unsigned char episode_data[];
#define episode (*(const Pack *)episode_data)
static Mixer mixer;
#ifdef CAPTURE
static volatile unsigned played;
#if defined(CAPTURE) && !defined(BENCH)
static FILE *soundtrack;
#endif
#endif
static Sounds sounds;
#if defined(CAPTURE) || defined(PROFILE) || defined(STORY_TEST)
#define FOLDER "ms0:/PSP/SAVEDATA/REVE02TEST"
#elif defined(EPISODE_DEMO)
// A playtest must neither resume nor overwrite a developer's live saves.
#define FOLDER "ms0:/PSP/SAVEDATA/REVE02DEMO"
#else
#define FOLDER "ms0:/PSP/SAVEDATA/REVE02"
#endif
static const char *const slots[]={FOLDER "/A.BIN",FOLDER "/B.BIN"};

static int channel, worker;
static volatile bool audio_error;
#include "telemetry.h"
#include "stream.h"
#include "display.h"
static int audio_worker(SceSize n, void *data) {
    (void)n; (void)data;
    static int16_t buf[2][1024*2] __attribute__((aligned(64)));
    unsigned page=0;
#ifdef PROFILE
    unsigned audio_time=now_us();
#endif
    while (!quit) {
        mix(&mixer,&sounds,&episode,buf[page],1024);
        if (sceAudioOutputBlocking(channel,PSP_AUDIO_VOLUME_MAX,buf[page])<0) {
            audio_error=true;
            break;
        }
#if defined(CAPTURE) && !defined(BENCH)
        if (soundtrack && fwrite(buf[page],4,1024,soundtrack)!=1024) audio_error=true;
#endif
        MEASURE(unsigned next=now_us(); if (next-audio_time>35000) ++mix_late;
                audio_time=next; audio_samples+=1024);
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

#include "saver.h"

// Publish tick events before another tick can overwrite a one-shot flag.
static void complete_tick(Game *g,unsigned old_tick) {
    sounds.room=g->pos.room;
    sounds.muted=g->paused || g->map;
    if (g->step) ++sounds.step;
    if (g->door) ++sounds.door;
    if (g->stage==QUIET && g->fired) ++sounds.burst;
    else if (old_tick!=g->tick) combat_audio(&sounds,g);
    if (g->damaged || (old_tick!=g->tick && g->stage==PURSUE && g->fight==REVEAL_TICKS))
        ++sounds.alarm;
    if (g->save) save_game(g);
    MEASURE(sample.step_us+=trace_lap());
    pose_tick(&episode,g);
    MEASURE(sample.pose_us+=trace_lap());
}

#ifndef CAPTURE
static void startup_error(const char *reason);
#include "loading.h"
static void resume_clock(void) {
    scePowerSetClockFrequency(333,333,166);
    stage_maps();
    reset_input(true);
    MEASURE(sample.flags2|=2);
}
#ifdef EPISODE_FILMS
#include "movie.h"
static void screen_movie(Game *g,Movie clip) {
    int result=play_movie(clip);
    // A long movie can evict the suit texture before the next world pass.
    lead_map_pending=true;
    if (result==FILM_REJECTED) g->movie_error=120;
    if (active_epoch!=resume_epoch) resume_clock();
    else reset_input(true);
}

// Keep the simulation frozen across playback. Publish the fight checkpoint
// on entry to controllable play. Confirm victory before the closing scene.
static bool story_step(Game *g,unsigned before,unsigned previous) {
    if (before==REVEAL && g->stage==PURSUE) {
        screen_movie(g,galley_movie);
        complete_tick(g,previous);
        return true;
    }
    if (before==FALL && g->stage==CLEAR) {
        complete_tick(g,previous);
        poll_saves(g,true);
        screen_movie(g,ending_movie);
        return true;
    }
    return false;
}
#endif
static void live_update(Game *g) {
    unsigned batches=0;
    if (active_epoch!=resume_epoch) resume_clock();
    if (loading.kind) { service_load(g); return; }
    collect_controls();
    MEASURE(sample.ticks=0);
    for (;;) {
        unsigned due=clock_add(&sim,sceKernelGetSystemTimeLow());
        if (!due) {
            unsigned left=(STEP_SCALE-(unsigned)sim.debt+29)/30;
#ifdef PROFILE
            unsigned wait_begin=now_us();
#endif
            if (left>300) sceKernelDelayThread(left-150);
            collect_controls();
            if (active_epoch!=resume_epoch) resume_clock();
            MEASURE(last_clock=now_us(); sample.idle_us+=last_clock-wait_begin);
            continue;
        }
        for (unsigned i=0;i<due;i++) {
            if (sim.debt<STEP_SCALE) break;
            if (g->fade==13 && !room_ready(&episode,doors[g->target].landing.room)) {
                loading.kind=HATCH_WAIT;
                loading.phase=0;
                service_load(g);
                return;
            }
            unsigned deadline=clock_step(&sim);
            unsigned edge=pad_consume(&pads,deadline);
            unsigned previous=g->tick;
            Command command=input(pads.held,edge);
            MEASURE(++sample.ticks; sample.sequence=pads.sequence; trace_command(command);
                    sample.pad_stamp=pads.held.stamp; sample.flags2|=128; sample.edges|=edge;
                    sample.input_age=now_us()-pads.held.stamp;
                    if (pads.dropped) sample.errors|=8;
                    if (sim.debt/STEP_SCALE>sample.debt) sample.debt=sim.debt/STEP_SCALE);
            bool menu=g->paused || g->map;
#ifdef PROFILE
            if (g->paused && (edge&PSP_CTRL_SELECT)) { quit=1; return; }
#endif
            if (g->paused && (edge&(PSP_CTRL_UP|PSP_CTRL_SQUARE|PSP_CTRL_TRIANGLE))) {
                menu_jump(g,edge);
                service_load(g);
                return;
            }
#ifdef EPISODE_FILMS
            unsigned before=g->stage;
#endif
            game_step(g,command);
#ifdef EPISODE_FILMS
            if (story_step(g,before,previous)) return;
#endif
            complete_tick(g,previous);
            if (menu!=(g->paused || g->map) || active_epoch!=resume_epoch) {
                if (active_epoch!=resume_epoch) resume_clock();
                else reset_input(true);
                return;
            }
        }
        // Service controls between catch-up batches. Skip the optional
        // presentation if another whole tick was already owed.
        // A sustained overload must still show progress. Leave remaining
        // debt on the clock for the next frame instead of discarding time.
        if (sim.debt<STEP_SCALE || ++batches>=MAX_BATCHES || quit) return;
        collect_controls();
    }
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

#if defined(CAPTURE) && !defined(BENCH)
static bool write_frame(FILE *file) {
    void *buf=NULL;
    int width=0,fmt=0;
    sceDisplayGetFrameBuf(&buf,&width,&fmt,PSP_DISPLAY_SETBUF_IMMEDIATE);
    return file && buf && fmt==PSP_DISPLAY_PIXEL_FORMAT_565 && width==STRIDE &&
        fwrite(buf,1,BUFFER,file)==BUFFER;
}
#endif

#ifdef GALLERY
#include "gallery.h"
#endif

// This view needs only the resident glyphs, even with an unreadable PSAR.
// A scripted run saves the exact diagnostic and exits without operator input.
static void startup_error(const char *reason) {
    sceGuStart(GU_DIRECT,list);
    sceGuClearColor(0xff16100c);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    used=ui_overflow=0;
    rect(35,57,410,154,dark);
    rect(35,57,4,154,gold);
    label(56,81,"COULD NOT START EPISODE",gold);
    label(56,115,reason,white);
    label(56,137,"CHECK MEMORY STICK AND EBOOT",white);
    label(56,178,"CROSS   EXIT",teal);
    flush_ui();
    sceGuFinish();
    sceGuSync(0,0);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
#ifdef CAPTURE
    FILE *error=fopen("ms0:/io-error.txt","w");
    if (error) { fprintf(error,"%s\n",reason); fclose(error); }
#ifndef BENCH
    capture("ms0:/io-error.raw");
#endif
#else
    bool released=false;
    while (!quit) {
        SceCtrlData pad;
        if (sceCtrlReadBufferPositive(&pad,1)<=0) break;
        if (!(pad.Buttons&PSP_CTRL_CROSS)) released=true;
        else if (released) break;
    }
#endif
}

#ifdef BENCH
static bool confirmed_run(const Game *g) {
    Record rec;
    Game reload;
    return g->pos.done && newest(slots,&episode,&rec)>=0 && rec.pos.done &&
        restore(&reload,&episode,&rec) && reload.pos.room==6 && reload.y< -5.9f &&
        reload.ammo==g->ammo && reload.reserve==g->reserve && save_confirmed==save_requested;
}
#endif

#ifdef STORY_TEST
#include "movie_test.h"
#endif

int main(int argc,char **argv) {
#ifdef PROFILE
    unsigned boot_start=now_us();
#endif
    int thread=sceKernelCreateThread("Exit thread",callbacks,0x11,4096,0,NULL);
    if (thread>=0) sceKernelStartThread(thread,0,NULL);
    scePowerSetClockFrequency(333,333,166);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    sceKernelDcacheWritebackAll();
    graphics();
    build_lens();
    if (!start_stream(argc?argv[0]:NULL)) {
        startup_error(boot_message);
        stop_stream(); sceGuTerm(); sceKernelExitGame(); return 1;
    }
    prepare_actor_bounds(&episode);
#ifdef GALLERY
    counts_file=fopen("ms0:/geometry.txt","w");
    gallery();
    if (counts_file) fclose(counts_file);
    stop_stream();
    sceGuTerm();
    sceKernelExitGame();
    return 0;
#endif
    Game g={0};
    place(&g,&episode,start);
#ifndef BENCH
    Record record;
#endif
    mixer.cursor=episode.samples*441;
#if defined(CAPTURE) && !defined(BENCH)
    soundtrack=fopen("ms0:/audio.s16le","wb");
    unsigned audio_start=0;
#endif
    bool sound_ok=sound_start();
    start_saves();
#ifdef BENCH
    unsigned frame=0, cleared=0;
#ifdef SOAK
    unsigned pass=1;
#endif
#elif defined(CAPTURE)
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
#else
    unsigned written=0;
    FILE *video=fopen("ms0:/inspection.bgr565","wb");
#endif
    FILE *trace=fopen("ms0:/fight.csv","w");
    if (trace) fprintf(trace,"frame,tick,stage,timer,grabs,escapes,taps,hp,enemy_hp,ammo,shots,assists,aim_ticks,clear,moving,player_x,player_z,enemy_x,enemy_z,partner_x,partner_z,jill_clip,enemy_clip,partner_clip,vblanks,command_cross,partner_recoil,swing_cue,close_hit\n");
    FILE *events=fopen("ms0:/events.csv","w");
    if (events) fprintf(events,"event,seconds,room,hp,enemy_hp,shots,hits,assists,damage_taken,ammo,reserve,grabs,escapes,taps\n");
#else
    bool restored=newest(slots,&episode,&record)>=0 && restore(&g,&episode,&record);
    (void)restored;
#endif
    if (!require_room(g.pos.room,-1,true)) {
        startup_error(boot_message);
        quit=1;
    }
#ifdef PROFILE
#ifdef BENCH
    const unsigned scripted=1;
#else
    const unsigned scripted=0;
#endif
    if (!quit) trace_open(&episode,scripted,now_us()-boot_start);
    if (!quit && (trace_fd<0 || trace_failed)) {
        startup_error("CANNOT CREATE PROFILE LOG");
        quit=1;
    }
#endif
#ifdef STORY_TEST
    if (!quit) story_test(&g,sound_ok,restored);
    quit=1;
#elif defined(EPISODE_FILMS)
    if (!quit && !restored) screen_movie(&g,intro_movie);
#endif
#ifndef CAPTURE
    reset_input(true);
    sim.debt=STEP_SCALE;
#endif
    unsigned tick=sceDisplayGetVcount();
    while (!quit) {
        MEASURE(if (trace_failed) { startup_error("PROFILE LOG FAILED"); quit=1; }
                trace_begin(loader,save_thread));
        if (quit) break;
        poll_saves(&g,false);
#ifdef SOAK
        if (cleared>12) {
            // A measured break between complete routes. Keep the same audio,
            // save, page and telemetry workers alive for the entire session.
            sample.flags2|=256;
            poll_saves(&g,true);
            if (!confirmed_run(&g) || !require_room(0,-1,true) || !place(&g,&episode,start)) {
                g.pos.done=0;
                quit=1;
                break;
            }
            frame=cleared=0;
            ++pass;
            reset_view();
        }
#endif
#ifndef CAPTURE
        live_update(&g);
        if (quit) break;
#else
        unsigned previous_tick=g.tick;
#ifndef BENCH
        unsigned before=g.stage, was_fade=g.fade;
#endif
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
        game_step(&g,controls);
        float seconds=(frame-1)/30.f;
#else
        if (frame==8 || frame==12) { controls.map=true; game_step(&g,controls); }
        else if (frame>15) { controls=replay(&g); game_step(&g,controls); }
        MEASURE(trace_command(controls); sample.sequence=frame;
                sample.ticks=frame==8 || frame==12 || frame>15);
#ifndef BENCH
        float seconds=((int)frame-5)/30.f;
#endif
#endif
        complete_tick(&g,previous_tick);
#endif
#ifndef CAPTURE
        if (loading.kind) draw_loading();
        else
#endif
            draw_game(&episode,&g,sound_ok && !audio_error);
        MEASURE(sample.ready_wall_us=now_us()-sample.begin_us);
        // Capture builds always present one simulation sample per frame.
        // Live play catches up using elapsed time, independent of this cap.
        do { sceDisplayWaitVblankStart(); } while (sceDisplayGetVcount()-tick<2);
        unsigned count=sceDisplayGetVcount();
#if defined(CAPTURE) || defined(PROFILE)
        unsigned vblanks=count-tick;
#endif
        tick=count;
        sceGuSwapBuffers();
        MEASURE(trace_present(&g,vblanks,tick,poses[0].clip|(poses[1].clip<<8)|(poses[2].clip<<16)));
#ifdef BENCH
        if (g.pos.done) ++cleared;
#ifdef SOAK
        if (cleared>12 && pass==5) quit=1;
#else
        if (cleared>12) quit=1;
#endif
        if (frame>4500 || g.stage==LOST || g.read_error) quit=1;
#elif defined(CAPTURE)
        if (g.read_error) {
            // Preserve one clear frame of the still playable source room.
            // An unattended replay must not retry a damaged archive forever.
            capture("ms0:/io-error.raw");
            FILE *error=fopen("ms0:/io-error.txt","w");
            if (error) {
                fprintf(error,"CROSSING CANCELLED room=%u ready=%d fade=%u ammo=%u save=%d\n",
                        g.pos.room,room_ready(&episode,g.pos.room),g.fade,g.ammo,g.save);
                fclose(error);
            }
            if (trace) fclose(trace);
            if (events) fclose(events);
#ifdef ENCOUNTER
            if (losing && failure) fclose(failure);
            if (losing && miss) fclose(miss);
#endif
            if (video) fclose(video);
            quit=1;
            break;
        }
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
#else
        if (g.stage==REVEAL) {
            if (!g.fight) audio_start=played;
            if (write_frame(video)) written++;
        }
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
        if (at_drain(&g) && !(captured&16384)) { event="inspect"; captured|=16384; }
        if (g.stage==REVEAL) {
            if (g.fight==23) event="call";
            if (g.fight==102) event="reply";
            if (g.fight==145) event="dim";
        }
        if (before!=g.stage) {
            if (g.stage==REVEAL) event="grate";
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
            if (video && fclose(video)!=0) written=0;
            capture("ms0:/end.raw");
            poll_saves(&g,true);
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
#else
                fprintf(out,"inspection_frames %u audio_start %u\n",written,audio_start);
#endif
                fclose(out);
            }
            quit=1;
        }
#endif
    }
    stop_saves(&g);
    stop_stream();
    if (sound_ok) sound_stop();
#if defined(CAPTURE) && !defined(BENCH)
    if (soundtrack) fclose(soundtrack);
#endif
#ifdef BENCH
    if (cleared<=12 || !confirmed_run(&g)) g.pos.done=0;
#ifdef SOAK
    if (pass!=5) g.pos.done=0;
#endif
#endif
    MEASURE(trace_close(g.pos.done,sound_ok && !audio_error));
    sceGuTerm();
    sceKernelExitGame();
    return 0;
}
