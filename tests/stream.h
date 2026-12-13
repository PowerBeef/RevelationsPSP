#pragma once
#include "../runtime/episode/pages.h"

static void check_zones(Pack *p) {
    static const unsigned beam[]={0,1,1,0,1,1,0};
    static const float depth[]={15.5f,14.75f,14.75f,5000.f,14.75f,14.75f,5000.f};
    for (unsigned i=0;i<7;i++) {
        const Scene *room=area(p,i);
        LightBank *bank=(LightBank *)((uint8_t *)p+room->lighting);
        Environment *e=(Environment *)((uint8_t *)p+bank->environment);
        assert(e->flash==beam[i] && e->volume==(i==5));
        assert(fabsf(fog_end(e->base)-depth[i])<.001f);
        Point2 cast=shadow_throw(e->shadow);
        assert(squared(cast.x,cast.z)<.40f && cast.x*e->shadow.x+cast.z*e->shadow.z<0);
        Point2 back=shadow_project(cast,cast,.40f);
        Point2 front=shadow_project((Point2){-cast.x,-cast.z},cast,.40f);
        assert(front.x==-cast.x && front.z==-cast.z);
        assert(squared(back.x,back.z)>squared(cast.x,cast.z));
        if (i==5) {
            Vec at={-3.1f,-6.f,e->lo.z};
            Grade edge=grade_at(e,at);
            at.z-=1;
            Grade before=grade_at(e,at);
            at.z+=2;
            Grade after=grade_at(e,at);
            assert(before.density==e->base.density && after.density==e->inside.density);
            assert(fabsf(edge.density-.65f)<.0001f && fabsf(edge.start-.5f)<.0001f);
            assert(edge.fog==mix_rgb(before.fog,after.fog,.5f));
            at.y=e->hi.y+1;
            assert(grade_at(e,at).density==before.density);
        }
        unsigned original=bank->environment;
        bank->environment=p->resident-16;
        assert(!page_catalog(p));
        bank->environment=original;
        Environment saved=*e;
        e->base.density=1.1f;
        assert(!page_catalog(p));
        *e=saved;
        e->shadow.x=NAN;
        assert(!page_catalog(p));
        *e=saved;
        e->spot_start=e->spot_end;
        assert(!page_catalog(p));
        *e=saved;
        assert(page_catalog(p));
    }
    FanBank *fans=(FanBank *)((uint8_t *)p+p->fans);
    assert(fans->room==1 && fans->duration==240 && fans->count==3);
    for (unsigned i=0;i<3;i++) {
        Rotor r=fans->rotors[i];
        assert(i==0 || fans->rotors[i-1].position.x<r.position.x);
        assert(fabsf(r.position.y-2.7065f)<.001f && fabsf(r.position.z-155.399f)<.001f);
        assert(fan_angle(fans,i,0)==0 && fan_angle(fans,i,240)==0);
        assert(fabsf(fan_angle(fans,i,239)-r.radians)<.0001f);
        assert(fan_angle(fans,i,13)==fan_angle(fans,i,253));
    }
    assert(fan_angle(fans,0,3)==fan_angle(fans,1,3));
    assert(fan_angle(fans,1,3)>2*fan_angle(fans,2,3));
    fans->duration=0;
    assert(!page_catalog(p));
    fans->duration=240;
    Rotor last=fans->rotors[2];
    fans->rotors[2].radians=NAN;
    assert(!page_catalog(p));
    fans->rotors[2]=last;
    assert(page_catalog(p));
}

