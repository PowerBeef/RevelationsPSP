"""Verified scroll archive bindings and PSP lighting from the supplied stage maps."""
from hashlib import sha256
from math import floor, sqrt
from pathlib import Path
from struct import pack_into, unpack_from as read

import illumination

from cook import decode

SKY=1<<12
WET=1<<15
INDEXED=1<<16
DECAL=1<<17
SUIT_MAP=1<<18
SUIT_GLOSS=1<<19

# Coverage is a property of a material binding. For example the three
# columns of 006 are paint, links and grate bars. Low alpha on hull maps
# controls the material response, so blanket alpha testing removes walls.
COVERAGE={
    "model/stage/s1/textures/s100_006_BM":{
        0x4499102c:"decal",0xfe093143:"decal",0x6342f5c9:"cutout",0xd3060105:"cutout"},
    "model/stage/s1/textures/s100_042_BM":{
        0xda47f1b2:"cutout",0x3b2a03ac:"cutout",0x4b40f723:"cutout"},
    "model/stage/s1/textures/s100_060_BM":{0x0c64319d:"cutout"},
    "model/stage/s1/textures/s100_blood_BM":{
        0x35f18b9e:"decal",0x5536027b:"decal",0xb0d67377:"decal",0x813e69ea:"decal"},
    "model/stage/s1/textures/s101_038_BM":{0x42f6bb08:"decal"},
    "model/stage/s1/textures/s100_026_BM":{0xfa4ba473:"decal"},
}


def surface_order(group):
    # GEQUAL gives the last surface a depth tie. Keep the galley shell
    # behind its fixtures, then apply the labels fixed to their doors.
    if group["policy"]=="decal":
        return 3
    if group["model"]=="model/stage/s1/s100/scr01/Galley":
        binding=group["base"],group["key"]
        if binding==("model/stage/s1/textures/s100_037_BM",0xe1414176):
            return 0
        if binding==("model/stage/s1/textures/s100_041_BM",0x51b00879):
            return 2
    return 1


def coverage(path,key):
    if path not in COVERAGE:
        return "opaque"
    if key not in COVERAGE[path]:
        raise ValueError(f"unverified coverage binding {path} {key:08x}")
    return COVERAGE[path][key]

SKIES={"Sky","SkyRouka"}
ROOT="model/stage/s1/s100/"
LM_LAYOUTS={(0x1289500d,28),(0x742d900e,32)}


def digest(blob):
    return sha256(blob).hexdigest()


def records(mrl):
    """Keep original word order. Slot names establish references, not shader semantics."""
    if len(mrl)<28:
        raise ValueError("short MRL header")
    magic,version,count,n,_,names,table=read("<4s6I",mrl)
    if ((magic,version)!=(b"MRL\0",32) or names<28 or names+76*n>table or
            table+60*count>len(mrl)):
        raise ValueError("invalid MRL directories")
    paths=[None]
    for p in range(names,names+76*n,76):
        path=mrl[p+12:p+76].split(b"\0")[0].replace(b"\\",b"/")
        paths.append(path.decode() if path.startswith((b"model/",b"effect/")) else None)
    bindings={}
    for p in range(table,table+60*count,60):
        flags=read("<15I",mrl,p)
        key,size,offset=flags[1],flags[2],flags[13]
        end=offset+size
        split=offset+12*mrl[p+24]
        if key in bindings or end>len(mrl) or size%4 or split>end or offset<table+60*count:
            raise ValueError("bad or ambiguous MRL material")
        commands=[]
        slots=[]
        for j in range(offset,split,12):
            op,arg,tag=read("<3I",mrl,j)
            commands.append([op,arg,tag])
            if op&15==3:
                if arg>=len(paths):
                    raise ValueError("bad MRL texture index")
                path=paths[arg]
                slots.append(dict(command=len(commands)-1,slot=arg,path=path,
                                  role="system" if not path else "RTT" if path.startswith("effect/")
                                  else path.rsplit("_",1)[-1]))
        bindings[key]=dict(flags=flags,commands=commands,slots=slots,
                           constants=read(f"<{(end-split)//4}I",mrl,split))
    return bindings


