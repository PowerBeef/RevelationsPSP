#include "../runtime/episode/route.h"
#include "../runtime/episode/save.h"
#include "../runtime/episode/audio.h"
#include <stdlib.h>
#include <assert.h>
#include "geometry.h"
#include "encounter.h"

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
    assert(p && fread(p,1,size,fp)==(size_t)size && p->size==size && !memcmp(p->magic,"EP04",4));
    fclose(fp);
    check_walls(p);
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
            assert(actor->count==15 && body->w==512 && body->h==512);
            assert(fabsf(uv[1]-.9563f)<.0001f);
            assert(!(body->max_level&256) && !(actor->batch[5].max_level&256));
            for (int i=6;i<=9;i++) assert(actor->batch[i].max_level&256);
            assert(actor->batch[5].tex!=actor->batch[6].tex);
        }
        unsigned worst=0;
        for (unsigned variant=HAND_FREE;variant<=HAND_CLOSE;variant*=2) {
            unsigned used=0;
            for (unsigned i=0;i<actor->count;i++) {
                const Batch *b=actor->batch+i;
                if (active_batch(b,variant)) used+=(b->nv+1)&~1u;
            }
            if (used>worst) worst=used;
        }
        total+=worst;
    }
    assert(total<=MAX_SKIN);
    Game g;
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
    for (int i=0;i<REVEAL_TICKS;i++) advance(&g,p,(Command){0});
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
