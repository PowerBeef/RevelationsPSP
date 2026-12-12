#pragma once
#include "../runtime/episode/animation.h"
#include "../runtime/episode/replay.h"
#include "../runtime/episode/camera.h"

static void check_combat_audio(const Pack *p) {
    assert(p->effects && p->effects+SOUND_COUNT*sizeof(Clip)<=p->size);
    const Clip *clips=(const Clip *)(bytes(p)+p->effects);
    int16_t dry[2048],wet[2048];
    for (int i=0;i<SOUND_COUNT;i++) {
        const Clip *c=clips+i;
        assert(c->step>=5900 && c->step<=65536 && c->count && c->count<65535);
        assert(!(c->data&1) && c->data+c->count*sizeof(int16_t)<=p->size);
        Mixer a={.cursor=p->samples*441},b=a;
        Sounds fx={0},plain={0};
        trigger(&fx,FOE,i);
        unsigned changed=0;
        for (unsigned j=0;j<720 && b.voices[FOE].position!=UINT32_MAX;j++) {
            mix(&a,&plain,p,dry,1024);
            mix(&b,&fx,p,wet,1024);
            for (int n=0;n<2048;n+=2) {
                assert(wet[n]==wet[n+1]);
                changed+=(dry[n]!=wet[n]);
            }
        }
        assert(changed>100 && b.voices[FOE].position==UINT32_MAX);
    }
    Mixer mixdown={.cursor=p->samples*441};
    Sounds fx={0};
    combat_audio(&fx,&(Game){.fired=true,.assisted=true});
    mix(&mixdown,&fx,p,wet,64);
    unsigned step=clips[SOUND_SHOT].step;
    assert(mixdown.voices[JILL].position==64*step && mixdown.voices[PARKER].position==64*step);
    combat_audio(&fx,&(Game){.fired=true});
    mix(&mixdown,&fx,p,wet,64);
    assert(mixdown.voices[JILL].position==64*step && mixdown.voices[PARKER].position==128*step);
    combat_audio(&fx,&(Game){.stage=GRABBED,.damaged=true,.blows=1});
    assert((fx.cue[VOICE]&255)==SOUND_PAIN_ALT && (fx.cue[IMPACT]&255)==SOUND_BITE);
    combat_audio(&fx,&(Game){.stage=RELEASING,.timer=BREAK_TICKS-25});
    assert((fx.cue[VOICE]&255)==SOUND_EFFORT);
    combat_audio(&fx,&(Game){.kicked=true});
    assert((fx.cue[IMPACT]&255)==SOUND_KICK);
    combat_audio(&fx,&(Game){.blade=BLADE_TICKS-BLADE_CUE});
    assert((fx.cue[JILL]&255)==SOUND_SWING);
    fx.muted=1;
    Mixer frozen=mixdown;
    mix(&mixdown,&fx,p,wet,1024);
    assert(!memcmp(&frozen,&mixdown,sizeof frozen));
    for (int i=0;i<2048;i++) assert(!wet[i]);
}

