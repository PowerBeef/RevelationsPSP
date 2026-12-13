#include "../runtime/episode/route.h"
#include "../runtime/episode/save.h"
#include "../runtime/episode/audio.h"
#include <stdlib.h>
#include <assert.h>
#include "geometry.h"
#include "navigation.h"
#include "encounter.h"
#include "timing.h"
#include "stream.h"

static const char *const slots[2]={"build/test-episode-a.bin","build/test-episode-b.bin"};

static void walk(Game *g, const Pack *p, Point2 to) {
    for (int tick=0; tick<300; tick++) {
        float dx=to.x-g->pos.x,dz=to.z-g->pos.z;
        if (squared(dx,dz)<.012f) return;
        float diff=atan2f(dx,-dz)-g->pos.yaw;
        diff=atan2f(sinf(diff),cosf(diff));
        Vec before={g->pos.x,g->y,g->pos.z};
        advance(g,p,(Command){.horizontal=limit(diff/.081f,-1,1),.forward=fabsf(diff)<.12f,.run=true});
        check_step(p,before,g);
    }
    fprintf(stderr,"stuck in room %u at %.2f %.2f heading to %.2f %.2f\n",g->pos.room,
            g->pos.x,g->pos.z,to.x,to.z);
    abort();
}

static void through(Game *g, const Pack *p, unsigned dest) {
    advance(g,p,(Command){.use=true});
    assert(g->door);
    int saves=0;
    for (int j=0; j<24; j++) {
        advance(g,p,(Command){0});
        saves+=g->save;
    }
    assert(saves==1 && g->pos.room==dest && !g->fade);
    assert(commit(slots,p,g));
}

