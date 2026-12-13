"""EP16 portal conversion. Resolve ARG instances through XFS and exact MRL texture paths."""
import hashlib
import math
from pathlib import Path
import re
from struct import pack, pack_into, unpack_from as read
import zlib

import card
import pages
import illumination
import motion
import surfaces
from cook import decode, texture

ARCHIVE="archive/game/scene/ep01_1_s100.arc"
DIALOGUE="msg/ep01_1_eng.gmd"
DRAIN_ARCHIVE="archive/game/chara/om/om1405/om1405.arc"
LOCK_BANK="motion/chara/om/om1600/om1600.lmt"
ROOT="game/scene/ep01_1/s100/ep01_1_s100_"
# Independent midpoint of the existing directed trigger pair, in gameplay order.
GATES=((4.88,168.20),(-5.23,157.5),(-16.97,140.75),(-16.24,130.385),
       (-4.15,122.03),(-3.11,130.78))
BATCH="<11I"
PROP="<4I4f"
LAYOUTS={(0xd6784014,28),(0x43fb3015,32)}


def digest(blob):
    return hashlib.sha256(blob).hexdigest()


def instances(scene):
    pairs=set(re.findall(rb"(uShipDoor\d+|uOMChainLock)\0\x01\0\0\0(om\d+)\0",
                         scene["set_00_event"]))
    assigned={}
    for source,kind in (("om02",rb"uShipDoor\d+"),("om01",rb"uOMChainLock")):
        data=scene[source]
        for item in re.finditer(b"("+kind+rb")\0",data):
            token,x,y,z,rx,yaw,rz=read("<I6f",data,item.end())
            name=f"om{token&65535:04x}"
            if (item[1],name.encode()) not in pairs or token>>16!=0x8006:
                raise ValueError("portal has no verified event binding")
            if not all(map(math.isfinite,(x,y,z,yaw))) or rx or rz:
                raise ValueError("bad portal basis")
            x,y,z=x*.01,y*.01,z*.01
            if source=="om01":
                index=6
            else:
                candidates=[i for i,(a,b) in enumerate(GATES)
                            if math.hypot(x+.65*math.cos(yaw)-a,z-.65*math.sin(yaw)-b)<.15]
                if not candidates:
                    continue  # Unconnected door in this stage.
                if len(candidates)!=1:
                    raise ValueError("ambiguous portal assignment")
                index=candidates[0]
            if index in assigned:
                raise ValueError("duplicate portal instance")
            assigned[index]=dict(name=name,placement=(x,y,z,yaw),arg=ROOT+source,
                                 offset=item.end()+4,event=item[1].decode())
    if set(assigned)!=set(range(7)):
        raise ValueError("missing portal or lock")
    hx,hy,hz,_=assigned[0]["placement"]
    cx,cy,cz,_=assigned[6]["placement"]
    if abs(hx-.65-cx)>.015 or abs(hy-cy)>.02 or not .25<cz-hz<.32:
        raise ValueError("chain does not align with the deck door")
    return [assigned[k] for k in range(7)]


def drain_instance(scene):
    """Require the authored ARG hinge and the event's independent XFS binding."""
    tag=b"uOMDrainCover\0"
    data=scene["om01"]
    binding=tag+pack("<I",1)+b"om1405\0"
    if (data.count(tag)!=1 or scene["set_00_event"].count(tag)!=1 or
            binding not in scene["set_00_event"]):
        raise ValueError("missing or ambiguous drain event")
    pos=data.index(tag)+len(tag)
    if len(data)-pos<28:
        raise ValueError("short drain placement")
    token,x,y,z,rx,yaw,rz=read("<I6f",data,pos)
    placement=(x*.01,y*.01,z*.01,yaw)
    target=(-1.95,-6.,137.77045,math.pi)
    if (token!=0x80061405 or rx or rz or
            not all(abs(a-b)<.001 for a,b in zip(placement,target))):
        raise ValueError("drain placement disagrees with the galley trigger")
    return dict(name="om1405",placement=placement,arg=ROOT+"om01",
                offset=pos+4,event="uOMDrainCover")


