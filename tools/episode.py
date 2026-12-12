"""Build the Episode 1 route from the supplied US card's stage and player data."""
from motion import BANKS, rig, bind_vertices, attachment, compact, shade_links
from pathlib import Path
from struct import pack, pack_into, unpack_from as read
from math import floor
import csv
import json
import props
import surfaces
import illumination
import lettering
import pages
import palette
import sys
import zlib

from card import check_image, files, members
from cook import materials, texture, swizzle_t4, mip as mip_header

ROOMS = (("Sky", "Kanpan", "Kanpan2"), ("Souko1", "Souko1_oku"), ("SkyRouka","Rouka1"),
         ("Souko2",), ("Rouka2",), ("Shokudo","Jihanki"), ("Galley",))
# Retain the compact body as an independent fallback. The high-detail
# torso (3) meets group 2 along 59 points and group 4 along 30. Groups 6
# and 7 overlap, so select one head. Scalp and cutout strands are shared.
FAR_BODY,NEAR_BODY=1<<13,1<<14
LEAD_COMPACT=(8,9,10)
LEAD_DETAIL=(0,1,2,3,4,5,7)
PLAYER = LEAD_COMPACT + (11,21,36,28,30,32,34,17,24,23) + LEAD_DETAIL
ACTORS = {"pl1010": PLAYER, "pl1020": (8,9,10,11,12,19,51,53,15,23), "em1000": (0,2)}


# Optional batches share the same bind palette. Bits 9..11 select a pose
# variant at draw time (see rig.h). Indices here refer to source MOD groups.
FREE, HELD, CLOSE = 1<<9, 2<<9, 4<<9
HANDS = {"pl1010":{11:FREE|CLOSE,21:HELD,17:HELD,24:CLOSE,23:FREE},
         "pl1020":{12:FREE,19:FREE,15:HELD,23:HELD}}
ITEMS = {"pl1010":("wp1000","wp1800"),"pl1020":("wp1010",)}
DETAIL = {"wp1000":(0,), "wp1800":(0,), "wp1010":(1,)}


CUE_FILE=Path(__file__).resolve().parents[1]/"runtime/episode/sounds.inc"
CUES={name:int(peak) for _,name,peak in csv.reader(
    (line[4:-1] for line in CUE_FILE.read_text().splitlines() if line.startswith("CUE(")),
    skipinitialspace=True)}


def load(fp):
    check_image(fp)
    assets = {}
    sidecars={f"archive/game/stage/s100/s100_{r}_game.arc":r for r in range(1,8)}
    stages={f"archive/model/stage/s1/s100/s100_{i}_scroll.arc":i for i in range(1,8)}
    for f in files(fp):
        if f.name in lettering.INPUTS:
            if (f.name,"FILE") in assets:
                raise ValueError("duplicate interface entry")
            assets[f.name,"FILE"]=f.read(fp)
        if f.name in sidecars:
            index=sidecars[f.name]
            if (index,"ZONE") in assets:
                raise ValueError("ambiguous stage game archive")
            assets[index,"ZONE"]=illumination.load(fp,f,index)
        if f.name in stages:
            index=stages[f.name]
            if (index,"STAGE") in assets:
                raise ValueError("ambiguous stage archive")
            assets[index,"STAGE"]=surfaces.Stage(index,f.name,members(f,fp))
        if ((f.ext in (".tex",".mod",".mrl") and
             (any("/"+n+"/" in f.name for n in ACTORS) or
              Path(f.name).stem in DETAIL or Path(f.name).stem.removesuffix("_BM").removesuffix("_NM") in DETAIL or
              Path(f.name).stem in ("pl1020_skin_BM","pl1020_skin_NM","em1000_02_BM","em1000_02_NM"))) or
             (f.ext==".lmt" and Path(f.name).stem in BANKS)):
            key=Path(f.name).stem,f.ext[1:].upper()
            data=f.read(fp)
            if (f.name,"FILE") in assets:
                raise ValueError(f"duplicate actor file {f.name}")
            assets[f.name,"FILE"]=data
            if f.ext!=".tex":
                if key in assets and assets[key]!=data:
                    raise ValueError(f"ambiguous actor resource {key}")
                assets[key]=data
        if f.ext==".mca" and Path(f.name).stem in CUES:
            assets[Path(f.name).stem,"MCA"]=f.read(fp)
        if f.name.endswith("/om1000_mvt_irondoor_open.mca"):
            assets["door", "MCA"] = f.read(fp)
    return assets


