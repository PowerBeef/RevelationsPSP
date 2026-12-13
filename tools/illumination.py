"""Local SDL v21 lighting tracks. Preserve source units and timed keys in the manifest."""
from math import cos, isfinite, radians, sqrt, sin
from struct import pack, unpack_from as read
from hashlib import sha256

import card
import zones


def tracks(data,*,stage=False):
    if len(data)<24:
        raise ValueError("short lighting table")
    magic,version,count,_,duration,_,strings=read("<4sHH4I",data)
    first=24+24*count
    if magic!=b"SDL\0" or version!=21 or not count or not first<=strings<len(data):
        raise ValueError("unsupported lighting table")
    nodes={}
    for i in range(count):
        op,kind,n,parent,key,tag,times,values=read("<2BH5I",data,24+24*i)
        name_start=strings+key
        end=data.find(b"\0",name_start)
        if end<name_start:
            raise ValueError("lighting track name outside table")
        name=data[name_start:end].decode()
        if not i:
            if op!=1 or name!="Root":
                raise ValueError("unknown lighting root")
        elif op==2:
            nodes[i]=dict(index=i,name=name,type_id=tag,group=parent,fields={},curves={})
        else:
            if parent not in nodes or not n or times<first or times+4*n>strings:
                raise ValueError("invalid lighting track")
            node=nodes[parent]
            formats={(7,20):("<3f",16),(8,12):("<f",4),(6,6):("<I",4),
                     (6,10):("<i",4),(10,2):("<I",4)}
            if stage:
                formats.update({(11,128):("<I",4),(9,3):("<B",1)})
            if (op,kind) not in formats or name in node["fields"]:
                raise ValueError(f"unhandled lighting track {op}/{kind} {name}")
            fmt,stride=formats[op,kind]
            if values<first or values+n*stride>strings:
                raise ValueError("light keys outside table")
            curve=[]
            for j in range(n):
                word,=read("<I",data,times+j*4)
                frame=word&0xffffff
                v=read(fmt,data,values+j*stride)
                if not all(isfinite(x) for x in v) or (j and frame<=curve[-1]["frame"]):
                    raise ValueError("bad light key values or order")
                curve.append(dict(frame=frame,mode=word>>24,value=v if len(v)>1 else v[0]))
            if stage and op==11:
                pos=strings+curve[0]["value"]
                end=data.find(b"\0",pos+4)
                if n!=1 or pos<strings or end<=pos+4:
                    raise ValueError("bad model or effect reference")
                kind_id,=read("<I",data,pos)
                if kind_id!={"mpModel":0x58a15856,"mpEffect2D":0x276de8b7}.get(name):
                    raise ValueError("stage resource type mismatch")
                node["fields"][name]=data[pos+4:end].decode("ascii").replace("\\","/")
                continue
            node["fields"][name]=curve[0]["value"]
            if n>1:
                node["curves"][name]=curve
    return dict(duration=duration,nodes=list(nodes.values()))


def load(fp,archive,index):
    names=(f"epxx_00_light{index:02}",f"s100_{index}_filter",f"s100_{index}_light",
           f"s100_visibility{index:02}")
    files={}
    for entry,kind,data in card.members(archive,fp):
        key=entry.name.split("/")[-1]
        if key not in names:
            continue
        if key in files:
            raise ValueError("ambiguous light or visibility table")
        info=dict(path=entry.name,type_id=kind,occurrence=0,bytes=len(data),
                  sha256=sha256(data).hexdigest(),magic=data[:4].hex())
        if key==names[0]:
            info.update(tracks(data))
        elif key in names[1:3]:
            info.update(zones.decode(data,"Filter" if key==names[1] else "Light"))
        files[key]=info
    if set(files)!=set(names):
        raise ValueError(f"missing zone sidecar {set(names)-set(files)}")
    env=zones.environment(files[names[1]],files[names[2]],index)
    return dict(container=archive.name,files=files,environment=env),files[names[0]]["nodes"]