def drain_lines(data):
    """Resolve the two short captions by speaker and VOIC ID in the supplied GMD."""
    if (len(data)<47 or data[:8]!=b"GMD\0\x01\x02\x01\0" or
            data[40:47]!=b"ep01_1\0"):
        raise ValueError("unexpected galley message bank")
    count,_,size=read("<3I",data,24)
    if not 0<size<=len(data)-47 or data[-1]:
        raise ValueError("invalid message extent")
    texts=data[-size:-1].split(b"\0")
    if len(texts)!=count:
        raise ValueError("bad message count")
    lines=[]
    for who,other,voice in (("JILL","PARKER","111131"),("PARKER","JILL","111360")):
        token=f"<VOIC {voice} VE>".encode()
        candidates=[s for s in texts if token in s]
        if (len(candidates)!=1 or
                f"<FROM {who}><TO {other}>".encode()+token not in candidates[0]):
            raise ValueError("missing or ambiguous galley voice")
        text=candidates[0].split(token,1)[1]
        if not re.fullmatch(rb"[\x20-\x7e]{1,47}",text) or b"<" in text:
            raise ValueError("invalid galley caption")
        lines.append(text)
    return pack("<48s48s",*lines)


def groups(mod):
    version,bones,count,material_count,total,_,triangles=read("<4H3I",mod,4)
    if mod[:4]!=b"MOD\0" or version!=230 or not 0<bones<=32 or not 0<count<=8:
        raise ValueError("expected v230 rigid prop")
    names,records,vb,ib=read("<4I",mod,48)
    scale,=read("<f",mod,128+88*bones)
    if not (0<scale<500 and names+128*material_count<=len(mod) and
            records+48*count<=vb<ib<=len(mod)):
        raise ValueError("invalid prop layout")
    origin=read("<3f",mod,80)
    maximum=read("<3f",mod,96)
    seen=faces=0
    for group in range(count):
        p=records+48*group
        nv,flags=read("<HI",mod,p+2)
        first,stream,layout,start,num=read("<5I",mod,p+12)
        stride=mod[p+10]
        material=flags>>12 & 4095
        if ((layout,stride) not in LAYOUTS or material>=material_count or not nv or
                vb+stream+(first+nv)*stride>ib or not 3<=num<=65535 or ib+2*(start+num)>len(mod)):
            raise ValueError("invalid prop mesh extent")
        off=names+material*128
        key=zlib.crc32(mod[off:off+128].split(b"\0",1)[0])^0xffffffff
        idx=[i-first for i in read(f"<{num}H",mod,ib+2*start)]
        if min(idx)<0 or max(idx)>=nv:
            raise ValueError("prop strip index outside its group")
        vertices=[]
        for j in range(first,first+nv):
            pos=vb+stream+stride*j
            local=read("<3f",mod,pos)
            normal=read("<3b",mod,pos+12)
            u,v=read("<2f",mod,pos+16)
            a,b,w,t=read("<4B",mod,pos+24)
            # The root is a visible joint. Bind vertices are already in model
            # space. Never apply the actor skeleton's root removal to these.
            if a>=bones or (t and b>=bones) or w+t!=255:
                raise ValueError("invalid prop joints")
            point=[o+k*scale for o,k in zip(origin,local)]
            if (not all(math.isfinite(c) for c in (*point,u,v)) or
                    any(not lo-.05<=c<=hi+.05 for lo,c,hi in zip(origin,point,maximum))):
                raise ValueError("prop vertex outside object bounds")
            vertices.append((u,1-v,normal,tuple(.01*c for c in point),a,b,t))
        seen+=nv
        faces+=sum(len(set(tri))==3 for tri in zip(idx,idx[1:],idx[2:]))
        yield key,vertices,idx
    if seen!=total or faces!=triangles:
        raise ValueError("prop mesh header disagrees with geometry")