def groups(mod, selection=None):
    version, _, count = read("<3H", mod, 4)
    if version != 230:
        raise ValueError("unexpected model")
    names, records, vb, ib = read("<4I", mod, 48)
    for j in range(count) if selection is None else selection:
        p = records + 48*j
        nv, flags = read("<HI", mod, p+2)
        start, stream, layout, first, num = read("<5I", mod, p+12)
        stride = mod[p+10]
        if (layout, stride) not in {(0x1289500d, 28), (0x742d900e, 32), (0x59dc400b, 28),
                                    (0x3f78800c, 32), (0x6180300a, 32), (0x82917009, 24), (0xf606f017, 36), (0x43fb3015, 32)}:
            raise ValueError("unsupported vertex format")
        pos = names + ((flags >> 12) & 4095)*128
        key = zlib.crc32(mod[pos:pos+128].split(b"\0")[0]) ^ 0xffffffff
        verts = [vb + stream + k*stride for k in range(start, start+nv)]
        indices = [k-start for k in read(f"<{num}H", mod, ib+2*first)]
        if min(indices) < 0 or max(indices) >= nv:
            raise ValueError("bad group index")
        yield key, verts, indices


def protrusions(shell,details):
    """Recover narrow posts, pipes and trim proud of a collision wall.

    Keep the shell authoritative in open spaces, on stairs and at wall ends.
    The player radius is 27.5 cm. A surface 14 to 25.5 cm from a standing
    wall can overlap the torso even when the center clears the shell.
    """
    chosen=[]
    for face in sorted(details,key=lambda r:r[4]-r[5]):
        x,z,X,Z,lo,hi=face
        if max(X-x,abs(Z-z))>.28 and hi-lo<.28:
            continue
        px,pz=(x+X)*.5,(z+Z)*.5
        nearest=1.
        for x1,z1,x2,z2,h1,h2 in shell:
            if h2<lo or h1>hi or x1>px+.26 or x2<px-.26:
                continue
            dx,dz=x2-x1,z2-z1
            t=((px-x1)*dx+(pz-z1)*dz)/(dx*dx+dz*dz)
            if 0<t<1:
                nearest=min(nearest,(px-x1-t*dx)**2+(pz-z1-t*dz)**2)
        if .14**2<=nearest<=.255**2:
            # Prefer the taller segment of an almost coincident pair.
            for a,b,c,d,l,h in chosen:
                if l<=lo and h>=hi and (x-a)**2+(z-b)**2<.08**2 and (X-c)**2+(Z-d)**2<.08**2:
                    break
            else:
                chosen.append(face)
    return chosen


def collision(mod, walls, visible=(),*,fill=True):
    """Reduce standing faces to bounded XZ edges. Keep the height of each edge."""
    output,shell,details = [],[],[]
    for mesh in (mod,*visible):
        for _, verts, indices in groups(mesh):
            xyz=[tuple(x*.01 for x in read("<3f",mesh,v)) for v in verts]
            for ids in zip(indices, indices[1:], indices[2:]):
                if len(set(ids))!=3:
                    continue
                points=[xyz[i] for i in ids]
                if not walls:
                    output.append(pack("<9f",*sum(points,())))
                    continue
                lo,hi=min(q[1] for q in points),max(q[1] for q in points)
                if hi-lo < (.012 if mesh is not mod else .1):
                    continue
                # A jamb may have three distinct XZ projections. Test distance
                # from its longest horizontal span instead of vertex equality.
                a,b,c=sorted((x,z) for x,y,z in points)
                def dist(pair):
                    (x,z),(X,Z)=pair
                    return (X-x)**2+(Z-z)**2
                start,end=max(((a,b),(b,c),(a,c)),key=dist)
                length=dist((start,end))**.5
                if length < (.020 if mesh is not mod else .001):
                    continue
                area=abs((b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1]))
                # Sloping trim can span an entire staircase but measure only
                # centimetres vertically. Use its actual vertical thickness.
                (x,y,z),(X,Y,Z),(u,v,w)=points
                thickness=max(abs((Y-y)*(u-x)-(v-y)*(X-x)),
                              abs((Y-y)*(w-z)-(v-y)*(Z-z)))/length
                if area>length*.025:
                    continue
                record=pack("<6f",*start,*end,lo,hi)
                if mesh is mod:
                    shell.append(read("<6f",record))
                elif thickness<.010:
                    continue
                elif not (fill and hi-lo>=.28 and length>=.25 and thickness>=.24):
                    details.append(read("<6f",record))
                    continue
                output.append(record)
    if details:
        output.extend(pack("<6f",*face) for face in protrusions(list(dict.fromkeys(shell)),
                                                              dict.fromkeys(details)))
    return b"".join(dict.fromkeys(output))