static void check_rig(const Pack *p,unsigned model,unsigned role) {
    const Scene *actor=(const Scene *)(bytes(p)+model);
    assert(actor->rig && actor->rig+sizeof(Rig)<=p->size);
    const Rig *r=rig_at(p,model);
    assert(r->bones && r->bones<=MAX_BONES && r->head<r->bones);
    const unsigned pairs[]={47,78,102,243,80};
    Matrix mat[MAX_BONES];
    for (unsigned k=0;k<MOTION_COUNT;k++) {
        const Motion *m=&r->clips[k];
        assert((locomotion(k) && m->count)?(m->metres>.5f && m->metres<5.f):m->metres==0);
        bool pair=k>=MOTION_CATCH && k<=MOTION_BREAK && role!=1;
        if (pair) assert(m->count==pairs[k-MOTION_CATCH]);
        if (!m->count) {
            assert(!m->matrices && !m->path && k!=MOTION_IDLE);
            continue;
        }
        assert(m->matrices && m->matrices+m->count*r->bones*sizeof(Matrix)<=p->size);
        assert(pair==!!m->path);
        if (pair) assert(m->path+m->count*sizeof(Point2)<=p->size);
        for (unsigned i=0;i<m->count;i++) {
            palette(p,r,(Pose){k,i},mat);
            for (unsigned j=0;j<r->bones;j++)
                for (int a=0;a<3;a++) for (int b=0;b<4;b++)
                    assert(isfinite(mat[j].a[a][b]) && fabsf(mat[j].a[a][b])<12);
            if (pair) {
                Point2 path=motion_offset(p,model,k,i);
                assert(isfinite(path.x) && isfinite(path.z));
            }
        }
    }
    palette(p,r,(Pose){MOTION_WALK,4.5f},mat);
    for (unsigned i=0;i<actor->count;i++) {
        const Batch *b=actor->batch+i;
        assert(b->vertices+b->nv*sizeof(BindVertex)<=p->size);
        assert(b->indices+b->ni*sizeof(uint16_t)<=p->size);
        const BindVertex *vertices=(const BindVertex *)(bytes(p)+b->vertices);
        const uint16_t *remap=(const uint16_t *)(bytes(p)+b->remap);
        const uint16_t *indices=(const uint16_t *)(bytes(p)+b->indices);
        for (unsigned k=0;k<b->ni;k++) assert(indices[k]<b->nv);
        Vec lights[MAX_BONES];
        for (unsigned j=0;j<r->bones;j++) lights[j]=local_light(mat+j,(Vec){0,1,0});
        for (unsigned k=0;k<b->nv;k++) {
            const BindVertex *v=vertices+k;
            assert(valid_bind(v,r->bones));
            Vec q=skinned(v,mat);
            assert(remap[k]<=k && remap[remap[k]]==remap[k]);
            const BindVertex *original=vertices+remap[k];
            // Normals and UVs are independent. The complete positional
            // input, including the secondary joint, must match bit for bit.
            assert(!memcmp(&v->a,&original->a,sizeof(*v)-offsetof(BindVertex,a)));
            Vec shared=skinned(original,mat);
            assert(!memcmp(&q,&shared,sizeof q));
            if (v->shade_back) {
                unsigned from=shade_source(v,k,remap[k]);
                assert(from<k);
                assert(skin_light(v,lights)==skin_light(vertices+from,lights));
                assert(shade(v,lights,role==2)==shade(vertices+from,lights,role==2));
            }
            if (b->rigid) {
                assert(v->a+1u==b->rigid && v->a==v->b);
                if (v->c!=PAIR_JOINT) assert(v->c==v->a && v->d==v->a);
            }
            if (v->c!=PAIR_JOINT) {
                // Independent double-precision weighted matrix projection.
                const uint8_t j[]={v->a,v->b,v->c,v->d};
                double xyz[3]={0},brightness=0;
                for (unsigned b=0;b<4;b++) {
                    double w=v->weights[b]/255.;
                    for (unsigned d=0;d<3;d++) {
                        const float *row=mat[j[b]].a[d];
                        xyz[d]+=w*((double)row[0]*v->pos.x+(double)row[1]*v->pos.y+
                                   (double)row[2]*v->pos.z+row[3]);
                    }
                    brightness+=w*diffuse(v,lights[j[b]]);
                }
                assert(fabs(q.x-xyz[0])<1.e-6 && fabs(q.y-xyz[1])<1.e-6 && fabs(q.z-xyz[2])<1.e-6);
                assert(fabs(skin_light(v,lights)-brightness)<1.e-6);
            }
            assert(isfinite(q.x) && isfinite(q.y) && isfinite(q.z));
            assert((shade(v,lights,role==2)>>24)==255);
        }
    }
}

static void check_footing(const Pack *p) {
    const Rig *r=rig_at(p,p->actor);
    const Command walk[]={{.forward=1},{.forward=1,.run=true},{.forward=-1},
                          {.strafe=true,.horizontal=-1},{.strafe=true,.horizontal=1}};
    const unsigned expected[]={MOTION_WALK,MOTION_RUN,MOTION_BACK,MOTION_LEFT,MOTION_RIGHT};
    for (unsigned i=0;i<sizeof walk/sizeof(*walk);i++) {
        Game g;
        assert(place(&g,p,start));
        unsigned id=expected[i];
        float length=r->clips[id].metres;
        for (int j=0;j<5;j++) {
            float phase=g.stride,x=g.pos.x,z=g.pos.z;
            advance(&g,p,walk[i]);
            float d=sqrtf(squared(g.pos.x-x,g.pos.z-z));
            assert(d>.01f && fabsf(g.stride-(phase+d/length))<.0001f);
            assert(animate(&g,r,0).id==id);
            assert(g.step==((int)(phase*2)!=(int)(g.stride*2)));
        }
        float held=g.stride;
        for (int j=0;j<5;j++) {
            advance(&g,p,(Command){0});
            assert(g.stride==held && !g.step);
        }
        assert(animate(&g,r,0).id==MOTION_IDLE);
    }
}

