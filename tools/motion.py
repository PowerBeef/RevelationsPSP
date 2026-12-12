"""Offline LMT v67 sampling for the three S100 skeletons."""
from math import sqrt, isfinite
from pathlib import Path
import csv
from struct import unpack_from as read, pack

# Keep the on-disk clip index identical to the C enum.
ACTORS = ("pl1010", "pl1020", "em1000")
DEFINITIONS = Path(__file__).resolve().parents[1]/"runtime/episode/motions.inc"


def motion_table():
    for line in DEFINITIONS.read_text().splitlines():
        if not line.startswith("CLIP("):
            continue
        symbol,*actors = next(csv.reader([line[5:-1]],skipinitialspace=True))
        if len(actors)!=len(ACTORS):
            raise ValueError(f"bad motion definition {symbol}")
        yield symbol,dict(zip(ACTORS,actors))


MOTIONS = dict(motion_table())
PAIRED = {"CATCH","STRUGGLE","SINK","OVERCOME","BREAK"}


def sources(name, recipe):
    for part in recipe.split("+") if recipe else ():
        bank,slot = part.split(".")
        # The common male locomotion banks use Parker's bone IDs.
        actor = "pl1000" if name=="pl1020" and bank!="11" else name
        yield actor+"_"+bank,int(slot)


BANKS = {bank for recipes in MOTIONS.values() for name,recipe in recipes.items()
         for bank,slot in sources(name,recipe)}


def normalize(q):
    length = sqrt(sum(x*x for x in q))
    if not .5 < length < 1.6:
        raise ValueError(f"invalid quaternion {q}")
    return tuple(x / length for x in q)


def track(blob, pos):
    codec, usage, _, bone, size, offset, *values = read("<4B4xII4fI",blob,pos)
    bounds = values.pop()
    # The first frame is stored inline. Buffer keys begin at frame one.
    keys = [(0,tuple(values))]
    if codec in (1,2):
        return keys
    width = {4:8,5:4,6:8,7:4,11:4,12:4,13:4}[codec]
    if size % width or offset+size > len(blob):
        raise ValueError("LMT extent")
    if bounds:
        scale = read("<4f",blob,bounds)
        base = read("<4f",blob,bounds+16)
    frame = 1
    for p in range(offset, offset+size, width):
        bits = int.from_bytes(blob[p:p+width],"little")
        if codec in (4,5):
            n = 16 if codec==4 else 8
            mask=(1<<n)-1
            raw = [((bits>>(n*i))&mask)/mask for i in range(3)] + [0.]
            delta = bits>>(3*n)
        elif codec in (6,7):
            n = 14 if codec==6 else 7
            mask=(1<<n)-1
            raw = [(bits>>(n*i))&mask for i in (3,2,1,0)]
            if codec==6:
                raw = [((v^8192)-8192)/4096 for v in raw]
            else:
                raw = [v/127 for v in raw]
            delta = bits>>(4*n)
        else:
            raw = [0.,0.,0.,((bits>>14)&16383)/16383]
            raw[codec-11] = (bits&16383)/16383
            delta = bits>>28
        if bounds:
            raw = [a+b*x for a,b,x in zip(base,scale,raw)]
        keys.append((frame,tuple(raw)))
        frame += delta
    return keys


def sample(keys, t, rotate):
    prev, a = keys[0]
    for nxt,b in keys[1:]:
        if nxt>t:
            u = (t-prev)/(nxt-prev)
            sign = -1 if rotate and sum(x*y for x,y in zip(a,b)) < 0 else 1
            a = tuple(x+(sign*y-x)*u for x,y in zip(a,b))
            break
        prev,a = nxt,b
    return normalize(a) if rotate else a[:3]


def rotate(q):
    x,y,z,w=q
    return ((1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w)),
            (2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w)),
            (2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)))


def transform(m, v):
    x,y,z=v
    return tuple(a*x+b*y+c*z+d for a,b,c,d in m)


def skeleton(mod):
    bones = []
    for j in range(read("<H",mod,6)[0]):
        p=128+24*j
        bone,parent=read("BB",mod,p)
        translation=read("<3f",mod,p+12)
        anchor=(0,0,0) if parent==255 else bones[parent][3]
        rest=tuple(x+y for x,y in zip(translation,anchor))
        bones.append((bone,parent,translation,rest))
    if not 1 < len(bones) <= 33:
        raise ValueError("actor exceeds PSP matrix palette")
    return bones


