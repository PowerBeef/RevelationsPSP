#pragma once
// Fast visual fixtures only. No frame timings, no saves and no personal profile.
static bool continuous;
static FILE *counts_file;
static unsigned source_triangles(const Scene *s,bool allow_sky) {
    unsigned n=0;
    for (unsigned i=0;i<s->count;i++) {
        const Batch *b=s->batch+i;
        if (allow_sky || !(b->max_level&WORLD_SKY)) n+=b->ni/3;
    }
    return n;
}
static void pose_view(Game *g,const char *name,const Camera *angle) {
    char path[64];
    snprintf(path,sizeof path,"ms0:/%s.raw",name);
    if (!require_room(g->pos.room,-1,true)) return;
    if (g->fade>12 && !require_room(doors[g->target].landing.room,g->pos.room,true)) return;
    if (!continuous) reset_view();
    pose_tick(&episode,g);
    if (angle) camera_track.view=*angle;
    draw_game(&episode,g,true);
    unsigned total=source_triangles(area(&episode,g->pos.room),true);
    if (g->fade>12 && g->fade<24)
        total+=source_triangles(area(&episode,doors[g->target].landing.room),false);
    if (counts_file)
        fprintf(counts_file,"%s %u %u %u %u\n",name,total,submitted,patches.replaced,patches.emitted/3);
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
    capture(path);
}

static void still(Game *g,const char *name) { pose_view(g,name,NULL); }

// A cold dining-room boot can bind the lead's texture differently from
// a deck boot. Compare identical galley poses after each first scene.
static void suit_views(int entry) {
    Game g;
    if (entry!='D' && entry!='R') return;
    if (!place(&g,&episode,entry=='D'?start:doors[11].landing)) return;
    still(&g,"entry");
    if (!place(&g,&episode,doors[10].landing)) return;
    reset_view();
    continuous=true;
    for (int t=0;t<=66;t++) {
        advance(&g,&episode,(Command){.forward=t>=40 && t<62});
        if (t==26) still(&g,"stand");
        else if (t==56) still(&g,"walking");
        else if (t==66) still(&g,"settled");
        else pose_tick(&episode,&g);
    }
}