static Game prompt(const Pack *p,Game g) {
    for (int i=0;i<260 && g.stage!=GRABBED;i++) advance(&g,p,(Command){0});
    assert(g.stage==GRABBED && g.timer==GRAB_TICKS && !g.taps);
    return g;
}

static void check_escapes(const Pack *p,Game start_fight) {
    Game grip=prompt(p,start_fight),g=grip;
    advance(&g,p,(Command){.pause=true});
    for (int i=0;i<30;i++) advance(&g,p,(Command){.use=true});
    advance(&g,p,(Command){.pause=true});
    advance(&g,p,(Command){.map=true});
    advance(&g,p,(Command){.fire=true});
    advance(&g,p,(Command){.map=true});
    assert(g.tick==grip.tick && g.timer==GRAB_TICKS && !g.taps);
    for (int i=0;i<24;i++) advance(&g,p,(Command){.forward=1,.fire=true,.use=true});
    assert(g.taps==1 && g.ammo==grip.ammo && g.pos.yaw==grip.pos.yaw);
    for (int i=24;i<GRAB_TICKS;i++) advance(&g,p,(Command){.use=true});
    assert(g.stage==DYING && !g.hp && g.taps==1 && g.timer==DEATH_TICKS);
    for (int i=0;i<DEATH_TICKS;i++) {
        assert(paired_pose(&g).id==MOTION_OVERCOME && paired_pose(&g).frame==27+i);
        advance(&g,p,(Command){.use=true});
        assert(!g.save && !g.door);
    }
    assert(g.stage==LOST && g.blows==1 && g.life>0);
    advance(&g,p,(Command){.use=true});
    assert(g.stage==LOST);
    advance(&g,p,(Command){0});
    advance(&g,p,(Command){.use=true});
    assert(g.stage==PURSUE && g.hp==100 && g.life==100 && !g.pos.done && !g.shots && !g.save);
    assert(g.pos.x==start_fight.pos.x && g.pos.z==start_fight.pos.z);
    assert(g.ammo==start_fight.ammo && g.reserve==start_fight.reserve);

    // One press short at the first opportunity must continue into the sink.
    for (unsigned mode=0;mode<4;mode++) {
        g=grip;
        unsigned early=EARLY_TAPS-(mode!=0);
        for (unsigned i=0;i<EARLY_RELEASE;i++) {
            assert(g.stage==GRABBED && tap_target(&g)==EARLY_TAPS);
            advance(&g,p,(Command){.use=i<early*4 && i%4==0});
            assert(!g.assisted);
        }
        if (!mode) assert(g.stage==RELEASING && !g.late_escape && g.hp==88);
        else {
            assert(g.stage==GRABBED && tap_target(&g)==ESCAPE_TAPS && paired_pose(&g).id==MOTION_SINK);
            unsigned extra=ESCAPE_TAPS-early-(mode>1);
            for (unsigned i=0;i<LATE_RELEASE-EARLY_RELEASE;i++) {
                assert(g.stage==GRABBED);
                advance(&g,p,(Command){.use=i<extra*4 && i%4==0});
            }
            if (mode>1) {
                assert(g.stage==GRABBED && paired_pose(&g).id==MOTION_OVERCOME);
                while (g.stage==GRABBED && g.timer>1) advance(&g,p,(Command){.use=mode==2 && g.timer==2});
                if (mode==3) {
                    advance(&g,p,(Command){.use=true});
                    assert(g.stage==DYING && !g.escapes);
                    continue;
                }
            }
            assert(g.stage==RELEASING && g.late_escape && g.hp==76);
        }
        assert(g.escapes==1 && g.timer==BREAK_TICKS);
        for (int i=1;i<=BREAK_TICKS;i++) {
            assert(paired_pose(&g).id==MOTION_BREAK);
            advance(&g,p,(Command){.fire=true,.forward=1});
            assert(g.kicked==(i==30) && !g.shots && !g.assisted);
        }
        assert(g.stage==PURSUE && g.alert>0);
    }
}