def channels(b,bank,slot):
    if (len(b)<8 or b[:6]!=b"LMT\0C\0" or not 0<=slot<read("<H",b,6)[0] or
            8+(slot+1)*4>len(b)):
        raise ValueError(f"invalid LMT v67 bank or slot {bank}.{slot}")
    header=read("<I",b,8+slot*4)[0]
    if not header or header+16>len(b):
        raise ValueError(f"missing {bank}.{slot}")
    off,count,duration,_=read("<4I",b,header)
    if not 1<=duration<=1024 or not count or off+36*count>len(b):
        raise ValueError("invalid clip bounds")
    tracks={}
    for p in range(off,off+36*count,36):
        channel,bone=b[p+1],b[p+3]
        if channel in (0,1,2) or (bone,channel)==(255,4):
            tracks[bone,channel]=(track(b,p),duration)
    return tracks,duration


def curves(assets, name, recipe):
    tracks = {}
    for bank,slot in sources(name,recipe):
        layer,duration=channels(assets[bank,"LMT"],bank,slot)
        tracks.update(layer)
    # The last layer sets playback length. Earlier layers share its phase.
    return tracks,duration


def frame(bones,tracks,phase,paired,*,keep_root=False):
    world=[]
    def value(bone,channel,fallback):
        if (bone,channel) not in tracks:
            return fallback
        keys,length=tracks[bone,channel]
        return sample(keys,(length-1)*phase,channel==0)

    path=value(255,4,(0.,0.,0.))
    tx,tz=path[0],path[2]
    for bone,parent,bind,_ in bones:
        relative=rotate(value(bone,0,(0,0,0,1)))
        scale=value(bone,2,(1,1,1))
        origin=value(bone,1,bind)
        if parent==255:
            if paired:
                # UZf expresses the enemy pelvis relative to Jill. Move the
                # horizontal offset into the collision-checked joint path.
                tx+=origin[0]
                tz+=origin[2]
                origin=(0.,origin[1],0.)
            base=((1,0,0,0),(0,1,0,0),(0,0,1,0))
        else:
            base=world[parent]
        world.append(tuple(tuple(sum(row[i]*col[i] for i in range(3))*s
                        for col,s in zip(zip(*relative),scale))+(pos,)
                        for row,pos in zip(base,transform(base,origin))))
    # Actors exclude the common origin. A prop has visible root vertices
    # and can have several independent trees, all indexed in MOD order.
    out=[]
    first=0 if keep_root else 1
    for (_,_,_,(x,y,z)),mat in zip(bones[first:],world[first:]):
        for a,b,c,d in mat:
            out.extend((a,b,c,(d-a*x-b*y-c*z)*.01))
    if not all(map(isfinite,out)):
        raise ValueError("non-finite animation transform")
    return pack(f"<{len(out)}f",*out),pack("<2f",tx*.01,tz*.01)


GAITS={"WALK","RUN","BACK","LEFT","RIGHT","AIM_WALK","AIM_BACK","AIM_LEFT","AIM_RIGHT"}


def cycle_metres(symbol,tracks):
    """Full lower-body loop from the root channel, independent of the upper layer."""
    if symbol not in GAITS:
        return 0.
    if (255,4) not in tracks:
        raise ValueError(f"missing travel track for {symbol}")
    keys,end=tracks[255,4]
    x,y,z,*_=keys[0][1]
    tx,_,tz,*_=keys[-1][1]
    dx,dz=(tx-x)*.01,(tz-z)*.01
    length=sqrt(dx*dx+dz*dz)
    # The model is turned by pi for the shoulder camera. Right is local -X.
    direction=symbol.removeprefix("AIM_")
    signed={"BACK":-dz,"LEFT":dx,"RIGHT":-dx}.get(direction,dz)
    if keys[-1][0]!=end or not .5<length<5 or signed<.9*length:
        raise ValueError(f"inconsistent root motion for {symbol}")
    return length


def rig(assets,name,append):
    bones=skeleton(assets[name,"MOD"])
    head=next(i for i,b in enumerate(bones) if b[0]==4)
    header=bytearray(pack("<II3f",len(bones)-1,head-1,*(x*.01 for x in bones[head][3])))
    for symbol,recipes in MOTIONS.items():
        if not recipes[name]:
            header.extend(bytes(16))
            continue
        tracks,count=curves(assets,name,recipes[name])
        paired=symbol in PAIRED
        if paired and not {(0,1),(255,4)} <= tracks.keys():
            raise ValueError(f"missing paired motion path in {name} {symbol}")
        matrices,path=bytearray(),bytearray()
        for f in range(count):
            m,r=frame(bones,tracks,f/max(1,count-1),paired)
            matrices.extend(m)
            path.extend(r)
        header.extend(pack("<3If",count,append(matrices),append(path) if paired else 0,
                           cycle_metres(symbol,tracks)))
    return append(header)


PAIR=255


