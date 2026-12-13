#pragma once
// Isolated PPSSPP build. Use the live decoder, control edges, transitions,
// normal room renderer and real saves. No test code runs in the playable PBP.
#include "replay.h"
static unsigned test_mode,trial,pause_phase,pause_time,still_index;
static const unsigned probes[][3]={
    {231,1430,2960},{120,502,1690},{60,214,411},
    {129,2450,4920},{45,900,1660},{71,720,1330}
};

static void begin_trial(unsigned number) {
    trial=number;
    pause_phase=still_index=0;
}
static unsigned test_buttons(unsigned tick,bool paused) {
    if (trial==7 && tick>=9) { ++resume_epoch; return 0; }
    if (trial==6 || (trial==0 && test_mode==1)) {
        if (tick>=9 && !pause_phase) {
            pause_phase=1;
            pause_time=sceKernelGetSystemTimeLow();
            return PSP_CTRL_START;
        }
        if (pause_phase==1 && paused && sceKernelGetSystemTimeLow()-pause_time>250000) {
            pause_phase=2;
            return PSP_CTRL_START;
        }
    }
    if ((test_mode==1 || trial==6) && tick>=36) return PSP_CTRL_CROSS;
    return 0;
}

static void sample_picture(unsigned tick) {
    if (trial>5 || still_index>=3) return;
    unsigned target=test_mode==1?27:probes[trial][still_index];
    if (tick<target || (test_mode==1 && still_index)) return;
    char path[72];
    snprintf(path,sizeof path,"ms0:/scene-%u-%u-%u.raw",trial,still_index++,tick);
    capture(path);
}

static void report_film(FILE *report,const Game *g) {
    FilmStats *s=&film_stats;
    fprintf(report,"%u,%u,%d,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",
            trial,s->result,s->error,s->ticks,s->samples,s->displayed,s->skipped,s->decoded,
            s->late,s->paused,s->elapsed,s->free_start,s->free_low,s->free_end,
            g->pos.room,g->stage,g->ammo,g->pos.done,s->audio_crc,s->lag,s->early);
    fflush(report);
}

static bool check_return(Game *g,bool sound_ok) {
    if (!room_ready(&episode,g->pos.room) || !sound_ok || audio_error || sim.debt) return false;
    pose_tick(&episode,g);
    draw_game(&episode,g,true);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
    char path[72];
    snprintf(path,sizeof path,"ms0:/return-%u.raw",trial);
    capture(path);
    return !ui_overflow && !skin_stats.faults;
}

static void story_test(Game *g,bool sound_ok,bool restored) {
    FILE *mode=fopen("ms0:/story.mode","r");
    if (!mode) return;
    test_mode=fgetc(mode)-'0';
    fclose(mode);
    if (test_mode==3) {
        reset_input(true);
        begin_trial(10);
        if (restored && g->pos.done && g->pos.room==6 && check_return(g,sound_ok)) {
            FILE *out=fopen("ms0:/cold.txt","w");
            if (out) { fprintf(out,"%u %u %u\n",g->pos.done,g->ammo,g->reserve); fclose(out); }
        }
        return;
    }
    if (restored || (test_mode!=1 && test_mode!=2)) return;
    FILE *out=fopen("ms0:/story.csv","w");
    if (!out) return;
    fputs("case,result,error,ticks,samples,frames,drops,jpegs,starved,pauses,elapsed_us,"
          "free_before,free_min,free_after,room,stage,ammo,done,crc,lag,early\n",out);
    reset_input(true);
    begin_trial(0);
    screen_movie(g,intro_movie);
    report_film(out,g);
    if (quit || !check_return(g,sound_ok)) goto end;
    if (!require_room(6,-1,true) || !place(g,&episode,(Progress){-2.17f,137.05f,pi,6,0})) goto end;
    g->ammo=6;
    g->reserve=15;
    reset_view();
    begin_trial(1);
    game_step(g,(Command){.use=true});
    if (g->stage!=REVEAL) goto end;
    Record saved;
    Game copy;
    for (unsigned i=0;!quit && i<2100 && !g->pos.done;i++) {
        unsigned before=g->stage,previous=g->tick;
        game_step(g,encounter_input(g));
        if (!story_step(g,before,previous)) {
            complete_tick(g,previous);
            continue;
        }
        report_film(out,g);
        poll_saves(g,true);
        if (newest(slots,&episode,&saved)<0 || !restore(&copy,&episode,&saved) ||
            copy.pos.room!=6 || copy.ammo!=g->ammo || copy.reserve!=g->reserve ||
            copy.pos.done!=g->pos.done || (!g->pos.done && copy.stage!=PURSUE) ||
            !check_return(g,sound_ok)) goto end;
        begin_trial(2);
    }
    if (!g->pos.done || quit) goto end;
    const Movie cases[]={
        {"LONG.RVM","32_090_0"},{"COMMON.RVM","72_090_0"},{"RECAP.RVM","c1_010_0"},
        {"GALLEY.RVM","11_088_0"},{"INTRO.RVM","11_010_0"},{"ABSENT.RVM","11_090_0"},
        {"BAD.RVM","11_010_0"}
    };
    for (unsigned i=0;!quit && i<sizeof cases/sizeof cases[0];i++) {
        begin_trial(i+3);
        unsigned tick=g->tick;
        screen_movie(g,cases[i]);
        report_film(out,g);
        if (g->tick!=tick || !check_return(g,sound_ok)) goto end;
    }
end:
    fclose(out);
}