static void check_partner(const Pack *p,Game g) {
    Agent a={.x=-4,.z=137,.y=-6,.yaw=pi/2},e={.x=0,.z=137,.y=-6};
    Progress in_line={-2,137,0,6,0},aside={-2,138.5f,0,6,0};
    assert(!firing_lane(p,&a,&e,in_line) && firing_lane(p,&a,&e,aside));
    Agent beyond={.x=-2,.z=132.6f,.y=-6};
    assert(!visible(p,-2,137,&beyond));
    g.parker=a; g.ooze=e; g.pos=in_line;
    g.support=0; g.partner_aim=18;
    partner(&g,p);
    assert(!g.assisted && !g.partner_aim && g.parker.moving);
    g.parker=a; g.pos=aside;
    g.flanking=false;
    for (int i=1;i<=18;i++) {
        partner(&g,p);
        assert(g.partner_aim==(unsigned)i && g.assisted==(i==18));
    }
    assert(g.life==98 && g.support && g.partner_recoil);
    Game follow=g;
    follow.assisted=false;
    follow.support=follow.partner_recoil=follow.burst_delay=0;
    follow.ooze.x=-.5f;
    partner(&follow,p);
    assert(follow.assisted && follow.followup && follow.support==FOLLOWUP_TICKS);
    follow.assisted=false;
    follow.pos=in_line;
    partner(&follow,p);
    assert(!follow.assisted && !follow.followup && !follow.partner_clear);
    assert(!follow.partner_aim && follow.support==SUPPORT_PAUSE && follow.life==96);

    // Even a clear flank should give only one shot at close quarters.
    follow=g;
    follow.assisted=false;
    follow.support=follow.partner_recoil=follow.burst_delay=0;
    follow.ooze.x=-1;
    follow.pos=(Progress){-1,138,0,6,0};
    partner(&follow,p);
    assert(follow.assisted && !follow.followup && follow.support==SUPPORT_PAUSE);
    g.assisted=false;
    partner(&g,p);
    assert(!g.assisted && g.life==98);
    g.life=2; g.support=0; g.partner_recoil=0;
    partner(&g,p);
    assert(g.assisted && g.life==1 && !g.pos.done);
    g.assisted=false; g.support=0;
    partner(&g,p);
    assert(!g.assisted && g.life==1);

    // A near-overlap must be escapable even if the goal lies behind Jill.
    g.parker=(Agent){.x=-2.33f,.z=138.5f,.y=-6};
    assert(partner_step(&g,p,(Point2){-4,138.5f}));
    assert(g.parker.x < -2.33f);
}

static void check_timing(const Pack *p,Game fight) {
    Game g=fight;
    for (int i=0;i<160 && g.stage!=WINDUP;i++) advance(&g,p,(Command){.focus=true});
    assert(g.stage==WINDUP);
    for (int i=0;i<GRAB_REACH+4;i++) advance(&g,p,(Command){.forward=-1,.focus=true});
    assert(g.hp==100 && g.stage==RECOVER);
    g=fight;
    g.ammo=1;
    advance(&g,p,(Command){.focus=true,.fire=true});
    assert(!g.ammo && g.reload==RELOAD_TICKS);
    for (int i=1;i<RELOAD_TICKS+SHOT_TICKS;i++) {
        advance(&g,p,(Command){.focus=true,.fire=true});
        assert(g.shots==(i<RELOAD_TICKS+SHOT_TICKS-1?1u:2u));
    }
    assert(g.ammo==9 && g.reserve==5);
    g=fight;
    g.ammo=g.reserve=0;
    // Close the distance after each kick. Swinging at an empty counter
    // from the starting position should no longer finish the encounter.
    for (int i=0;i<1800 && !g.pos.done;i++) {
        bool chase=g.stage==PURSUE && squared(g.ooze.x-g.pos.x,g.ooze.z-g.pos.z)>1.1f;
        advance(&g,p,(Command){.forward=chase,.focus=true,.use=i%4==0});
    }
    assert(g.pos.done && !g.shots && g.hits);
    g=fight;
    for (int i=0;i<300 && !g.pos.done;i++) advance(&g,p,(Command){.focus=true,.fire=true});
    assert(g.pos.done && g.shots>3 && g.hits==g.shots && g.hp==100);
    g=fight;
    g.ooze.x=g.pos.x+sinf(g.pos.yaw);
    g.ooze.z=g.pos.z-cosf(g.pos.yaw);
    g.alert=40;
    Game combo=g;
    for (int i=0;i<=BLADE_CHAIN+BLADE_TICKS;i++) {
        advance(&combo,p,(Command){.use=i==0 || i==BLADE_CHAIN-3});
        assert(combo.close_hit==(i==BLADE_CONTACT || i==BLADE_CHAIN+BLADE_CONTACT));
        assert((combo.blade==BLADE_TICKS)==(i==0 || i==BLADE_CHAIN));
    }
    assert(combo.hits==2 && !combo.blade && !combo.queued);
    advance(&g,p,(Command){.use=true});
    assert(!g.hits && g.blade==BLADE_TICKS);
    for (int i=1;i<=BLADE_CONTACT;i++) {
        advance(&g,p,(Command){.forward=-1,.run=true});
        assert(!g.close_hit && !g.hits);
    }
    // The ordinary shoulder position runs into a counter near the wall.
    Game wall=fight;
    wall.pos=(Progress){-2.05f,135.555f,pi,6,0};
    assert(legal(p,wall.pos,&wall.y));
    wall.stage=GRABBED;
    wall.timer=GRAB_TICKS-20;
    Camera view=camera(&wall,p,1.32f,1.63f);
    assert(view.distance>.55f && camera_clear(&wall,p,view.eye.x,view.eye.y,view.eye.z));
}

