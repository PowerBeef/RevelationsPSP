#pragma once
#include "../runtime/episode/step.h"

static void check_fixed_combat(const Pack *p, Game start_state) {
    // A true release between 30 Hz samples may produce adjacent rising edges.
    Game fast=prompt(p,start_state);
    for (unsigned k=0;k<5;k++) advance(&fast,p,(Command){.edge_input=true,.use=true});
    assert(fast.taps==5);
    enum { LIMIT=2000 };
    static unsigned hashes[LIMIT];
    unsigned length=0;
    for (unsigned run=0;run<12;run++) {
        unsigned hz=(unsigned[]){20,30,60}[run%3];
        unsigned stall=(unsigned[]){0,50000,100000,250000}[run/3];
        FixedClock c={0};
        ActorPose pose[3]={0};
        CameraTrack track={0};
        Game g=start_state;
        Sounds sounds={0};
        unsigned n=0;
        for (unsigned frame=1;!g.pos.done && frame<hz*70;frame++) {
            unsigned now=(uint64_t)frame*1000000/hz+(frame>=4*hz?stall:0);
            unsigned count;
            while (!g.pos.done && (count=clock_add(&c,now))) {
                while (count-- && !g.pos.done) {
                    clock_step(&c);
                    Command command=encounter_input(&g);
                    advance(&g,p,command);
                    combat_audio(&sounds,&g);
                    unsigned state[]={g.tick,g.fight,g.stage,g.timer,g.hp,g.life,g.ammo,g.reserve,
                        g.taps,g.escapes,g.grab_no,g.shots,g.hits,g.assists,g.close_hit,g.kicked,
                        g.save,g.fired,g.assisted,g.blows,g.damaged,g.partner_clear,g.partner_aim,
                        sounds.cue[0],sounds.cue[1],sounds.cue[2],sounds.cue[3],sounds.cue[4]};
                    float roots[]={g.pos.x,g.pos.z,g.pos.yaw,g.parker.x,g.parker.z,g.ooze.x,g.ooze.z};
                    unsigned hash=checksum(state,sizeof state)^checksum(roots,sizeof roots);
                    for (unsigned role=0;role<3;role++) {
                        evaluate_pose(&pose[role],&g,p,role);
                        unsigned first=checksum(pose[role].current,sizeof pose[role].current);
                        if (frame%2==0) evaluate_pose(&pose[role],&g,p,role);
                        assert(checksum(pose[role].current,sizeof pose[role].current)==first);
                        hash=hash*16777619u^first;
                    }
                    const Rig *j=rig_at(p,p->actor),*e=rig_at(p,p->enemy);
                    float head=transformed(pose[0].current+j->head,j->head_bind).y;
                    float foe=transformed(pose[2].current+e->head,e->head_bind).y;
                    Camera view=camera_tick(&track,&g,p,head,foe);
                    Camera duplicate=camera_tick(&track,&g,p,head,foe);
                    assert(!memcmp(&view.eye,&duplicate.eye,sizeof(Vec)));
                    hash=hash*16777619u^checksum(&view.eye,sizeof(Vec))^checksum(&view.focus,sizeof(Vec));
                    assert(n<LIMIT);
                    if (!run) hashes[n]=hash;
                    else assert(hashes[n]==hash);
                    ++n;
                }
            }
        }
        assert(g.pos.done && g.escapes==3);
        if (!run) length=n;
        else assert(n==length);
    }
    printf("Identical actions, cues, roots, poses and views on %u ticks across 12 timing schedules\n",length);
}