int main(void) {
    FILE *fp=fopen("build/Episode1/episode.bin","rb");
    assert(fp);
    long size;
    fseek(fp,0,SEEK_END);
    size=ftell(fp);
    rewind(fp);
    Pack *p=malloc(size);
    assert(p && fread(p,1,size,fp)==(size_t)size && p->size==size && !memcmp(p->magic,"EP16",4));
    fclose(fp);
    check_stream(p);
    check_walls(p);
    check_orbits(p);
    check_walkable(p);
    check_footing(p);
    check_combat_audio(p);
    unsigned total=0;
    const unsigned models[]={p->actor,p->partner,p->enemy};
    for (unsigned a=0;a<3;++a) {
        const Scene *actor=(const Scene *)(bytes(p)+models[a]);
        assert(actor->count);
        check_rig(p,models[a],a);
        if (a==0) {
            // US pl1010 body and hair. The first suit UV probes a row near
            // the bottom of the atlas, opposite the old incorrect mapping.
            const Batch *body=actor->batch;
            const float *uv=(const float *)(bytes(p)+body->vertices);
            assert(actor->count==22 && body->w==512 && body->h==512);
            for (int i=0;i<3;i++) assert(actor->batch[i].max_level&FAR_BODY);
            for (int i=13;i<20;i++) {
                assert(actor->batch[i].max_level&NEAR_BODY);
                assert(actor->batch[i].tex==body->tex);
            }
            assert(fabsf(uv[1]-.9563f)<.0001f);
            assert(!(body->max_level&256) && !(actor->batch[5].max_level&256));
            for (int i=6;i<=9;i++) assert(actor->batch[i].max_level&256);
            assert(actor->batch[5].tex!=actor->batch[6].tex);
        }
        unsigned worst=0;
        for (unsigned trial=0;trial<6;trial++) {
            unsigned variant=(HAND_FREE<<(trial%3))|(trial<3?FAR_BODY:NEAR_BODY);
            unsigned used=0,bodies=0;
            for (unsigned i=0;i<actor->count;i++) {
                const Batch *b=actor->batch+i;
                if (active_batch(b,variant)) {
                    used+=(b->nv+1)&~1u;
                    if (b->max_level&(FAR_BODY|NEAR_BODY)) ++bodies;
                }
            }
            used=(used+7)&~7u;
            assert(used==actor_slots(actor,variant));
            assert(bodies==(a==0?(trial<3?3u:7u):0));
            if (used>worst) worst=used;
        }
        if (a==2) assert(worst<=MAX_SHEEN);
        total+=worst;
    }
    assert(total<=MAX_SKIN);
    Game g;
    const Prop *props=(const Prop *)(bytes(p)+p->props);
    for (unsigned k=0;k<6;k++) {
        const Prop *leaf=props+k;
        assert(leaf->portal==k && leaf->count==1);
        float x=leaf->x+.65f*cosf(leaf->yaw),z=leaf->z-.65f*sinf(leaf->yaw);
        assert(squared(x-(doors[k*2].x+doors[k*2+1].x)*.5f,
                       z-(doors[k*2].z+doors[k*2+1].z)*.5f)<.15f*.15f);
    }
    assert(props[0].object==0x1000 && props[6].object==0x1600 && props[6].count==2);
    const Batch *chain=(const Batch *)(bytes(p)+props[6].offset);
    assert(chain->nv+chain[1].nv==1122 && chain->tex==chain[1].tex);
    check_chain(p,chain);
    assert(place(&g,p,doors[1].landing));
    advance(&g,p,(Command){.fire=true});
    assert(!g.unlocked && g.ammo==10);
    g.pos.yaw=0;
    g.ammo=1;
    advance(&g,p,(Command){.focus=true});
    assert(g.lock_focus && !g.unlocked);
    Game turned=g;
    advance(&turned,p,(Command){.focus=true,.reverse=true});
    assert(!turned.lock_focus && near_door(turned.pos)<0);
    advance(&turned,p,(Command){.focus=true,.reverse=true});
    assert(turned.lock_focus && near_door(turned.pos)==0);
    Game sight=g;
    const Rig *lead=rig_at(p,p->actor);
    assert(animate(&sight,lead,0).id==MOTION_BRACE);
    advance(&sight,p,(Command){.focus=true,.fire=true});
    assert(sight.fired && sight.unlocked && sight.lock_focus && !sight.ammo);
    assert(animate(&sight,lead,0).id==MOTION_FIRE);
    Camera close=camera(&sight,p,1.45f,0);
    assert(close.first_person && close.distance>1 && camera_clear(&sight,p,close.eye.x,close.eye.y,close.eye.z));
    advance(&sight,p,(Command){.map=true});
    for (int i=0;i<20;i++) advance(&sight,p,(Command){.fire=true});
    advance(&sight,p,(Command){.map=true});
    assert(sight.release==LOCK_FRAMES);
    for (unsigned i=1;i<=LOCK_FRAMES;i++) {
        advance(&sight,p,(Command){.fire=true,.focus=true});
        assert(!sight.fired && !sight.ammo && !sight.door && sight.release==LOCK_FRAMES-i);
        assert(sight.lock_focus==(i<LOCK_FRAMES));
        assert(animate(&sight,lead,0).id==(i<SHOT_TICKS?MOTION_FIRE:i<LOCK_FRAMES?MOTION_BRACE:MOTION_IDLE));
    }
    advance(&sight,p,(Command){.focus=true,.use=true});
    assert(sight.door && !sight.lock_focus);
    advance(&g,p,(Command){.fire=true,.use=true});
    assert(g.release==LOCK_FRAMES && !g.ammo && g.fired && !g.door && !g.lock_focus);
    advance(&g,p,(Command){.fire=true});
    assert(!g.fired && !g.ammo && g.release==LOCK_FRAMES-1);
    advance(&g,p,(Command){.use=true});
    assert(g.door && g.fade==24);
    // A quick shot followed by opening the hatch advances recoil even
    // while traversal freezes the movement clock.
    ActorPose recoil={0};
    unsigned stopped=g.tick;
    while (g.release>LOCK_FRAMES-SHOT_TICKS) {
        evaluate_pose(&recoil,&g,p,0);
        Matrix expected[MAX_BONES];
        palette(p,lead,animate(&g,lead,0),expected);
        assert(g.tick==stopped && !memcmp(expected,recoil.current,lead->bones*sizeof(Matrix)));
        advance(&g,p,(Command){0});
    }
    assert(place(&g,p,start) && g.y< -1.9f);
    advance(&g,p,(Command){.map=true});
    advance(&g,p,(Command){.forward=1});
    assert(g.map && g.pos.z==start.z);
    advance(&g,p,(Command){.map=true});
    advance(&g,p,(Command){.reverse=true});
    assert(fabsf(g.pos.yaw-pi/2)<.001f);
    assert(place(&g,p,start));
    advance(&g,p,(Command){.horizontal=1,.strafe=true});
    assert(g.pos.z<start.z && g.pos.yaw==start.yaw);
    assert(place(&g,p,start));
    advance(&g,p,(Command){.pause=true});
    advance(&g,p,(Command){.forward=1});
    assert(g.pos.z==start.z);
    advance(&g,p,(Command){.pause=true});
    walk(&g,p,deck_path[1]);
    walk(&g,p,deck_path[2]);
    for (int i=0;i<160;i++) advance(&g,p,(Command){.forward=1,.run=true});
    assert(g.pos.z>170 && g.pos.z<171 && fabsf(g.y)<.01f);
    assert(place(&g,p,start));
    for (unsigned i=0;i<7;i++) {
        Route route=routes[i];
        for (unsigned j=1;j<route.count;j++) walk(&g,p,route.points[j]);
        if (i==0) {
            advance(&g,p,(Command){.use=true});
            assert(!g.door && !g.unlocked);
            advance(&g,p,(Command){.use=true,.fire=true});
            assert(g.fired && g.unlocked && g.ammo==9 && !g.door);
        }
        if (i<6) through(&g,p,i+1);
        assert(g.unlocked && g.ammo==9 && g.reserve==15);
    }
    for (int i=0;i<120;++i) advance(&g,p,(Command){0});
    assert(squared(g.parker.x-lookout.x,g.parker.z-lookout.z)<.01f);
    assert(at_drain(&g) && squared(g.parker.x-g.pos.x,g.parker.z-g.pos.z)>1);
    advance(&g,p,(Command){.use=true});
    assert(g.stage==REVEAL && !g.save);
    Sounds lines={0};
    unsigned calls=0;
    CameraTrack scene_track={0};
    for (unsigned i=0;i<REVEAL_TICKS;i++) {
        assert(g.stage==REVEAL && g.timer==REVEAL_TICKS-i && g.fight==i && !g.save);
        assert(!g.shots && !g.assists && !g.damaged && g.ammo==9 && g.reserve==15);
        Camera shot=camera_tick(&scene_track,&g,p,1.5f,0);
        assert(shot.first_person && shot.eye.y-shot.focus.y>1.5f);
        assert(squared(shot.focus.x-drain.x,shot.focus.z-drain.z-.6f)<.01f);
        if (i==DRAIN_CALL || i==DRAIN_ANSWER) {
            advance(&g,p,(Command){.pause=true});
            advance(&g,p,(Command){.use=true,.fire=true});
            assert(g.fight==i && g.paused);
            advance(&g,p,(Command){.pause=true});
        }
        unsigned before=lines.cue[VOICE];
        combat_audio(&lines,&g);
        if (before!=lines.cue[VOICE]) {
            assert(i==(calls?DRAIN_ANSWER:DRAIN_CALL));
            assert((lines.cue[VOICE]&255)==(calls?SOUND_REPLY:SOUND_INSPECT));
            assert(inspection_line(i)==(int)calls);
            calls++;
        }
        advance(&g,p,(Command){.use=true,.fire=true,.forward=1});
    }
    assert(calls==2 && inspection_line(DRAIN_BLACK)==-1);
    assert(!camera_tick(&scene_track,&g,p,1.5f,1.7f).first_person);
    assert(g.stage==PURSUE && g.save && commit(slots,p,&g));
    Record checkpoint;
    assert(newest(slots,p,&checkpoint)>=0 && checkpoint.battle);
    Game fight=g;
    advance(&g,p,(Command){.reverse=true,.fire=true});
    assert(g.shots==1 && !g.hits);
    advance(&g,p,(Command){.pause=true});
    advance(&g,p,(Command){.fire=true});
    assert(g.fight==REVEAL_TICKS+1 && g.shots==1);
    advance(&g,p,(Command){.pause=true});
    assert(restore(&g,p,&checkpoint) && g.stage==PURSUE && g.ammo==9 && g.reserve==15);
    check_escapes(p,g);
    check_timing(p,g);
    check_fixed_combat(p,g);
    check_partner(p,g);
    g=fight;
    check_replay(p,&g);
    assert(commit(slots,p,&g));
    Record last;
    int slot=newest(slots,p,&last);
    assert(slot>=0 && last.pos.done && restore(&g,p,&last) && g.stage==CLEAR && g.ammo<9);
    fp=fopen(slots[slot],"wb");
    assert(fp);
    fwrite(&last,1,7,fp);
    fclose(fp);
    assert(newest(slots,p,&last)==1-slot && last.pos.room==6 && !last.pos.done);
    assert(last.battle && restore(&g,p,&last) && g.stage==PURSUE && g.ammo==9);
    assert(place(&g,p,doors[10].landing));
    advance(&g,p,(Command){.reverse=true});
    through(&g,p,5);
    for (int room=5;room>=1;room--) {
        Route route=routes[room];
        for (int i=route.count-2;i>=0;--i) walk(&g,p,route.points[i]);
        // Align with the door normal independently of the last segment.
        const Door *door=&doors[2*room-1];
        g.pos.yaw=atan2f(door->x-g.pos.x,g.pos.z-door->z);
        through(&g,p,room-1);
    }
    assert(!commit(slots,p,&(Game){.pos.room=99}));
    assert(!commit(slots,p,&(Game){.pos.x=NAN}));
    assert(g.unlocked);
    Record legacy={.magic=0x31564552,.version=1,.generation=80,.pos=doors[10].landing};
    uint32_t old=checksum(&legacy,32);
    fp=fopen(slots[slot],"wb");
    assert(fp && fwrite(&legacy,1,32,fp)==32 && fwrite(&old,1,4,fp)==4 && !fclose(fp));
    assert(read_record(slots[slot],p,&last) && restore(&g,p,&last));
    assert(g.stage==QUIET && g.ammo==10 && g.reserve==15 && g.unlocked);
    Mixer m={.cursor=p->samples*441};
    Sounds fx={.burst=1,.alarm=1,.step=1,.door=1,.saved=1};
    int16_t samples[2048];
    long power=0;
    for (int i=0;i<90;i++) {
        mix(&m,&fx,p,samples,1024);
        for (int k=0;k<2048;k++) power+=abs(samples[k]);
    }
    assert(power>100000 && m.cursor/441>=p->samples && !m.tone && !m.age);
    printf("Episode 1 route, battle, AI, retry, stairs, collisions, round trip, save recovery and audio passed\n");
    free(p);
}