static void check_replay(const Pack *p,Game *g) {
    unsigned shots=0,kicks=0,actions=0,cover=0,frames=0,begin=0,swings=0;
    ActorPose actors[3]={0};
    unsigned models[]={p->actor,p->partner,p->enemy};
    Camera last={0};
    CameraTrack track={0};
    for (int i=0;i<1950 && !g->pos.done;i++) {
        unsigned phase=g->stage;
        Vec before={g->pos.x,g->y,g->pos.z};
        Agent old=g->ooze;
        advance(g,p,encounter_input(g));
        assert(g->save==!!g->pos.done && !g->door);
        assert(g->stage!=LOST && g->stage!=DYING);
        assert(squared(old.x-g->ooze.x,old.z-g->ooze.z)<=.171f*.171f);
        assert(squared(before.x-g->pos.x,before.z-g->pos.z)<=.171f*.171f);
        float h;
        assert(legal(p,g->pos,&h));
        assert(legal(p,(Progress){g->ooze.x,g->ooze.z,0,6,0},&h));
        assert(legal(p,(Progress){g->parker.x,g->parker.z,0,6,0},&h));
        check_step(p,before,g);
        if (g->fired) { assert(g->fight==REVEAL_TICKS+1+shots*19); shots++; }
        if (g->assisted) {
            if (g->assists<=2) assert(i==(g->assists==1?65:86));
            assert(g->partner_clear && !g->parker.moving && g->partner_aim==18);
            assert(!paired(g->stage) && firing_lane(p,&g->parker,&g->ooze,g->pos));
        }
        if (g->parker.moving) cover++;
        if (phase!=g->stage && g->stage==GRABBED) begin=g->fight;
        if (phase!=g->stage && g->stage==RELEASING) {
            assert(g->fight-begin==(g->escapes==3?200u:99u));
            assert(g->late_escape==(g->escapes==3));
        }
        if (g->kicked) { assert(g->timer==BREAK_TICKS-30); kicks++; }
        if (g->blade==BLADE_TICKS-BLADE_CUE) swings++;
        if (g->close_hit) {
            assert(g->blade==BLADE_TICKS-BLADE_CONTACT || g->stage==CATCHING);
            actions++;
        }
        for (int a=0;a<3;a++) {
            evaluate_pose(actors+a,g,p,a);
            const Rig *rig=rig_at(p,models[a]);
            Pose pose=animate(g,rig,a);
            assert(actors[a].clip==pose.id && rig->clips[pose.id].count>0);
            assert(pose.frame>=0 && pose.frame<=rig->clips[pose.id].count-1);
            if (paired(g->stage) && a==2) assert(actors[a].clip==actors[0].clip);
        }
        if (g->pos.done) break;
        const Rig *j=rig_at(p,p->actor),*e=rig_at(p,p->enemy);
        Vec head=transformed(actors[0].current+j->head,j->head_bind);
        Vec other=transformed(actors[2].current+e->head,e->head_bind);
        Camera cam=camera_tick(&track,g,p,head.y,other.y);
        assert((cam.first_person || cam.distance>.55f) && camera_clear(g,p,cam.eye.x,cam.eye.y,cam.eye.z));
        if (frames++ && cam.first_person==last.first_person) assert(squared(cam.eye.x-last.eye.x,cam.eye.z-last.eye.z)<.55f*.55f);
        last=cam;
    }
    assert(shots==3 && g->ammo==6 && kicks==3 && g->strikes==2 && g->hp==16);
    assert(g->pos.done && g->stage==CLEAR && g->assists>=2 && cover>=12);
    assert(swings>actions && actions && g->hits==actions+shots);
    printf("Galley replay passed with %u ticks, %u kicks, %u partner actions and %u moving partner ticks\n",
           frames,kicks,g->assists,cover);
}