static void gallery(void) {
    FILE *probe=fopen("ms0:/suit.mode","r");
    if (probe) {
        int entry=fgetc(probe);
        fclose(probe);
        suit_views(entry);
        return;
    }
    Game g;
    if (!place(&g,&episode,start)) return;
    still(&g,"deck");
    // A separate inspection camera shows face, collar, hair and shoulder
    // seams normally hidden by the over-the-shoulder camera.
    Vec head={g.pos.x,g.y+1.49f,g.pos.z};
    float s=sinf(g.pos.yaw),c=cosf(g.pos.yaw);
    Camera portrait={{head.x+.62f*s+.26f*c,head.y+.04f,head.z-.62f*c+.26f*s},
                     head,{0,1,0},0,.67f,false};
    pose_view(&g,"portrait",&portrait);
    g.paused=true;
    still(&g,"pause");
    g.paused=false;
    g.map=true;
    still(&g,"map");
    g.map=false;
    const Command gaits[]={{.forward=1},{.forward=1,.run=true},{.forward=-1},
                           {.strafe=true,.horizontal=-1},{.strafe=true,.horizontal=1}};
    const char *const foot[]={"walk","run","back","sidestepL","sidestepR"};
    for (unsigned i=0;i<sizeof gaits/sizeof *gaits;i++) {
        if (!place(&g,&episode,start)) return;
        for (int k=0;k<5;k++) advance(&g,&episode,gaits[i]);
        still(&g,foot[i]);
    }
    for (unsigned i=0;i<DOOR_COUNT;i++) {
        if (!place(&g,&episode,doors[i^1].landing)) return;
        float angle=atan2f(doors[i].x-g.pos.x,g.pos.z-doors[i].z);
        g.pos.yaw=angle;
        char name[24];
        snprintf(name,sizeof name,"portal%02u",i);
        still(&g,name);
        if (i) continue;
        g.pos.yaw=angle-.48f;
        still(&g,"left");
        g.pos.yaw=angle+.48f;
        still(&g,"right");
        g.pos.yaw=angle;
        advance(&g,&episode,(Command){.focus=true});
        still(&g,"focus");
        Game focused=g;
        advance(&focused,&episode,(Command){.focus=true,.fire=true});
        still(&focused,"impact");
        for (int j=1;j<=32;j++) {
            advance(&focused,&episode,(Command){.focus=true});
            if (j==4) still(&focused,"recoil");
            if (j==9) still(&focused,"links");
            if (j==15) still(&focused,"slump");
            if (j==32) still(&focused,"openable");
        }
        advance(&g,&episode,(Command){.fire=true});
        Game door=g;
        for (int j=0;j<LOCK_FRAMES+2;j++) {
            advance(&g,&episode,(Command){0});
            if (j==5) still(&g,"drop");
            if (j==12) still(&g,"swing");
            if (j==19) still(&g,"land");
            if (j==30) still(&g,"settle");
            if (j==39) still(&g,"floor");
            if (j==41) still(&g,"released");
        }
        g=door;
        advance(&g,&episode,(Command){.use=true});
        for (int j=0;j<6;j++) advance(&g,&episode,(Command){0});
        still(&g,"opening");
    }
    // Inspect the shared rotors at two angular rates with a fixed camera.
    // These are diagnostic views and do not move any progression trigger.
    if (!place(&g,&episode,doors[0].landing)) return;
    Camera fan_view={{4.91f,2.64f,157.76f},{4.88f,2.69f,155.40f},{0,1,0},0,0,false};
    unsigned phase[]={0,3,13,238,239,240};
    for (unsigned i=0;i<sizeof phase/sizeof *phase;i++) {
        char name[24];
        g.tick=phase[i];
        snprintf(name,sizeof name,"fan%03u",g.tick);
        pose_view(&g,name,&fan_view);
    }
    for (unsigned j=1;j<routes[4].count;j++) {
        Point2 a=lower_path[j-1],b=lower_path[j];
        if (!place(&g,&episode,(Progress){a.x,a.z,atan2f(b.x-a.x,a.z-b.z),4,0})) return;
        char name[24];
        snprintf(name,sizeof name,"bend%02u",j);
        still(&g,name);
    }
    // Same input commands as the full replay, including the map test. Also
    // turn in place at the high-risk shaft views without changing its path.
    if (!place(&g,&episode,start)) return;
    continuous=true;
    reset_view();
    const unsigned keyframes[]={460,858,1224,1481,1751,1802,1961,1967,2334,2563};
    static const struct { unsigned frame; const char *name; } marks[]={
        {5,"intro"},{43,"rail"},{84,"stairs"},{151,"crates"},{464,"lock"},
        {496,"landing"},{535,"fabric"},{570,"nearFan"},{612,"rowFans"},
        {692,"passage"},{969,"store"},{1200,"lower"},{2002,"dining"},
        {2406,"zoneBefore"},{2422,"zoneEdge"},{2436,"zoneAfter"},{2490,"galley"}};
    unsigned next=0,check=0;
    for (unsigned frame=1;frame<=keyframes[sizeof keyframes/sizeof *keyframes-1];frame++) {
        if (frame==8 || frame==12) advance(&g,&episode,(Command){.map=true});
        else if (frame>15) advance(&g,&episode,replay(&g));
        pose_tick(&episode,&g);
        if (check<sizeof marks/sizeof *marks && frame==marks[check].frame) {
            Game fixture=g;
            if (g.pos.room && g.tick-g.arrived<55) fixture.saved=36;
            still(&fixture,marks[check++].name);
        }
        // Before distance culling, frames 1177..1240 exceeded 25k triangles.
        // Cover that entire approach except the fully black midpoint.
        bool marker=frame==keyframes[next];
        bool hatch=frame>=456 && frame<=478 && (frame==464 || frame==470 || frame%3==0);
        if (!marker && !hatch && (frame<1177 || frame>1240 || frame==1188)) continue;
        char name[24];
        snprintf(name,sizeof name,"route%04u",frame);
        still(&g,name);
        if (marker && g.pos.room==4) {
            Game turn=g;
            turn.pos.yaw+=pi;
            snprintf(name,sizeof name,"reverse%04u",frame);
            CameraTrack forward=camera_track;
            still(&turn,name);
            camera_track=forward;
        }
        if (marker) next++;
    }
    // Watch the same grate at the prompt, on the two spoken lines and
    // through the fade. Reach it with the normal interaction command.
    if (!place(&g,&episode,(Progress){-2.17f,137.05f,pi,6,0})) return;
    g.parker=(Agent){lookout.x,lookout.z,g.y,pi*.5f,0,false};
    g.tick=160;
    reset_view();
    still(&g,"checkDrain");
    advance(&g,&episode,(Command){.use=true});
    if (g.stage!=REVEAL) return;
    still(&g,"grate");
    for (unsigned t=1;t<=145;t++) {
        advance(&g,&episode,(Command){0});
        pose_tick(&episode,&g);
        if (t==23) still(&g,"call");
        if (t==102) still(&g,"reply");
        if (t==145) still(&g,"dim");
    }
    if (!resume_fight(&g,&episode,(Progress){-2.17f,137.05f,0,6,0},6,15)) return;
    reset_view();
    for (int i=0;i<1800 && !g.pos.done;i++) {
        unsigned before=g.stage;
        advance(&g,&episode,encounter_input(&g));
        pose_tick(&episode,&g);
        // Consecutive views catch depth ties that a few shot markers miss.
        if (i<54) {
            char aim[16];
            snprintf(aim,sizeof aim,"aim%02d",i);
            still(&g,aim);
        }
        if (g.stage!=before) {
            if (g.stage==CATCHING && g.grab_no==2) still(&g,"attack");
            if (g.stage==GRABBED)
                still(&g,g.grab_no==1?"prompt1":g.grab_no==2?"damage":"prompt3");
            if (g.stage==RELEASING)
                still(&g,g.escapes==1?"release1":g.escapes==2?"escape":"release3");
            if (g.stage==FALL) still(&g,"defeat");
        }
        if (g.stage==GRABBED && g.grab_no==3 && g.timer==GRAB_TICKS-144) still(&g,"late");
        if (g.escapes==2 && g.kicked) still(&g,"kick");
        if (g.shots==2 && g.fired) still(&g,"fire2");
        if (g.shots==3 && g.fired) still(&g,"fire3");
        if (g.shots==1 && g.fired) still(&g,"first");
        if (g.stage==GRABBED && g.grab_no==2 && g.timer==GRAB_TICKS-48) still(&g,"grip");
        if (g.stage==CLEAR) still(&g,"clear");
    }
#ifdef CHECK_SURFACES
    FILE *ids=fopen("ms0:/surfaces.txt","w");
    if (ids) {
        if (!coverage_error) for (unsigned i=0;i<geometry_count;i++)
            fprintf(ids,"%u %u\n",labels[i][0],geometry_ids[i]);
        fclose(ids);
    }
#endif
#ifdef CHECK_SKIN
    FILE *out=fopen("ms0:/skin.txt","w");
    if (out) {
        fprintf(out,"%u %.9f\n",checked_positions,max_pose_error);
        fclose(out);
    }
#endif
}