def coefficients(node):
    f=node["fields"]
    center=tuple(x*.01 for x in f["mPos"])
    start,end=f["mStart"]*.01,f["mEnd"]*.01
    if not 0<=start<end:
        raise ValueError("invalid light falloff")
    axis=f.get("mDir",(0.,0.,0.))
    # Cone is interpreted as full degrees, spread as the outer feather.
    # The PSP falloff and transfer curve are approximations.
    outer=inner=-1.
    if "mCone" in f:
        inner=cos(radians(.5*f["mCone"]))
        outer=cos(radians(min(179,.5*f["mCone"]+f.get("mSpread",0))))
    return center,start,end,axis,inner,outer,f["mColor"]


def weight(coeff,position):
    center,start,end,axis,inner,outer,_=coeff
    x,y,z=(a-b for a,b in zip(position,center))
    d2=x*x+y*y+z*z
    if d2>=end*end:
        return 0.
    d=sqrt(d2)
    t=min(1.,(end-d)/(end-start))
    if inner>outer and d>.001:
        t*=max(0.,min(1.,((x*axis[0]+y*axis[1]+z*axis[2])/d-outer)/(inner-outer)))
    return t*t*(3.-2.*t)


def sample(sources,point):
    rgb=[0.,0.,0.]
    for node in sources:
        gain=weight(node,point)
        if gain:
            for i,x in enumerate(node[-1]):
                rgb[i]+=gain*x
    return rgb


def stage_lights(nodes,index):
    return [coefficients(n) for n in nodes if
            n["name"].startswith((f"scr{index}_",f"om/scr{index}_")) and "mPos" in n["fields"]]


def actor_bank(nodes,append,env,origin):
    """Small analytical set per room with color tracks on the 30 Hz simulation clock."""
    lights=[]
    for node in nodes:
        actor=node["name"].startswith("pl")
        if actor and "mPos" in node["fields"]:
            center,start,end,axis,inner,outer,rgb=coefficients(node)
            kind=1
        elif node["name"]=="em" and "mDir" in node["fields"]:
            f=node["fields"]
            center,start,end=(0.,0.,0.),0.,0.
            axis,inner,outer,rgb=f["mDir"],0.,0.,f["mColor"]
            kind=2 if "mRevColor" not in f else 3
        else:
            continue
        keys=node["curves"].get("mColor",[])
        if len(keys)>16:
            raise ValueError("too many animated light keys")
        address=append(b"".join(pack("<I3f",k["frame"],*k["value"]) for k in keys)) if keys else 0
        lights.append(pack("<13f3I",*center,start,end,*axis,inner,outer,*rgb,kind,address,len(keys)))
    if not 0<len(lights)<=12:
        raise ValueError("invalid light bank")
    return append(pack("<2I2f",len(lights),append(zones.pack_environment(env)),*origin)+b"".join(lights))


def prop_color(slot,origin,xyz,normal,sources):
    nx,ny,nz=normal
    x,y,z,angle=origin
    co,si=cos(angle),sin(angle)
    point=x+co*xyz[0]+si*xyz[2],y+xyz[1],z-si*xyz[0]+co*xyz[2]
    light=sample(sources,point)
    if slot==7:
        # The overhead galley lamp lights the top lips more strongly than
        # the recessed, oxidized sides. Warm up the iron, leaving headroom
        # for the bright strip nearest the lamp.
        k=max(0,ny/127)
        edge=max(0,min(1,.5-xyz[0]/1.2))
        tint=[73+61*k+40*edge,52+49*k+27*edge,46+40*k+18*edge]
    elif slot==6:
        # Protect the red lock and dark link recesses. Gold rim on upward
        # surfaces. Leave headroom for the GE's two-times modulation.
        k=max(34,min(95,61+.32*ny-.16*nx+.08*nz))
        shine=48*(abs(nz)/127)**8
        tint=[k+shine+v*l for v,l in zip((42,40,22),light)]
    else:
        k=max(37,min(104,73+.13*ny-.07*nx+.07*abs(nz)))
        tint=[k+v*l for v,l in zip((10,15,17),light)]
    return tuple(min(192,max(24,round(v))) for v in tint)
