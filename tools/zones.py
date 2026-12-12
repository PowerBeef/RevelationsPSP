"""Read v15 XFS Light and Filter classes in the local Episode 1 zone files.

The object graph, names, flags and controller values are observations. All
GE transfer functions and the volume feather below are PSP approximations.
"""
from math import isfinite, radians, tan
from struct import pack, unpack_from as read


def fields(table,count):
    """Use the named member descriptors embedded in each class."""
    result=[]
    formats={1:4,0xa002:4,0x8080:4,3:1,0x8003:1,6:4,0x8006:4,0x8106:4,0x10a:4,
             12:4,20:16,21:16,0x8014:16,0x8039:64}
    if not 0<count<=9 or 4*count>len(table):
        raise ValueError("zone class count")
    end=4*count
    offsets=read(f"<{count}I",table)
    for start in offsets:
        if start!=end or start+8>len(table):
            raise ValueError("zone class offsets")
        _,n=read("<II",table,start)
        end=start+8+n*40
        if not 0<n<=24 or end>len(table):
            raise ValueError("zone field count")
        row={}
        for k in range(n):
            name_at,kind,size=read("<IHH",table,start+8+40*k)
            stop=table.find(b"\0",name_at)
            if stop<=name_at or name_at<end:
                raise ValueError("zone field name")
            name=table[name_at:stop].decode("ascii")
            if name in row or formats.get(kind)!=size:
                raise ValueError(f"unsupported zone field {name}")
            row[name]=(kind,size)
        result.append(row)
    return result


def objects(data,classes,count):
    """Decode the nested lists, checking class, instance order and byte extent."""
    seen=0

    def record(p,limit,depth):
        nonlocal seen
        if depth>=8 or p+8>limit or seen>=count:
            raise ValueError("zone object depth or extent")
        ref,length=read("<II",data,p)
        index=(ref&65535)>>1
        end=p+4+length
        if not ref&1 or ref>>16!=seen or index>=len(classes) or length<4 or end>limit:
            raise ValueError("zone class or instance reference")
        p+=8
        seen+=1
        item={}
        for name,(kind,size) in classes[index].items():
            if p+4>end:
                raise ValueError("truncated zone value")
            n,=read("<I",data,p)
            p+=4
            if n>32 or (n!=1 and kind!=0xa002):
                raise ValueError(f"zone field count for {name}")
            entries=[]
            for _ in range(n):
                if p+size>end:
                    raise ValueError("truncated zone entry")
                if kind in (1,0xa002):
                    value,p=record(p,end,depth+1)
                elif kind==0x8080:
                    if data[p]!=2:
                        raise ValueError("unknown zone scheduler")
                    p+=1
                    value=[]
                    for j in range(2):
                        stop=data.find(b"\0",p,end)
                        if stop<0:
                            raise ValueError("unterminated scheduler name")
                        value.append(data[p:stop].decode("ascii"))
                        p=stop+1
                elif kind&255 in (12,20,21,57):
                    vector=read(f"<{size//4}f",data,p)
                    if not all(map(isfinite,vector)):
                        raise ValueError("nonfinite zone data")
                    value=vector[0] if size==4 else vector
                    p+=size
                else:
                    value=int.from_bytes(data[p:p+size],"little")
                    if size==1 and value>1:
                        raise ValueError("zone switch outside range")
                    p+=size
                entries.append(value)
            item[name]=entries if kind==0xa002 else entries[0]
        if p!=end:
            raise ValueError("zone object extent mismatch")
        return item,p

    root,tail=record(0,len(data),0)
    if seen!=count:
        raise ValueError("zone instance count")
    return root,data[tail:]


def decode(data,label):
    tags={"Light":0x3d6524e7,"Filter":0x3027df8c}
    if (label not in tags or len(data)<40+len(label) or
            read("<4sII",data)!=(b"zon\0",2011062100,len(label)) or
            data[12:12+len(label)]!=label.encode()):
        raise ValueError("unexpected zone file")
    tag,magic,version,n,reserved,count,length=read("<I4s5I",data,12+len(label))
    start=40+len(label)
    if (tag!=tags[label] or magic!=b"XFS\0" or version!=15 or reserved or
            not 1<=n<=80 or start+length>len(data)):
        raise ValueError("unsupported zone object table")
    table=fields(data[start:start+length],count)
    root,tail=objects(data[start+length:],table,n)
    try:
        arrays=root["mContentsListArray"]["mpArray"]
        ids=[entry["mGroupID"] for entry in arrays]
        if (len(tail)<46 or len(arrays) not in (1,2) or read("<3I",tail)!=(len(arrays),0,11)
                or ids[0]!=read("<I",tail,20)[0]):
            raise ValueError("zone group mismatch")
        groups=[entry["mZoneContentsArray"]["mpArray"] for entry in arrays]
    except KeyError as error:
        raise ValueError("missing zone container") from error
    box=None
    if len(arrays)==2:
        # The second dining filter lies at the entrance to the galley.
        # Verify both the shape record and its one-unit padded grid bounds.
        if (len(tail)<128 or read("<IIf",tail,46)!=(1,2,1.) or ids!=[0,1] or
                ids[1]!=read("<I",tail,90)[0]):
            raise ValueError("unverified filter region")
        region=read("<8f",tail,58)
        grid=read("<3fI3fI",tail,len(tail)-44)
        for i in range(3):
            if (not region[i]<region[i+4] or not abs(grid[i]-region[i]+1)<.01 or
                    not abs(grid[i+4]-region[i+4]-1)<.01):
                raise ValueError("inconsistent dining volume")
        box=[tuple(v*.01 for v in region[off:off+3]) for off in (0,4)]
    return dict(groups=groups,ids=ids,box=box,instances=n)