def painted_surface(raw,mask,level,kind):
    """Fold the MRL's monochrome material map into the opaque 565 mip.

    A PSP approximation for worn paint and brass. Only neutral highlights
    pick up the warmer reflection, keeping the red body of the lock.
    """
    width,height,pixels=texture(raw,level,256,False)
    if mask is None:
        return width,height,pixels
    w,h,rgb,_=decode(mask,level,128)
    if (width,height)!=(2*w,2*h) or rgb[0::3]!=rgb[1::3] or rgb[0::3]!=rgb[2::3]:
        raise ValueError("unexpected portal material mask")
    for y in range(height):
        for x in range(width):
            k=(((y//8)*(width//8)+x//8)*64+(y%8)*8+x%8)*2
            bits,=read("<H",pixels,k)
            r,g,b=bits&31,bits>>5&63,bits>>11
            weight=rgb[(y//2*w+x//2)*3]/255
            if kind=="om1600":
                metal=.52*min(1,g/max(1,r*1.55),b/max(1,r*.72))
                r+=metal*(1.6+5*weight)
                g+=metal*(3.2+9*weight)
                b*=1-metal*(.20+.26*weight)
            elif kind=="om1000":
                amber=max(0,min(1,(r-b)*.065))
                r*=1-.205*amber
                g*=1-.069*amber
                b+=3*amber
                r+=weight*2
                g+=weight*5
                b+=weight*3
            else:
                r+=weight*1.3
                g+=weight*3
                b+=weight*2
            pack_into("<H",pixels,k,min(31,round(r))|min(63,round(g))<<5|min(31,round(b))<<11)
    return width,height,pixels


def lock_motion(mod,bank,weights):
    """Map MOD array indices to the animation IDs of both gameplay roots."""
    bones=motion.skeleton(mod)
    tracks,duration=motion.channels(bank,LOCK_BANK,1)
    expected={(joint,channel) for joint in range(13) for channel in (0,1)}|{(255,4)}
    if (read("<H",bank,6)[0]!=2 or duration!=41 or set(tracks)!=expected or
            [b[0] for b in bones]!=[*range(1,13),0] or
            [j for j,(_,p,_,_) in enumerate(bones) if p==255]!=[0,12] or
            len(weights)!=1122*4):
        raise ValueError("unverified gameplay lock binding")
    for joint,_,translation,_ in bones:
        initial=tracks[joint,1][0][0][1][:3]
        if math.dist(initial,translation)>.02:
            raise ValueError("lock animation rest translation mismatch")
    matrices=b"".join(motion.frame(bones,tracks,i/(duration-1),False,keep_root=True)[0]
                       for i in range(duration))
    return pack("<4I",duration,len(bones),len(weights)//4,1)+matrices+weights


def convert(fp,append,store,zones):
    catalog={}
    for f in card.files(fp):
        if f.name in (ARCHIVE,LOCK_BANK,DIALOGUE,DRAIN_ARCHIVE) or f.name.startswith("model/chara/om/"):
            catalog.setdefault(f.name,[]).append(f)
    provenance={}
    def get(path):
        options=catalog.get(path,[])
        if len(options)!=1:
            raise ValueError(f"missing or ambiguous binding for {path}")
        raw=options[0].read(fp)
        provenance[path]=dict(sha256=digest(raw),occurrence=0,kind=Path(path).suffix[1:])
        return raw
    if len(catalog.get(ARCHIVE,[]))!=1:
        raise ValueError("missing scene archive")
    scene={}
    for entry,kind,data in card.members(catalog[ARCHIVE][0],fp):
        if entry.name in (ROOT+"om01",ROOT+"om02",ROOT+"set_00_event"):
            key=entry.name[len(ROOT):]
            if key in scene:
                raise ValueError("duplicate placement resource")
            scene[key]=data
            provenance[entry.name]=dict(container=ARCHIVE,occurrence=0,kind=data[:3].decode(),
                                        sha256=digest(data))
    props=instances(scene)+[drain_instance(scene)]
    # Both the loose object and its packaged resources are present. Match
    # the archive entry by full path, resource type and occurrence.
    if len(catalog.get(DRAIN_ARCHIVE,[]))!=1:
        raise ValueError("missing drain package")
    packaged={}
    for entry,kind,raw in card.members(catalog[DRAIN_ARCHIVE][0],fp):
        if entry.name.startswith("model/chara/om/om1405/"):
            path=entry.name+"."+raw[:3].decode("ascii").lower()
            if path in packaged or raw!=get(path):
                raise ValueError("ambiguous or mismatched drain resource")
            packaged[path]=dict(container=DRAIN_ARCHIVE,type_id=kind,occurrence=0)
    if len(packaged)!=4:
        raise ValueError("incomplete drain package")
    batches={}
    images={}
    bank=bytearray()
    release=None
    for slot,prop in enumerate(props):
        name=prop["name"]
        room=0 if slot==6 else min(slot,6)
        lamps=[illumination.coefficients(n) for n in zones[room]
               if n["name"].startswith("om") and "mPos" in n["fields"] and "door" in n["name"]]
        # The same authored leaf can appear in two differently lit rooms.
        instance=name,room
        if instance not in batches:
            prefix=f"model/chara/om/{name}/{name}"
            mod=get(prefix+".mod")
            paths=surfaces.records(get(prefix+".mrl"))
            meshes=bytearray()
            weights=bytearray()
            for key,vertices,idx in groups(mod):
                slots=paths[key]["slots"]
                base,=[s["path"] for s in slots if s["role"]=="BM"]
                masks=[s["path"] for s in slots if s["role"]=="MM"]
                if (not base.startswith(prefix+"_") or len(masks)>1 or
                        any(path!=base[:-2]+"MM" for path in masks)):
                    raise ValueError("wrong door material namespace")
                mask=masks[0]+".tex" if masks else None
                handle=base,mask
                if handle not in images:
                    raw=get(base+".tex")
                    coat=get(mask) if mask else None
                    levels=[painted_surface(raw,coat,i,name) for i in range(3)]
                    w,h,_=levels[0]
                    images[handle]=store(b"".join(m[2] for m in levels),pages.MAP),w,h
                    provenance[base+".tex"].update(material_key=key,levels=3,format="5650",w=w,h=h,
                                                   material_map=mask)
                tex,w,h=images[handle]
                payload=bytearray()
                for u,v,(nx,ny,nz),xyz,a,b,t in vertices:
                    if slot==6:
                        weights+=pack("<4B",a,b if t else a,255-t,t)
                    tint=illumination.prop_color(slot,prop["placement"],xyz,(nx,ny,nz),lamps)
                    color=0xff000000|tint[0]|(tint[1]<<8)|(tint[2]<<16)
                    payload+=pack("<ffI3f",u,v,color,*xyz)
                vo=store(payload,pages.MESH)
                io=store(pack(f"<{len(idx)}H",*idx),pages.MESH)
                meshes+=pack(BATCH,vo,io,tex,len(vertices),len(idx),w,h,2,0,0,0)
            if slot==6:
                clip=lock_motion(mod,get(LOCK_BANK),weights)
                release=append(clip)
                provenance[LOCK_BANK].update(slot=1,frames=41,bones=13,decoded_bytes=len(clip),
                    vertices=len(weights)//4,blended=sum(bool(w) for w in weights[3::4]))
            batches[instance]=append(meshes),len(meshes)//44
        offset,count=batches[instance]
        prop.update(batch_offset=offset,count=count)
        bank+=pack(PROP,int(name[2:],16),slot,offset,count,*prop["placement"])
    if props[7]["count"]!=1:
        raise ValueError("unexpected drain batches")
    for path,identity in packaged.items():
        provenance[path].update(identity)
    panel=append(bank[7*32:]+drain_lines(get(DIALOGUE)))
    return append(bank[:7*32]),release,panel,dict(instances=props,resources=provenance)