def joints_at(data,offset=0,bones=32):
    """Validate the EP15 pair/quad layout and return the active palette."""
    a,b,c,d=read("4B",data,offset+12)
    if max(a,b)>=bones:
        raise ValueError("invalid actor palette")
    if c==PAIR:
        weight,=read("<f",data,offset+28)
        if d!=PAIR or not 0<=weight<=1:
            raise ValueError("invalid two-joint weight")
        return {a,b} if weight else {a}
    weights=read("4B",data,offset+28)
    if max(c,d)>=bones or min(weights[:3])==0 or sum(weights)!=255:
        raise ValueError("invalid additional actor weights")
    return {a,b,c,d} if weights[3] else {a,b,c}


def compact(data,indices):
    """Collapse byte-identical vertices only. UV and normal seams reuse XYZ
    through an earlier vertex with exactly the same joints and weights.
    """
    if not data or len(data)%32:
        raise ValueError("invalid bind stream")
    unique={}
    ids=[]
    position={}
    reuse=[]
    joints=set()
    for offset in range(0,len(data),32):
        v=bytes(data[offset:offset+32])
        i=unique.setdefault(v,len(unique))
        ids.append(i)
        if i==len(reuse):
            reuse.append(position.setdefault(v[12:],i))
            joints.update(joints_at(v))
    if len(ids)>65535 or not indices or len(indices)>65535 or min(indices)<0 or max(indices)>=len(ids):
        raise ValueError("actor index range")
    rigid=next(iter(joints))+1 if len(joints)==1 else 0
    return b"".join(unique),[ids[i] for i in indices],reuse,rigid


def shade_links(data,reuse):
    """Byte 11 links an already lit normal in this same draw.

    Zero computes the color locally. Distances 1..254 point backwards.
    255 reuses the position lookup for long UV seams. No floats are rounded.
    """
    if len(data)!=32*len(reuse):
        raise ValueError("expected one alias per bind vertex")
    out=bytearray(data)
    last={}
    for i,ref in enumerate(reuse):
        offset=i*32
        if not 0<=ref<=i or data[offset+11]:
            raise ValueError("invalid unlinked vertex")
        key=data[offset+8:offset+11]+data[offset+12:offset+16]+data[offset+28:offset+32]
        dist=i-last.get(key,i)
        if 0<dist<255:
            out[offset+11]=dist
        elif ref<i and key==(data[32*ref+8:32*ref+11]+data[32*ref+12:32*ref+16]+
                             data[32*ref+28:32*ref+32]):
            out[offset+11]=255
        last[key]=i
    return bytes(out)


def bind_vertices(mod, verts):
    origin=read("<3f",mod,80)
    count=read("<H",mod,6)[0]-1
    scale=read("<f",mod,128+(count+1)*88)[0]
    out=bytearray()
    for p in verts:
        xyz=tuple(.01*(a+scale*b) for a,b in zip(origin,read("<3f",mod,p)))
        # The 36-byte 0xf606f017 layout has two additional joints AFTER
        # the tangent. Preserve all four bytes of influence when present.
        a,b,wa,wb=read("<4B",mod,p+24)
        c,d,wc,wd=read("<4B",mod,p+32)
        if (not wa or (wc and not wb) or (wd and not wc) or wa+wb+wc+wd!=255 or
                any(j>=count for j,w in zip((a,b,c,d),(wa,wb,wc,wd)) if w)):
            raise ValueError("invalid actor bone index or weights")
        normal=read("<3b",mod,p+12)
        # MOD V=0 points at the last physical row of PICA texture memory.
        u,tex_v=read("<2f",mod,p+16)
        if wc:
            out.extend(pack("<2f3bx4B3f4B",u,1.-tex_v,*normal,a,b,c,d if wd else a,
                            *xyz,wa,wb,wc,wd))
        else:
            out.extend(pack("<2f3bx4B4f",u,1.-tex_v,*normal,a,b if wb else a,PAIR,PAIR,*xyz,wb/255))
    return out

def attachment(mod,verts,actor):
    """Bake a rigid visual accessory into the hand's bind space."""
    hand = next((i,b[3]) for i,b in enumerate(skeleton(actor)) if b[0]==8)
    joint,anchor=hand[0]-1,hand[1]
    origin=read("<3f",mod,80)
    count=read("<H",mod,6)[0]
    scale=read("<f",mod,128+count*88)[0]
    out=bytearray()
    for p in verts:
        xyz=tuple(.01*(h+a+scale*b) for h,a,b in zip(anchor,origin,read("<3f",mod,p)))
        u,v=read("<2f",mod,p+16)
        normal=read("<3b",mod,p+12)
        out.extend(pack("<2f3bx4B4f",u,1.-v,*normal,joint,joint,PAIR,PAIR,*xyz,0.))
    return out