def wall_bins(walls):
    """Two-metre cells. Hash collisions only add candidates to exact tests."""
    cells=[set() for _ in range(256)]
    for i in range(0,len(walls),24):
        x,z,X,Z,_,_=read("<6f",walls,i)
        # Include both sides of boundaries, padded beyond all query radii.
        for u in range(floor((min(x,X)-.5)*.5),floor((max(x,X)+.5)*.5)+1):
            for v in range(floor((min(z,Z)-.5)*.5),floor((max(z,Z)+.5)*.5)+1):
                cells[(u&15)+16*(v&15)].add(i//24)
    offsets=[257]
    indices=[]
    for cell in cells:
        indices.extend(sorted(cell,key=lambda k:(read("<f",walls,24*k)[0],k)))
        offsets.append(257+len(indices))
    if offsets[-1]>65535:
        raise ValueError("wall grid exceeds 16-bit offsets")
    return pack(f"<{offsets[-1]}H",*offsets,*indices)


def mod_normal(mod, p):
    nx, ny, nz = read("<3b", mod, p+12)
    return .22*nx + .58*ny - .3*nz


def static_vertices(mod, verts):
    result = bytearray()
    for p in verts:
        xyz = read("<3f", mod, p)
        uv = read("<2f", mod, p+16)
        light = max(88, min(255, int(174 + mod_normal(mod, p))))
        result.extend(pack("<ffIfff", uv[0], 1.0-uv[1], 0xff000000 | light*0x010101, *(a*.01 for a in xyz)))
    return result


def passage_order(tile):
    """Traverse neighboring shaft cells together across alternating rows."""
    x,z=int(tile[-1]),int(tile[0])
    y=int(tile[1]) if len(tile)==3 else 0
    return x,-z if x&1 else z,-y if (x+z)&1 else y


def lower_passage_mesh(data,idx,key,coords=None):
    # Preserve the first UV and lighting gradients on the shell. The tall
    # rib strips in the shaft are nearly parallel and carry no light atlas.
    # Use a longer edge there, with the same run-time guard as the landings.
    ribs=key==0x08c55c6e  # Rouka2, s100_030_BM with s100_030_MM
    return subdivide(data,idx,2.35 if ribs else 1.38,shaft=True,coords=coords)


def subdivide(data, indices, max_edge, shaft=False, coords=None):
    """Split long edges offline to stay within the GE's projected vertex range."""
    vertices = [read("<ffIfff", data, p) for p in range(0, len(data), 24)]
    midpoints = {}
    result = []

    def dist2(a, b):
        u, v = vertices[a], vertices[b]
        return sum((u[i]-v[i])**2 for i in (3, 4, 5))

    def add(a, b, c):
        def score(i,j):
            dy,dz=vertices[i][4],vertices[j][4]
            # Beyond the upper landing and the bottom of the lower passage.
            # A shared edge gets the same threshold on both adjacent faces.
            limit=4.0 if shaft and (max(dy,dz)<-7.75 or min(dy,dz)>3.5) else max_edge
            return dist2(i,j)/(limit*limit)
        ab, bc, ca = score(a,b), score(b,c), score(c,a)
        if max(ab,bc,ca)<1:
            result.extend((a, b, c))
            return
        if bc >= ab and bc >= ca:
            a, b, c = b, c, a
        elif ca >= ab:
            a, b, c = c, a, b
        edge = min(a,b), max(a,b)
        if edge not in midpoints:
            u, v = vertices[a], vertices[b]
            point = [(x+y)*.5 for x,y in zip(u,v)]
            point[2]=sum((((u[2]>>s&255)+(v[2]>>s&255))//2)<<s for s in range(0,32,8))
            if coords is not None:
                coords.append(tuple(.5*(x+y) for x,y in zip(coords[a],coords[b])))
            midpoints[edge] = len(vertices)
            vertices.append(point)
        m = midpoints[edge]
        add(a, m, c)
        add(m, b, c)

    for i,(a,b,c) in enumerate(zip(indices, indices[1:], indices[2:])):
        if a != b and b != c and a != c:
            add(b,a,c) if i&1 else add(a,b,c)
    if len(vertices) > 65535:
        raise ValueError("batch exceeds GE limit")
    return b"".join(pack("<ffIfff", *v) for v in vertices), result


def texel(x,y,width):
    """Byte address of a 565 texel in the PSP's 8 by 8 swizzled tiles."""
    return ((y//8)*width*8+(x//8)*64+(y%8)*8+x%8)*2


def relief(base,normal,amount):
    """Bake fine relief into the color map. Broad lighting still follows the rig.

    The Ooze's normal and base maps have different aspect ratios. Work at
    normal-map resolution so the narrow folds survive in the close camera.
    """
    w,h,pixels=base
    nw,nh,normals=normal
    if nw not in (w,2*w) or nh not in (h,2*h):
        raise ValueError("unexpected character map dimensions")
    result=bytearray(len(normals))
    for y in range(nh):
        for x in range(nw):
            offset=texel(x,y,nw)
            a=read("<H",pixels,texel(x*w//nw,y*h//nh,w))[0]
            n=read("<H",normals,offset)[0]
            # A soft upper-left fill in tangent space with darker creases.
            u,v,z=(n&31)-15.5,((n>>5)&63)-31.5,(n>>11)-31
            light=max(.34,min(1.58,1+amount*(v-.68*u+z)/32))
            r=min(31,round((a&31)*light))
            g=min(63,round(((a>>5)&63)*light))
            b=min(31,round((a>>11)*light))
            pack_into("<H",result,offset,r|(g<<5)|(b<<11))
    return nw,nh,result


def actor_texture(assets,path,limit,cutout,mip):
    base=Path(path).name
    original=texture(assets[path+".tex","FILE"],mip,limit,cutout)
    if base in ("pl1010_skin_BM","pl1020_skin_BM","em1000_BM","em1000_02_BM"):
        normal=texture(assets[path[:-2]+"NM.tex","FILE"],mip,limit)
        return relief(original,normal,1.16 if base.startswith("em") else .52)
    return original


def mono_pcm(data):
    # This mono MADP v4 clip stores 8 predictor pairs and DSP ADPCM frames.
    count, rate = read("<II", data, 12)
    if data[:9] != b"MADP\4\0\0\0\1" or not 4000<=rate<=44100:
        raise ValueError("expected mono MADP v4")
    start = read("<I", data, 28)[0]
    coeffs = read("<16h", data, 52)
    out = [0, 0]
    for p in range(start, len(data)-7, 8):
        pred, exp = divmod(data[p], 16)
        if pred>=8:
            raise ValueError("invalid MADP predictor")
        a, b = coeffs[pred*2:pred*2+2]
        for val in data[p+1:p+8]:
            for nibble in divmod(val, 16):
                delta = ((nibble ^ 8)-8) << exp
                sample = delta + ((a*out[-1]+b*out[-2]+1024) >> 11)
                out.append(max(-32768, min(32767, sample)))
    if len(out)-2 < count:
        raise ValueError("short audio")
    return rate, out[2:count+2]


def door_pcm(data):
    rate, samples=mono_pcm(data)
    if rate!=16000:
        raise ValueError("unexpected door sound rate")
    return pack(f"<{len(samples)}h", *samples)


def effects(assets,append):
    # Native-rate PCM. One table of pack-relative offsets, lengths and Q16
    # increments keeps the device mixer independent of source sample rate.
    table=bytearray()
    for name,peak in CUES.items():
        rate,samples=mono_pcm(assets[name,"MCA"])
        level=max(map(abs,samples))
        if not level or len(samples)>=65535:
            raise ValueError(f"invalid combat cue {name}")
        raw=pack(f"<{len(samples)}h",*(round(n*peak/level) for n in samples))
        table.extend(pack("<3I",append(raw),len(samples),round(rate*65536/44100)))
    return append(table)


# Native top levels with a visible payoff at PSP resolution. Compare the
# same cameras, meshes and smaller levels via tools/texture_study.py. Names
# are full MRL paths, including the stage namespace and texture type.
DETAILED_MAPS=frozenset("model/stage/s1/textures/"+name+"_BM" for name in (
    "s101_sky","s100_055","s100_016","s100_022","s100_043","s100_049","s100_040","s100_041"))


def world_limit(path):
    return 512 if path in DETAILED_MAPS else 256


def world_mips(width,height):
    """Keep the smaller levels when adding the native 512 texel level."""
    return 4 if max(width,height)>256 else 3


def fan_tracks(timeline):
    duration=timeline["duration"]
    rows=[]
    for node in timeline["nodes"]:
        f=node["fields"]
        if f.get("mpModel")!=surfaces.ROOT+"scr01/Fan":
            continue
        keys=node["curves"].get("mAngle",[])
        if (node["name"]!=f"Fan{len(rows):02}" or f.get("mDrawMode")!=9 or
                len(keys)!=2 or "mPos" not in f or duration!=240 or
                [k["frame"] for k in keys]!=[0,duration-1] or
                any(k["mode"]!=3 or k["value"][0] or k["value"][1] for k in keys) or
                keys[0]["value"][2] or not 0<keys[1]["value"][2]<64):
            raise ValueError("unexpected fan orientation or animation")
        rows.append((*[.01*c for c in f["mPos"]],keys[1]["value"][2]))
    if len(rows)!=3:
        raise ValueError("missing fan placements")
    return rows


def fan_bank(stage,append,store):
    """One room-local rotor mesh with three independent Z-axis clips."""
    timeline=stage.info["schedule"]
    transforms=fan_tracks(timeline)
    path=surfaces.ROOT+"scr01/Fan"
    mod=stage.model("Fan")
    rec,=read("<I",mod,52)
    if (read("<I",mod,rec+20)[0],mod[rec+10])!=(0x6180300a,32):
        raise ValueError("unverified rotating prop layout")
    (key,verts,idx),=groups(mod)
    material=surfaces.records(stage.get(path,"MRL"))[key]
    bm,=[s["path"] for s in material["slots"] if s["role"]=="BM"]
    mm,=[s["path"] for s in material["slots"] if s["role"]=="MM"]
    if mm!=bm[:-2]+"MM":
        raise ValueError("mismatched fan material")
    tex,mask=stage.get(bm,"TEX"),stage.get(mm,"TEX")
    pixels=bytearray()
    for level in (1,2,3):
        w,h,mip=props.painted_surface(tex,mask,level,"Fan")
        if w!=h or w!=256>>level:
            raise ValueError("unexpected rotor texture")
        pixels.extend(mip)
    data=static_vertices(mod,verts)
    for k in range(0,len(data),24):
        color,x,y,z=read("<I3f",data,k+8)
        if not x*x+y*y<=.51**2 or not -.16<=z<=.05:
            raise ValueError("rotor outside local swept volume")
        q=color&255
        pack_into("<I",data,k+8,surfaces.rgba((q*.45,q*.67,q*.70)))
    triangles=sum(len(set(t))==3 for t in zip(idx,idx[1:],idx[2:]))
    # Only the group count names submitted indices. The global strip
    # allocation also accounts for the degenerate tail and alignment.
    nv,capacity,faces=read("<3I",mod,12)
    if (len(verts),triangles)!=(nv,faces) or len(idx)>capacity:
        raise ValueError("rotor geometry disagrees with model")
    stage.info["fans"]=dict(model=path,material=key,base=bm,mask=mm,instances=transforms,
        vertices=len(verts),triangles=triangles,indices=len(idx),width=128,mips=3,
        packed_sha256=surfaces.digest(pixels))
    batch=pack("<11I",store(data,pages.MESH),store(pack(f"<{len(idx)}H",*idx),pages.MESH),
               store(pixels,pages.MAP),len(verts),len(idx),128,128,2,0,0,0)
    return append(pack("<4I",3,timeline["duration"],1,0)+
                  b"".join(pack("<4f",*row) for row in transforms)+batch)


def build(fp,manifest=None):
    assets = load(fp)
    blob = bytearray(pages.HEADER)
    pool = pages.Builder()
    textures = {}
    quality={}
    actor_manifest=[]

    def append(data):
        blob.extend(bytes(-len(blob) % 16))
        start = len(blob)
        blob.extend(data)
        return start

    def scene(models, room):
        batches = bytearray()
        player=room==0
        stage=None if player else assets[room,"STAGE"]
        if stage:
            stage.schedule(models)
            stage.info["zone"],nodes=assets[room,"ZONE"]
            lighting=illumination.stage_lights(nodes,room)
            rig_offset=illumination.actor_bank(nodes,append,stage.info["zone"]["environment"])
        for name in models:
            sky=name in surfaces.SKIES
            actor_path=f"model/chara/{name[:2]}/{name}/{name}"
            mod=assets[actor_path+".mod","FILE"] if player else stage.model(name)
            if player:
                mrl=assets[actor_path+".mrl","FILE"]
                bindings=surfaces.records(mrl)
                if mod!=assets[name,"MOD"]:
                    raise ValueError("ambiguous actor skeleton source")
            item = name in DETAIL
            if not item and player:
                rig_offset=rig(assets,name,append)
            selected = DETAIL[name] if item else ACTORS[name] if player else None
            for group,(key,verts,idx) in enumerate(groups(mod,selected)):
                variant = 0
                if item:
                    variant = CLOSE if name=="wp1800" else HELD
                elif player:
                    source_group=selected[group]
                    variant = HANDS.get(name,{}).get(source_group,0)
                    if name=="pl1010":
                        if source_group in LEAD_COMPACT:
                            variant=FAR_BODY
                        elif source_group in LEAD_DETAIL:
                            variant=NEAR_BODY
                        if variant in (FAR_BODY,NEAR_BODY):
                            record=read("<I",mod,52)[0]+48*source_group
                            if mod[record+7]!=(1 if variant==NEAR_BODY else 254):
                                raise ValueError("mismatched pl1010 body LOD")
                if player:
                    record=read("<I",mod,52)[0]+48*selected[group]
                    if not item and (read("<I",mod,record+20)[0],mod[record+10])!=(0xf606f017,36):
                        raise ValueError("unverified actor weight layout")
                    slots=bindings[key]["slots"]
                    path,=[s["path"] for s in slots if s["role"]=="BM"]
                    normal_path,=[s["path"] for s in slots if s["role"]=="NM"]
                    if normal_path!=path[:-2]+"NM":
                        raise ValueError("actor normal does not match material")
                    tex=assets[path+".tex","FILE"]
                    nm=assets[normal_path+".tex","FILE"]
                    atlas=None
                else:
                    path,tex,atlas=stage.material(name,group,key)
                base=Path(path).name
                scalp = name=="pl1010" and selected[group]==36
                cutout = base.endswith(("_hair00_BM","_net_BM")) and not scalp
                policy=None if player else stage.info["groups"][-1]["policy"]
                indexed=policy in ("decal","cutout")
                storage="pinned" if player and name!="em1000" else "paged"
                wet=player and name=="em1000"
                suit=player and name=="pl1010" and base=="pl1010_skin_BM"
                handle=path,surfaces.digest(tex),cutout,storage,wet,normal_path if player else None,indexed
                if handle not in textures:
                    limit=512 if player else world_limit(path)
                    def level(mip):
                        if player:
                            return actor_texture(assets,path,limit,cutout,mip)
                        return texture(tex,mip,limit,False)
                    if indexed:
                        width,height,_,_=mip_header(tex,0,limit)
                    else:
                        width,height,pixels=level(0)
                    desc = read("<I", tex, 8)[0]
                    original = max(desc >> 6 & 8191, desc >> 19)
                    skipped = max(0, original.bit_length()-limit.bit_length())
                    levels=3 if player else world_mips(width,height)
                    mips = min(levels-1, (desc & 63)-1-skipped)
                    if indexed:
                        width,height,pixels,quality[handle]=palette.indexed(tex,mips+1,limit)
                        mips|=surfaces.INDEXED
                    else:
                        for mip in range(1, mips+1):
                            pixels.extend(level(mip)[2])
                    if wet:
                        for level_id in range(1+mips):
                            mw,mh=width>>level_id,height>>level_id
                            response=surfaces.shine_mask(tex,nm,level_id,mw,mh)
                            pixels.extend(swizzle_t4(response,mw,mh))
                        mips|=surfaces.WET
                    if suit:
                        if (width,height,mips,cutout)!=(512,512,2,False):
                            raise ValueError("unverified suit response layout")
                        for level_id in range(1,2+mips):
                            mw,mh=width>>level_id,height>>level_id
                            response=surfaces.shine_mask(tex,nm,level_id,mw,mh)
                            pixels.extend(swizzle_t4(response,mw,mh))
                        mips|=surfaces.SUIT_MAP
                    ptr=append(pixels) if player and name!="em1000" else pool.store(pixels,pages.MAP)
                    textures[handle] = ptr, width, height, mips | (int(cutout)<<8)
                texoff, w, h, mips = textures[handle]
                # Body and sleeve groups only. Leave the face, hair and
                # swappable hands on the diffuse path even on shared maps.
                glossy=suit and selected[group] in (3,4,8)
                if glossy:
                    mips|=surfaces.SUIT_GLOSS
                if item:
                    data = attachment(mod,verts,assets[models[0],"MOD"])
                else:
                    data = bind_vertices(mod,verts) if player else static_vertices(mod,verts)
                if not player:
                    # The corridors need a tighter limit than the broad deck.
                    coords=surfaces.light_uv(mod,verts) if atlas else None
                    if room==5:
                        data,idx=lower_passage_mesh(data,idx,key,coords)
                    else:
                        edge=1e6 if sky else (1.85,1.65,1.15,1.25,None,1.25,1.25)[room-1]
                        data,idx=subdivide(data,idx,edge,coords=coords)
                    data=surfaces.illuminate(data,atlas,coords,room-1,sky,lighting)
                    if sky:
                        mips|=surfaces.SKY
                    if policy=="decal":
                        mips|=surfaces.DECAL
                    stage.info["groups"][-1].update(vertices=len(data)//24,indices=len(idx),
                                                    decoded_stride=24,width=w,height=h,mips=1+(mips&255),
                                                    platform="T8 / RGBA8888" if indexed else "swizzled RGB565",
                                                    palette=quality.get(handle),alignment=16)
                if player:
                    data,idx,reuse,rigid=compact(data,idx)
                    data=shade_links(data,reuse)
                    lookup=append(pack(f"<{len(reuse)}H",*reuse))
                    actor_manifest.append(dict(model=name,group=selected[group],material=key,
                        model_path=actor_path,model_sha256=surfaces.digest(mod),mrl_sha256=surfaces.digest(mrl),
                        texture=path,sha256=surfaces.digest(tex),source_vertices=len(verts),
                        normal=normal_path,normal_sha256=surfaces.digest(nm),response="T4" if wet else "T4/2" if glossy else None,
                        vertices=len(reuse),positions=len(set(reuse)),rigid_joint=rigid-1 if rigid else None,
                        shade_reuse=sum(v!=0 for v in data[11::32]),
                        extra_weights=sum(data[k+14]!=255 for k in range(0,len(data),32)),
                        fourth_weights=sum(data[k+14]!=255 and data[k+31]>0 for k in range(0,len(data),32)),
                        variant=variant,coverage=cutout,levels=(mips&255)+1,width=w,height=h))
                vo = append(data) if player else pool.store(data,pages.MESH)
                # Contiguous ranges per material let a run of visible cells share
                # one GE submission. Keep the cell's whole extent, including every
                # triangle that straddles the centroid partition.
                if player:
                    io=append(pack(f"<{len(idx)}H",*idx))
                    batches.extend(pack("<11I",vo,io,texoff,len(reuse),len(idx),
                                        w,h,mips|variant,lookup,rigid,0))
                    continue
                xyz=[read("<3f", data, j+12) for j in range(0,len(data),24)]
                width=3
                vertical=max(y for x,y,z in xyz)-min(y for x,y,z in xyz)>5
                cells={}
                for j in range(0,len(idx),3):
                    tri=idx[j:j+3]
                    tile=tuple(sum(xyz[k][ax] for k in tri)//(3*width) for ax in (2,0))
                    if vertical:
                        tile=(tile[0],sum(xyz[k][1] for k in tri)//7.5,tile[1])
                    cells.setdefault((0,) if sky else tile,[]).extend(tri)
                # Alternating X/Z/Y runs keep the tall shaft and its decks
                # spatially adjacent without per-frame index copying.
                order=passage_order if room==5 and not sky else None
                ranges=[cells[t] for t in sorted(cells,key=order)]
                all_ids=[i for cell in ranges for i in cell]
                io=pool.store(pack(f"<{len(all_ids)}H",*all_ids),pages.MESH)
                first=0
                for sub in ranges:
                    if len(sub)>65535 or len(sub)%3:
                        raise ValueError("bad world cell index count")
                    axes=list(zip(*(xyz[k] for k in sub)))
                    extent=append(pack("<6f", *map(min,axes), *map(max,axes)))
                    batches.extend(pack("<11I",vo,io,texoff,len(xyz),len(sub),w,h,mips,
                                        first,len(all_ids),extent))
                    first+=len(sub)
        floor = walls = b""
        chart_count = bins = 0
        if room:
            # Stably defer translucent markings until all surfaces that can
            # occlude them are in the depth buffer, keeping each run intact.
            rows=(batches[i:i+44] for i in range(0,len(batches),44))
            batches=b"".join(sorted(rows,key=lambda row:bool(read("<I",row,28)[0]&surfaces.DECAL)))
            stage.info["groups"].sort(key=lambda g:g["policy"]=="decal")
            floor=collision(stage.collision("f"),False)
            # All rooms use wall-mounted details. Starting at the storeroom
            # also fill the gaps in the shell with freestanding obstructions.
            visible=[stage.model(n) for n in models if n not in surfaces.SKIES and n!="Jihanki"]
            shell=stage.collision("w")
            walls = collision(shell,True,visible,fill=room>=4)
            chart_count = len(collision(shell, True))//24
            bins = append(wall_bins(walls))
        print(models, len(batches)//44, 'draws', len(floor)//36, 'floors', len(walls)//24, 'walls')
        return append(pack("<8I", len(batches)//44, append(floor), len(floor)//36,
                           append(walls), len(walls)//24, bins, chart_count, rig_offset) + batches)

    rooms = [scene(models, i+1) for i, models in enumerate(ROOMS)]
    actors = [scene((n,*ITEMS.get(n,())),0) for n in ACTORS]
    pcm = door_pcm(assets["door", "MCA"])
    offset = append(pcm)
    cues=effects(assets,append)
    portals,release,identity=props.convert(fp,append,pool.store,[assets[i,"ZONE"][1] for i in range(1,8)])
    sheet,interface=lettering.convert(assets)
    fans=fan_bank(assets[2,"STAGE"],append,pool.store)
    pack_into("<3I",blob,80,append(sheet),release,fans)
    layout=pool.finish(blob,rooms,actors,portals,[(fans+64,1<<1)])
    if manifest is not None:
        manifest.update(interface=interface,portals=identity,stream=layout,actors=actor_manifest,stages=[assets[i,"STAGE"].info for i in range(1,8)])
    pack_into("<4s15I", blob, 0, b"EP15", *rooms, *actors, offset, len(pcm)//2, len(blob), cues, portals)
    pages.validate(blob)
    print(len(blob),"bytes.",layout["resident_bytes"],"resident and",layout["pool_bytes"],"stream arena")
    return blob


if __name__ == "__main__":
    with Path(sys.argv[1]).open("rb") as fp:
        out=Path(sys.argv[2])
        manifest={}
        data=build(fp,manifest)
        out.with_suffix(".json").write_text(json.dumps(manifest,indent=2)+"\n")
        out.write_bytes(data)