static void check_fabric(Pack *p) {
    Scene *s=(Scene *)((uint8_t *)p+p->actor);
    unsigned maps=0,body=0,mask=0;
    Batch *suit=NULL;
    for (unsigned j=0;j<s->count;j++) {
        Batch *b=s->batch+j;
        if (!(b->max_level&SUIT_MAP)) continue;
        if (!maps++) mask=b->tex;
        assert(b->tex==mask && b->w==512 && b->h==512 && (b->max_level&511)==2);
        if (b->max_level&SUIT_GLOSS) {
            ++body;
            suit=b;
            assert(b->max_level&(FAR_BODY|NEAR_BODY));
            assert(!(b->max_level&(HAND_FREE|HAND_CLOSE|HAND_HELD)));
        }
    }
    assert(maps==15 && body==3 && suit);
    const uint8_t *src=bytes(p)+mask+688128;
    assert(src+43008<=bytes(p)+p->resident);
    for (unsigned w=256;w>=64;w/=2) {
        unsigned values=0;
        for (unsigned i=0;i<w*w/2;i++) values|=(1u<<(src[i]>>4))|(1u<<(src[i]&15));
        assert((values&0x8001)==0x8001);
        src+=w*w/2;
    }
    Batch saved=*suit;
    suit->max_level&=~SUIT_MAP;
    assert(!page_catalog(p));
    *suit=saved;
    suit->tex=p->resident-688128;
    assert(!page_catalog(p));
    *suit=saved;
    assert(page_catalog(p));
}

static void check_coverage_maps(Pack *p) {
    unsigned ids[6]={0},maps=0,paint=0,mesh=0;
    Batch *mark=NULL,*cutout=NULL,*split=NULL;
    for (unsigned j=0;j<7;j++) {
        Scene *s=(Scene *)((uint8_t *)p+p->rooms[j]);
        for (unsigned i=0;i<s->count;i++) {
            Batch *b=&s->batch[i];
            if (b->first) {
                if (b->max_level&WORLD_INDEXED) split=b;
                continue;
            }
            if (!(b->max_level&WORLD_INDEXED)) continue;
            if (b->max_level&WORLD_DECAL) { ++paint; mark=b; }
            else { ++mesh; cutout=b; }
            unsigned k=0;
            while (k<maps && ids[k]!=b->tex) ++k;
            if (k==maps) {
                assert(maps<6);
                ids[maps++]=b->tex;
                const uint8_t *clut=bytes(p)+b->tex;
                bool visible=false,transparent=false;
                for (unsigned n=0;n<256;n++) {
                    unsigned a=clut[n*4+3];
                    assert(!(a%17));
                    if (a>127) visible=true;
                    if (!a) transparent=true;
                }
                assert(visible && transparent);
            }
        }
    }
    assert(maps==6 && paint==8 && mesh==7 && mark && cutout && split);
    mark->max_level^=WORLD_INDEXED;
    assert(!page_catalog(p));
    mark->max_level^=WORLD_INDEXED;
    cutout->max_level|=WORLD_SKY;
    assert(!page_catalog(p));
    cutout->max_level&=~WORLD_SKY;
    unsigned prev=split->first;
    split->first=0;
    assert(!page_catalog(p));
    split->first=prev;
    assert(page_catalog(p));
}

// Exercise the real placement table, all six adjacent pairs in both
// directions and cancellation. Never write the local archive.
static void check_inspection_pack(Pack *p) {
    Inspection *panel=(Inspection *)((uint8_t *)p+p->inspection);
    Inspection saved=*panel;
    assert(panel->cover.object==0x1405 && panel->cover.count==1);
    const Batch *grate=(const Batch *)(bytes(p)+panel->cover.offset);
    assert(grate->nv==336 && grate->ni==502 && grate->w==256);
    assert(page_span(p,grate->tex,256*256*2,6,PAGE_MAP));
    assert(!page_span(p,grate->tex,256*256*2,0,PAGE_MAP));
    panel->cover.yaw=0;
    assert(!page_catalog(p));
    *panel=saved;
    panel->cover.offset=p->resident;
    assert(!page_catalog(p));
    *panel=saved;
    memset(panel->line[1],'x',sizeof panel->line[1]);
    assert(!page_catalog(p));
    *panel=saved;
    panel->line[0][0]=1;
    assert(!page_catalog(p));
    *panel=saved;
    Clip *cue=(Clip *)((uint8_t *)p+p->effects)+SOUND_REPLY;
    Clip valid=*cue;
    cue->data=p->resident-16;
    assert(!page_catalog(p));
    *cue=valid;
    cue->step=0;
    assert(!page_catalog(p));
    *cue=valid;
    assert(page_catalog(p));
}