class Stage:
    """Only resolve a binding within its own archive. Deduplicate *after* hashing."""
    def __init__(self,index,container,entries):
        self.index=index
        self.data={}
        self.bindings={}
        self.lightmaps={}
        self.info=dict(room=index-1,container=container,sources=[],groups=[],excluded={})
        for entry,kind,data in entries:
            if data[:4] not in (b"MOD\0",b"MRL\0",b"TEX\0",b"SDL\0"):
                continue
            sig=data[:3].decode()
            key=(entry.name,sig)
            if key in self.data:
                raise ValueError(f"ambiguous occurrence in {container} {key}")
            self.data[key]=data
            item=dict(path=entry.name,kind=sig,type_id=kind,occurrence=0,
                      size=len(data),sha256=digest(data))
            if sig=="TEX":
                desc,=read("<I",data,8)
                item.update(width=desc>>6&8191,height=desc>>19,format=data[13],
                            mip_offsets=read(f"<{desc&63}I",data,16))
            self.info["sources"].append(item)
            if sig=="MOD":
                name=Path(entry.name).name
                if name in SKIES or name=="Jihanki":
                    continue
                if "/scr00/" in entry.name:
                    role=next((role for pattern,role in (
                        ("_scr_","player collision"),("_eff_","possible effect collision"),
                        ("_bgl","possible lighting volume"),("_disp","possible display volume"))
                        if pattern in name),"unknown")
                    self.info["excluded"][name]=role

    def get(self,path,sig):
        if (path,sig) not in self.data:
            raise ValueError(f"unresolved {sig} in {self.info['container']} {path}")
        return self.data[path,sig]

    def schedule(self,models):
        path=ROOT+f"s100_{self.index}"
        data=self.get(path,"SDL")
        timeline=illumination.tracks(data,stage=True)
        nodes=[n for n in timeline["nodes"] if "mpModel" in n["fields"]]
        found=[]
        for node in nodes:
            f=node["fields"]
            ref=f["mpModel"]
            if node["type_id"]!=0x5787d116 or node["group"]!=4:
                raise ValueError("unsupported scroll model node")
            self.get(ref,"MOD")
            self.get(ref,"MRL")
            found.append(ref)
            if ref!=ROOT+"scr01/Fan" and (node["curves"] or "mPos" in f or
                  "mAngle" in f or tuple(f.get("mScale",(1,1,1)))!=(1,1,1)):
                raise ValueError("animated object in static stage pass")
        expected=[ROOT+"scr01/"+m for m in models]+[ROOT+"scr01/Fan"]*(3 if self.index==2 else 0)
        if sorted(found)!=sorted(expected):
            raise ValueError("scroll and selected geometry disagree")
        self.info["schedule"]=dict(path=path,**timeline)

    def model(self,name):
        return self.get(ROOT+"scr01/"+name,"MOD")

    def collision(self,kind):
        return self.get(ROOT+f"scr00/s100_scr_{kind}{self.index}","MOD")

    def material(self,name,group,key):
        path=ROOT+"scr01/"+name
        if path not in self.bindings:
            self.bindings[path]=records(self.get(path,"MRL"))
        material=self.bindings[path][key]
        base,=[s["path"] for s in material["slots"] if s["role"]=="BM"]
        maps=[s["path"] for s in material["slots"] if s["role"]=="LM"]
        if len(maps)>1:
            raise ValueError("multiple light atlases in one material")
        mod=self.model(name)
        p=read("<I",mod,52)[0]+group*48
        layout=read("<I",mod,p+20)[0],mod[p+10]
        if maps and layout not in LM_LAYOUTS:
            raise ValueError("unverified secondary UV layout")
        for slot in material["slots"]:
            if slot["role"] not in ("system","RTT"):
                self.get(slot["path"],"TEX")
        self.info["groups"].append(dict(model=path,group=group,key=key,layout=layout,
                                        base=base,light_map=maps[0] if maps else None,
                                        policy="sky" if name in SKIES else coverage(base,key),**material))
        if maps and maps[0] not in self.lightmaps:
            self.lightmaps[maps[0]]=decode(self.get(maps[0],"TEX"))[:3]
        return base,self.get(base,"TEX"),self.lightmaps[maps[0]] if maps else None


def bilinear(atlas,uv):
    w,h,rgb=atlas
    x=min(w-1,max(0,uv[0]*w-.5))
    y=min(h-1,max(0,uv[1]*h-.5))
    i,j=floor(x),floor(y)
    fx,fy=x-i,y-j
    sample=[0.,0.,0.]
    for a,q in ((i,1-fx),(min(i+1,w-1),fx)):
        for b,r in ((j,1-fy),(min(j+1,h-1),fy)):
            index=(b*w+a)*3
            for c in range(3):
                sample[c]+=rgb[index+c]*q*r
    return sample


