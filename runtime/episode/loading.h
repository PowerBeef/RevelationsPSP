#pragma once
// A seek can outlast the hatch fade or replace every cached room during a
// pause-menu jump. No scene pointers may be submitted while that is possible.
enum { NO_LOAD, HATCH_WAIT, SLOT_WAIT, ROOM_WAIT, ROLLBACK_WAIT };
static struct {
    Game target;
    unsigned kind,phase;
} loading;

static void menu_jump(Game *g,unsigned buttons) {
    loading.kind=ROOM_WAIT;
    loading.phase=0;
    failed_room=-1; // A new explicit request may retry a failed page.
    if (buttons&PSP_CTRL_UP) place(&loading.target,&episode,doors[10].landing);
    else if (buttons&PSP_CTRL_TRIANGLE) place(&loading.target,&episode,start);
    else {
        loading.kind=SLOT_WAIT;
        request_slot(g);
    }
}

static void service_load(Game *g) {
    unsigned old_tick=g->tick;
    bool hatch=loading.kind==HATCH_WAIT;
    MEASURE(sample.flags2|=hatch?1:4; sample.ticks=0; sample.sequence=pads.sequence);
    if (loading.kind==SLOT_WAIT) {
        if (reading_slot) return;
        if (slot_ok && restore(&loading.target,&episode,&requested_slot)) loading.kind=ROOM_WAIT;
        else {
            g->paused=false;
            g->failed=100;
            loading.kind=NO_LOAD;
        }
    }
    if (loading.kind) {
        unsigned room=hatch?doors[g->target].landing.room:
                      loading.kind==ROOM_WAIT?loading.target.pos.room:g->pos.room;
        if (require_room(room,hatch?(int)g->pos.room:-1,false)) {
            if (hatch) {
                MEASURE(sample.ticks=1);
                advance(g,&episode,(Command){0});
            } else if (loading.kind==ROOM_WAIT) {
                *g=loading.target;
                reset_view();
            } else {
                g->paused=false;
                g->read_error=120;
            }
        } else if (failed_room==(int)room && !waiting_page) {
            MEASURE(sample.flags2|=8);
            if (hatch) cancel_crossing(g);
            else if (loading.kind==ROLLBACK_WAIT) {
                startup_error(boot_message);
                quit=1;
                return;
            } else {
                // The prior state remains intact. Reload any of its evicted
                // resources before allowing the renderer to see it again.
                loading.kind=ROLLBACK_WAIT;
                failed_room=-1;
                return;
            }
        } else return;
        loading.kind=NO_LOAD;
    }
    complete_tick(g,old_tick);
    reset_input(!hatch);
}

static void draw_loading(void) {
    sceGuStart(GU_DIRECT,list);
    stream_fence();
    sceGuClearColor(0xff16100c);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    used=ui_overflow=0;
    unsigned phase=loading.phase++%76;
    rect(154,145,172,2,0xff373937);
    rect(154+4*(phase>38?76-phase:phase),145,20,2,teal);
    if (loading.kind==SLOT_WAIT) label(168,119,"LOADING CHECKPOINT",white);
    else if (loading.kind==ROLLBACK_WAIT) label(184,119,"RESTORING ROOM",gold);
    else label(192,119,"LOADING ROOM",white);
    flush_ui();
    MEASURE(sample.ui_vertices=used; sample.ui_limit=sizeof ui/sizeof ui[0];
            if (ui_overflow) sample.errors|=32);
    finish_scene();
    MEASURE(sample.hud_us=trace_lap());
    sceGuSync(0,0);
    MEASURE(sample.fence_us=trace_lap());
}