def environment(filters,lights,index):
    """Retain the complete source values beside a small, checked runtime subset."""
    if (len(filters["groups"])!=(2 if index==6 else 1) or
            any(len(g)!=1 for g in filters["groups"]) or
            len(lights["groups"])!=1 or len(lights["groups"][0])!=2):
        raise ValueError("unexpected room volumes")
    lamps,shadow=lights["groups"][0]
    spot,point=lamps["mFlashSpot"],lamps["mFlashPoint"]
    if (lamps["mpScheduler"]!=["rScheduler",f"game\\stage\\s100\\epxx_00_light{index:02}"]
            or not lamps["Use"] or not shadow["Use"]
            or spot["mbApply"]!=point["mbApply"]):
        raise ValueError("inconsistent light bank and timeline")
    vec=shadow["mDir"]
    if not .90<sum(v*v for v in vec[:3])<1.1 or vec[1]<=0:
        raise ValueError("unusable shadow orientation")
    for lamp in (spot,point):
        if not (30<=lamp["mStart"]<lamp["mEnd"]<=5000 and
                all(0<=c<=3 for c in lamp["mColor"][:3])):
            raise ValueError("unusable flash range")
    if not 0<spot["mCone"]<130 or not 0<=spot["mSpread"]<65:
        raise ValueError("unusable flash cone")
    filters_out=[]
    for (f,) in filters["groups"]:
        if (not f["Use"] or f["DistanceType"]!=1 or not f["ColorFogApply"] or
                not 0<=f["Density"]<=1 or not 0<=f["Start"]<f["End"] or
                f["mpScheduler"]!=["null",""] or not f["ColorCorrectApply"] or
                not all(0<c<=2 for c in f["Gamma"][:3])):
            raise ValueError("unexpected filter")
        correctors=[c for c in f["mColorCorrectCorrector"] if c["mEnable"]]
        if [c["mType"] for c in correctors]!=[2,4,7,10]:
            raise ValueError("unverified color stack")
        filters_out.append(dict(start=.01*f["Start"],end=.01*f["End"],density=f["Density"],
            fog=f["Color"][:3],gamma=f["Gamma"][:3],bloom=f["BloomColor"][:3],
            threshold=f["Threthold"],correctors=correctors))
    keys=[k for k in lamps["mInfiniteList"] if k["mbApply"] and k["mGroup"]==4]
    if not keys or not any(k["mGroup"]==64 and k["mbApply"] for k in lamps["mHemiSphereList"]):
        raise ValueError("no room key or ambient light")
    if not .90<sum(v*v for v in keys[0]["mDir"][:3])<1.1:
        raise ValueError("unusable key orientation")
    return dict(spot=spot,point=point,shadow=shadow["mDir"][:3],key=keys[0],
                filters=filters_out,box=filters["box"])


def color(rgb):
    return sum(max(0,min(255,round(c*255)))<<(8*k) for k,c in enumerate(rgb))


def grade(f):
    # The original lookup operation for each corrector is unverified.
    # Approximate the observed cool shift with a diagonal gain. Map the
    # black point to a small offset in 8-bit display units. No frame LUT.
    caster=f["correctors"][1]["mFactor"]
    low=f["correctors"][3]["mFactor"]
    gain=tuple(max(.5,min(1.2,g*(.48+m))) for g,m in zip(f["gamma"],caster))
    black=tuple(x*y for x,y in zip(low,(.54,.22,.12)))
    # The GE fog stage follows the base texture. Keep the chroma of
    # cool highlights through 565 quantization in the dense indoor zones.
    r,g,b=(x*y for x,y in zip(f["fog"],gain))
    fog=(.52*r,max(g,.96*r),max(b,1.12*r)) if f["density"]>.5 else (r,g,b)
    if color(black)&0xfff0f0f0 or f["end"]>58:
        raise ValueError("room grade exceeds GE limits")
    return pack("<3fI3fI",f["start"],f["end"],f["density"],color(fog),
                *gain,color(black))


def pack_environment(env):
    # Density is the strength at the authored end distance. The PSP GE
    # uses a linear slope and keeps going until the wall is fully obscured.
    a,b=env["filters"][0],env["filters"][-1]
    lo,hi=env["box"] or ((0.,)*3,)*2
    spot,point=env["spot"],env["point"]
    cone=spot["mCone"]*.5
    edge=min(75.,cone+.5*spot["mSpread"])
    out=grade(a)+grade(b)+pack("<18f6I",*lo,*hi,*env["shadow"],*env["key"]["mDir"][:3],
        .01*spot["mStart"],.01*spot["mEnd"],.01*point["mStart"],.01*point["mEnd"],
        tan(radians(cone)),tan(radians(edge)),color(spot["mColor"][:3]),color(point["mColor"][:3]),
        int(spot["mbApply"]),int(bool(env["box"])),color([v*.5 for v in env["key"]["mColor"][:3]]),
        color(a["bloom"]))
    if len(out)!=160:
        raise ValueError("packed environment size")
    return out