def shine_mask(base,normal,level,width,height):
    """Use the calibrated A4 response and tangent relief for specular gain.

    Look up the base on its own grid. The enemy's detail maps can be twice
    as wide or tall. For the lead's suit request the next mip on both
    grids to fit its response in the hot texture region. This use of the
    A4 channel for highlights is a PSP approximation, independent of opacity.
    """
    if base[13]!=12:
        raise ValueError("expected actor A4 response")
    w,h,_,coverage=decode(base,level,512)
    nw,nh,n,_=decode(normal,level,512)
    if nw!=width or nh!=height or nw not in (w,2*w) or nh not in (h,2*h):
        raise ValueError("unexpected actor response dimensions")
    out=bytearray(nw*nh)
    for y in range(nh):
        for x in range(nw):
            k=y*nw+x
            a=coverage[(y*h//nh)*w+x*w//nw]
            u,v,z=n[3*k:3*k+3]
            gain=1+(.55*(v-128)-.42*(u-128)+.90*(z-255))/128
            out[k]=max(0,min(15,round(a*2.7*gain)))
    return out


def light_uv(mod,vertices):
    result=[]
    for p in vertices:
        x,y=read("<HH",mod,p+24)
        if max(x,y)>32768:
            raise ValueError("out of range light UV")
        result.append((x/32768,1-y/32768))
    return result


def rgba(rgb):
    return 0xff000000|sum(min(255,max(0,round(c)))<<(8*j) for j,c in enumerate(rgb))


# PSP art direction. Atlas colors are source observations. These gains and
# room fills approximate the original material system at one texture per pass.
FILL=((.39,.52,.60),(.61,.64,.65),(.47,.55,.62),(.67,.59,.48),
      (.41,.51,.55),(.53,.61,.55),(.50,.45,.43))


def illuminate(data,atlas,coords,room,sky=False,lights=()):
    if atlas and len(data)!=24*len(coords):
        raise ValueError("light coordinates not subdivided with base geometry")
    out=bytearray(data)
    for k in range(0,len(data),24):
        base,x,y,z=read("<I3f",out,k+8)
        diffuse=base&255
        if sky:
            color=(52,71,90)
        else:
            color=[a*diffuse for a in FILL[room]]
            if atlas:
                irradiance=bilinear(atlas,coords[k//24])
                color=[.46*c+(13.5+.028*diffuse)*sqrt(channel)
                       for c,channel in zip(color,irradiance)]
            local=illumination.sample(lights,(x,y,z))
            color=[c*.85+min(86,v*(32 if room else 17)) for c,v in zip(color,local)]
            if room==0:
                # Preserve the neutral steel and blue deck fill. Keep the
                # warmer doorway light local to its actual receiver.
                warm=1/(1+((x-4.11)/2.1)**2+((z-169.96)/2.3)**2)
                color=[c*(gain+warm*rim)+lift for c,gain,rim,lift in
                       zip(color,(.74,.93,1.10),(.27,.15,.17),(6,9,14))]
            elif room in (1,2,4,5):
                gain=(.50,.68,.82) if room==2 else (.50,.74,.95) if room==5 else (.62,.93,1.15)
                color=[c*v for c,v in zip(color,gain)]
            elif room==3:
                # This store has a local source shining between the boxes.
                # Feed it through the original light UVs above. Preserve
                # unlit recesses instead of a screen-space hotspot.
                glow=1/(1+((x+17.13)/.96)**2+((z-133.89)/1.28)**2+((y+1.52)/1.18)**2)**1.36
                color=[c*base+glow*hot for c,base,hot in
                       zip(color,(.19,.32,.50),(405,302,236))]
            if room==6:
                # Retain a narrow receiver pool under the rear lamp. The
                # original zone light alone spreads across the entire room.
                rear=1/(1+((x+3.84)/1.3)**2+((y+3.89)/.77)**2+((z-143.03)/1.15)**2)
                center=1/(1+((x+1.87)/1.82)**2+((y+5.6)/2.5)**2+((z-137.65)/2.2)**2)
                entry=1/(1+((x+3.25)/2.3)**2+((y+4.55)/2.25)**2+((z-132.46)/2.5)**2)
                color=[k*c+rear*a+center*b+entry*extra for c,k,a,b,extra in
                       zip(color,(.78,.52,.64),(6,95,86),(218,216,125),(124,112,89))]
        pack_into("<I",out,k+8,rgba(color))
    return out