static void check_stream(Pack *p) {
    check_inspection_pack(p);
    prepare_crc();
    assert(page_catalog(p));
    check_coverage_maps(p);
    check_zones(p);
    check_fabric(p);
    PageCache c={.pool=malloc(p->arena+64)};
    assert(c.pool);
    memset(c.pool+p->arena,0xa5,64);
    const Page *d=page_dir(p);
    PagePlan task;
    int active=-1;
    unsigned peak=0,reads=0;
    unsigned traffic=0,lower=0;
    for (unsigned i=0;i<6;i++) {
        unsigned live=0;
        for (unsigned k=0;k<p->pages;k++)
            if (d[k].mask&(3u<<i)) live+=d[k].size;
        if (live>lower) lower=live;
    }
    // This seven-room pack fits at the exact adjacent-pair lower bound.
    assert(p->arena==lower);
    for (unsigned step=0;step<=120;step++) {
        unsigned t=step%12;
        unsigned next=t>6?12-t:t;
        assert(page_plan(p,&c,&task,next,active));
        if (active>=0) assert(page_has(p,&c,active));
        if (step==1 || step==4) {
            // An incomplete read never publishes the next room. CRC failure
            // cannot break the still visible door or the prior collision.
            bool damaged=false;
            for (unsigned j=0;j<p->pages;j++) if (task.fetch[j]) {
                uint8_t *dest=c.pool+d[j].slot;
                memcpy(dest,bytes(p)+d[j].offset,d[j].size);
                dest[d[j].size/2]^=1;
                assert(~page_crc(~0u,dest,d[j].size)!=d[j].crc);
                damaged=true;
                break;
            }
            assert(damaged && page_has(p,&c,active) && !page_has(p,&c,next));
            assert(page_plan(p,&c,&task,next,active));
        }
        for (unsigned j=0;j<p->pages;j++) if (task.fetch[j]) {
            uint8_t *dest=c.pool+d[j].slot;
            memcpy(dest,bytes(p)+d[j].offset,d[j].size);
            ++reads;
            if (step<=12) traffic+=d[j].size;
            if (step<=12) assert(~page_crc(~0u,dest,d[j].size)==d[j].crc);
        }
        page_publish(p,&c,&task);
        assert(page_has(p,&c,next) && (active<0 || page_has(p,&c,active)));
        for (unsigned j=0;j<p->pages;j++) {
            const uint8_t *data=page_address(p,&c,d[j].offset);
            if (!c.ready[j]) { assert(!data); continue; }
            assert(data && !memcmp(bytes(p)+d[j].offset,data,d[j].size));
        }
        if (page_use(p,&c)>peak) peak=page_use(p,&c);
        if (step==6) assert(traffic==p->size-p->resident && reads==p->pages);
        if (step==12) assert(traffic==2*(p->size-p->resident)-p->arena);
        active=next;
    }
    assert(peak<=p->arena && reads && p->arena+p->resident<=18*1024*1024);
    printf("Minimum room cache %u bytes, one round trip %u bytes read\n",lower,traffic);
    for (int k=0;k<64;k++) assert(c.pool[p->arena+k]==0xa5);
    free(c.pool);
    Page *page=(Page *)((uint8_t *)p+p->directory);
    unsigned old=page->size;
    page->size=UINT32_MAX;
    assert(!page_catalog(p));
    page->size=old;
    LockClip *lock=(LockClip *)((uint8_t *)p+p->lock_clip);
    old=p->lock_clip;
    p->lock_clip=p->resident-16;
    assert(!page_catalog(p));
    p->lock_clip=old;
    unsigned bone=lock->links[0].a;
    lock->links[0].a=LOCK_BONES;
    assert(!page_catalog(p));
    lock->links[0].a=bone;
    lock->links[12].wa^=1;
    assert(!page_catalog(p));
    lock->links[12].wa^=1;
    float end=lock->matrix[40][12].a[2][3];
    lock->matrix[40][12].a[2][3]=NAN;
    assert(!page_catalog(p));
    lock->matrix[40][12].a[2][3]=end;
    assert(page_catalog(p));
    Scene *actor=(Scene *)((uint8_t *)p+p->actor);
    Rig *rig=(Rig *)((uint8_t *)p+actor->rig);
    Scene *world=(Scene *)((uint8_t *)p+p->rooms[0]);
    uint16_t *bins=(uint16_t *)((uint8_t *)p+world->bins);
    old=bins[1];
    bins[1]=65535;
    assert(!page_catalog(p));
    bins[1]=old;
    old=bins[257];
    bins[257]=world->nw;
    assert(!page_catalog(p));
    bins[257]=old;
    bool swapped=false;
    for (unsigned i=0;i<256 && !swapped;i++) {
        const Wall *edges=walls(p,world);
        for (unsigned j=bins[i]+1;j<bins[i+1];j++) {
            uint16_t a=bins[j-1],b=bins[j];
            if (edges[a].x>=edges[b].x) continue;
            bins[j-1]=b;
            bins[j]=a;
            assert(!page_catalog(p));
            bins[j-1]=a;
            bins[j]=b;
            swapped=true;
            break;
        }
    }
    assert(swapped);
    assert(page_catalog(p));
    LightBank *bank=(LightBank *)((uint8_t *)p+world->lighting);
    Point2 origin=bank->origin;
    bank->origin.z=NAN;
    assert(!page_catalog(p));
    bank->origin=origin;
    bank->origin.x=1000;
    assert(!page_catalog(p));
    bank->origin=origin;
    assert(page_catalog(p));
    uint16_t *map=(uint16_t *)((uint8_t *)p+actor->batch[0].remap);
    BindVertex *verts=(BindVertex *)((uint8_t *)p+actor->batch[0].vertices);
    BindVertex held=verts[0];
    verts[0].shade_back=1;
    assert(!page_catalog(p));
    verts[0].shade_back=255;
    assert(!page_catalog(p));
    verts[0]=held;
    unsigned alias=1;
    while (alias<actor->batch[0].nv && !verts[alias].shade_back) ++alias;
    assert(alias<actor->batch[0].nv);
    verts[alias].nx^=1;
    assert(!page_catalog(p));
    verts[alias].nx^=1;
    assert(page_catalog(p));
    verts[0].a=(uint8_t)rig->bones;
    assert(!page_catalog(p));
    verts[0]=held;
    verts[0].c=2; verts[0].d=1;
    memset(verts[0].weights,0,4);
    assert(!page_catalog(p));
    verts[0]=held;
    old=p->lettering;
    p->lettering=p->resident-16;
    assert(!page_catalog(p));
    p->lettering=old;
    Typeface *face=(Typeface *)((uint8_t *)p+p->lettering);
    old=face->glyphs[0].w;
    face->glyphs[0].w=0;
    assert(!page_catalog(p));
    face->glyphs[0].w=(uint8_t)old;
    old=actor->count;
    actor->count=MAX_ACTOR_BATCHES+1;
    assert(!page_catalog(p));
    actor->count=old;
    assert(!map[0]);
    map[0]=1;
    assert(!page_catalog(p));
    map[0]=0;
    old=bank->count;
    bank->count=13;
    assert(!page_catalog(p));
    bank->count=old;
    old=world->batch[0].first;
    world->batch[0].first=world->batch[0].total;
    assert(!page_catalog(p));
    world->batch[0].first=old;
    Motion *run=&rig->clips[MOTION_RUN];
    Motion original=*run;
    run->metres=0;
    assert(!page_catalog(p));
    *run=original;
    run->matrices=p->resident-16;
    assert(!page_catalog(p));
    *run=original;
    assert(page_catalog(p));
    printf("120 streamed transitions, CRC fault and rollback passed. Pinned %u, cache peak %u of %u bytes\n",
           p->resident,peak,p->arena);
}
