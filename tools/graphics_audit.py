"""Inventory the EP04 graphics workload. Offline only, no rendering or hardware timing."""
import argparse
from collections import Counter, defaultdict
import csv
import hashlib
import json
from math import ceil, cos, floor, hypot, sin
from pathlib import Path
import re
import shutil
from statistics import mean, median
from struct import pack, unpack_from as read
import subprocess

import card
from cook import etc_block
import episode
import graphics_review
import motion


def digest(data):
    return hashlib.sha256(data).hexdigest()


def palette_trial(influences, strip):
    """Greedy palette cost only. Keep each existing material and variant separate."""
    triangles = []
    for tri in zip(strip,strip[1:],strip[2:]):
        ids = set(tri)
        if len(ids)<3:
            continue
        bones = set().union(*(influences[v] for v in ids))
        if len(bones)>8:
            raise ValueError("triangle exceeds the GE palette")
        triangles.append((ids,bones))
    bins = []
    for ids,bones in sorted(triangles,key=lambda t:-len(t[1])):
        candidates = [(len(ids-v),len(bones-b),i) for i,(v,b) in enumerate(bins)
                      if len(bones|b)<=8]
        if candidates:
            verts, joints = bins[min(candidates)[2]]
            verts.update(ids)
            joints.update(bones)
        else:
            bins.append((ids,bones))
    referenced = set().union(*(v for v,b in bins))
    return dict(joints=len(set().union(*(b for v,b in bins))),triangles=len(triangles),
                referenced=len(referenced),palettes=[len(b) for v,b in bins],
                duplicate_vertices=sum(len(v) for v,b in bins)-len(referenced))


def pack_ledger(data):
    """Deduplicate shared vertices and textures by offset, account for all alignment gaps."""
    magic, *scenes, audio, samples, size, cues = read("<4s14I", data)
    if magic != b"EP04" or size != len(data):
        raise ValueError("expected a complete Episode 1 EP04 pack")
    spans = {}

    def add(offset, n, group):
        if not n:
            return
        if offset % 16 or offset < 0 or n < 0 or offset + n > size:
            raise ValueError(f"bad EP04 extent for {group}")
        if spans.setdefault(offset, (n, group)) != (n, group):
            raise ValueError("inconsistent shared extent")

    add(0, 64, "directories")
    add(audio, 2*samples, "audio")
    add(cues, 12*len(episode.CUES), "audio")
    for i in range(len(episode.CUES)):
        p, count, _ = read("<3I", data, cues+i*12)
        add(p, 2*count, "audio")
    result, map_sets = [], []
    for j, p in enumerate(scenes):
        count, floor, nf, walls, nw, bins, _, rig = read("<8I", data, p)
        add(p, 32+44*count, "directories")
        add(floor, 36*nf, "collision")
        add(walls, 24*nw, "collision")
        if bins:
            add(bins, 2*read("<H", data, bins+512)[0], "collision")
        if rig:
            add(rig, 20+12*len(motion.MOTIONS), "directories")
            bones, = read("<I", data, rig)
            for i in range(len(motion.MOTIONS)):
                frames, palette, path = read("<3I", data, rig+20+12*i)
                add(palette, frames*bones*48, "joint_matrices")
                if path:
                    add(path, frames*8, "root_paths")
        textures, vertices, palettes = set(), set(), []
        indices = 0
        for i in range(count):
            vo, io, tex, nv, ni, w, h, flags = read("<8I", data, p+32+44*i)
            add(vo, nv*(32 if rig else 24), "bind_vertices" if rig else "world_vertices")
            add(io, ni*2, "actor_indices" if rig else "world_indices")
            if rig:
                weights = [read("<fHH",data,vo+32*v+24) for v in range(nv)]
                if any(a>=bones or b>=bones or not 0<=w<=1 for w,a,b in weights):
                    raise ValueError("invalid actor palette")
                influences = [{a,b} if w else {a} for w,a,b in weights]
                trial = palette_trial(influences,read(f"<{ni}H",data,io))
                palettes.append(dict(batch=i,variant=flags>>9,vertices=nv,**trial))
            n = sum(2*(w >> m)*(h >> m) for m in range(1+(flags & 255)))
            add(tex, n, "actor_maps" if rig else "world_maps")
            vertices.add(vo)
            textures.add(tex)
            indices += ni
        map_sets.append(textures)
        result.append(dict(name="+".join(episode.ROOMS[j]) if j<7 else motion.ACTORS[j-7],
                           batches=count, floors=nf, walls=nw, indices=indices, maps=len(textures),
                           vertex_bytes=sum(spans[v][0] for v in vertices),
                           texture_bytes=sum(spans[t][0] for t in textures)))
        if rig:
            result[-1].update(bones=bones,palette_trial=palettes)
    ledger = Counter()
    end = 0
    for p, (n, label) in sorted(spans.items()):
        gap = p-end
        if not 0 <= gap <= 15:
            raise ValueError(f"unaccounted data or overlap at {p}")
        ledger["padding"] += gap
        ledger[label] += n
        end = p+n
    if end != size or sum(ledger.values()) != size:
        raise ValueError("incomplete ledger")
    pair_costs = []
    for i in range(6):
        maps = map_sets[i] | map_sets[i+1]
        pair_costs.append(dict(rooms=[i,i+1],map_bytes=sum(spans[t][0] for t in maps),
                               geometry_bytes=sum(s["vertex_bytes"]+2*s["indices"]
                                                  for s in result[i:i+2])))
    hashes = sorted(digest(data[p:p+n]) for p,(n,kind) in spans.items() if kind=="world_maps")
    return dict(sha256=digest(data), bytes=size, by_type=ledger, scenes=result, world_map_hashes=hashes,
                adjacent_worlds=pair_costs)


def named_bindings(mrl):
    """Only count explicit named texture paths in commands used by a MOD group."""
    magic, version, count, n, _, names, records = read("<4s6I", mrl)
    if (magic, version) != (b"MRL\0", 32):
        raise ValueError("unsupported MRL")
    paths = [b""]+[mrl[p+12:p+76].split(b"\0")[0].replace(b"\\", b"/")
                    for p in range(names, names+76*n, 76)]
    bindings = {}
    for p in range(records, records+60*count, 60):
        key, = read("<I", mrl, p+4)
        start, = read("<I", mrl, p+52)
        bindings[key] = []
        for cmd in range(start, start+12*mrl[p+24], 12):
            if mrl[cmd] & 15 == 3:
                path = paths[read("<I", mrl, cmd+4)[0]]
                if path.startswith((b"model/", b"effect/")):
                    bindings[key].append(path.decode())
    return bindings


def base_info(tex):
    """Count A4 at native mip zero. Values can be masks or material controls."""
    desc, = read("<I",tex,8)
    levels, w, h = desc&63, desc>>6&8191, desc>>19
    info = dict(sha256=digest(tex), width=w, height=h, levels=levels, fmt=tex[13])
    if tex[13]==12:
        start = 16+4*levels+read("<I",tex,16)[0]
        if start+w*h>len(tex):
            raise ValueError("truncated ETC1A4 data")
        data = b"".join(tex[i:i+8] for i in range(start,start+w*h,16))
        values = Counter(k&15 for k in data)+Counter(k>>4 for k in data)
        info["alpha_histogram"] = [values[i] for i in range(16)]
    return info


def clut_trial(levels):
    """Census the current RGB565 representation, including the retained mip chain."""
    pixels = b"".join(payload for w,h,payload in levels)
    if not levels or any(len(payload)!=2*w*h for w,h,payload in levels):
        raise ValueError("incomplete RGB565 texture")
    # A T8 swizzle block covers 16 x 8 texels. Count a full 565 palette.
    cost = 512+sum(((w+15)//16*16)*((h+7)//8*8) for w,h,payload in levels)
    words = read(f"<{len(pixels)//2}H",pixels)
    counts = Counter(words)
    exact = len(counts)<=256
    if exact:
        palette = list(counts)
        lut = {word:i for i,word in enumerate(palette)}
        indices = bytes(lut[word] for word in words)
        if any(palette[i]!=word for i,word in zip(indices,words,strict=True)):
            raise ValueError("palette round trip failed")
    return dict(ep04_sha256=digest(pixels),unique_565=len(counts),exact=exact,
                top256_texels=sum(n for word,n in counts.most_common(256)),texels=len(words),
                index_and_palette_bytes=cost,delta_bytes=len(pixels)-cost)


def etc_rgb(tex):
    """Inspect ETC1 mip zero before any 16-bit conversion or material effects."""
    info = base_info(tex)
    w, h = info["width"], info["height"]
    if info["fmt"]!=11 or w%8 or h%8:
        raise ValueError("expected ETC1 texture")
    p = 16+4*info["levels"]+read("<I",tex,16)[0]
    pixels = bytearray(w*h*3)
    for y in range(0,h,8):
        for x in range(0,w,8):
            for q in range(4):
                for i, rgb in enumerate(etc_block(read("<Q",tex,p)[0])):
                    off = 3*((y+4*(q//2)+i//4)*w+x+4*(q%2)+i%4)
                    pixels[off:off+3] = bytes(rgb)
                p += 8
    return w,h,pixels


def collect_edges(edges,mod,vertices,indices):
    # Source units are centimetres. Match both endpoints on a millimetre grid.
    pos = [tuple(round(x*10) for x in read("<3f",mod,p)) for p in vertices]
    normals = [read("<3b",mod,p+12) for p in vertices]
    uv = [read("<2H",mod,p+24) for p in vertices]
    for tri in zip(indices,indices[1:],indices[2:]):
        if len(set(tri))<3:
            continue
        for a,b in zip(tri,tri[1:]+tri[:1]):
            if pos[a]>pos[b]:
                a,b=b,a
            if pos[a]!=pos[b]:
                edges[pos[a],pos[b]].add((uv[a],uv[b],normals[a],normals[b]))


def sample(values,w,h,u,v):
    x = min(w-1,max(0,u*w-.5))
    y = min(h-1,max(0,v*h-.5))
    i,j = floor(x),floor(y)
    fx,fy = x-i,y-j
    return sum(a*b*values[min(j+l,h-1)*w+min(i+k,w-1)]
               for k,a in enumerate((1-fx,fx)) for l,b in enumerate((1-fy,fy)))


def seam_summary(errors):
    return {key:dict(count=len(v),mean=round(mean(v),3),median=round(median(v),3))
            for key,v in errors.items() if v}


def seam_trial(edges,tex,pooled):
    """Check UV hypotheses by continuity across split vertices of smooth edges."""
    w,h,pixels = etc_rgb(tex)
    brightness = [sum(pixels[i:i+3])/3 for i in range(0,len(pixels),3)]
    errors = defaultdict(list)
    for choices in edges.values():
        if len(choices)!=2:
            continue
        a,b = choices
        if any(sum(x*y for x,y in zip(a[i],b[i]))<.93*127**2 for i in (2,3)):
            continue
        if max(abs(a[i][j]-b[i][j])*dim for i in (0,1) for j,dim in enumerate((w,h)))<2*32768:
            continue
        for scale,fx,fy in ((32768,0,1),(32767,0,1),(32768,0,0),(32768,1,0),(32768,1,1),(65535,0,1)):
            def value(edge,t):
                u,v = ((t*x+(1-t)*y)/scale for x,y in zip(*edge[:2]))
                return sample(brightness,w,h,1-u if fx else u,1-v if fy else v)
            key = f"{scale}/{'1-u' if fx else 'u'}/{'1-v' if fy else 'v'}"
            error = mean(abs(value(a,t)-value(b,t)) for t in (.25,.5,.75))
            errors[key].append(error)
            pooled[key].append(error)
    return dict(width=w,height=h,seams=seam_summary(errors))


def stage_report(entries, names, textures, pooled):
    assets = {(Path(e.name).name, d[:3]):d for e, _, d in entries}
    groups, layouts, roles = 0, Counter(), Counter()
    light_uv, wrap, source_vertices, triangles = [], 0, 0, 0
    base, large, alpha = set(), set(), set()
    edges = defaultdict(lambda:defaultdict(set))
    for name in names:
        mod = assets[name, b"MOD"]
        bindings = named_bindings(assets[name, b"MRL"])
        records, = read("<I", mod, 52)
        for i, (key, verts, idx) in enumerate(episode.groups(mod)):
            groups += 1
            source_vertices += len(verts)
            triangles += sum(len(set(t))==3 for t in zip(idx, idx[1:], idx[2:]))
            wrap += sum(any(u < 0 or u > 1 for u in read("<2f", mod, p+16)) for p in verts)
            for path in bindings[key]:
                role = "RTT" if path.startswith("effect/") else path.rsplit("_", 1)[-1]
                roles[role] += 1
                if role == "BM":
                    tex = assets[Path(path).name, b"TEX"]
                    if path not in textures:
                        info = base_info(tex)
                        skip = max(0,max(info["width"],info["height"]).bit_length()-9)
                        levels = [episode.texture(tex,m,256,False)
                                  for m in range(min(3,info["levels"]-skip))]
                        info["clut8"] = clut_trial(levels)
                        textures[path] = info
                    elif textures[path]["sha256"]!=digest(tex):
                        raise ValueError(f"conflicting stage textures for {path}")
                    desc, = read("<I", tex, 8)
                    base.add(path)
                    if max(desc >> 6 & 8191, desc >> 19)>256:
                        large.add(path)
                    if tex[13] == 12:
                        alpha.add(path)
                if role == "LM":
                    sig, = read("<I", mod, records+i*48+20)
                    layouts[f"{sig:08x}"] += 1
                    light_uv.extend(x for p in verts for x in read("<2H", mod, p+24))
                    collect_edges(edges[path],mod,verts,idx)
    lightmaps = {path:seam_trial(pairs,assets[Path(path).name,b"TEX"],pooled)
                 for path,pairs in edges.items()}
    return dict(groups=groups, named_textures=roles, distinct_base=len(base),
                large_base=len(large), base_with_a4=len(alpha), vertices=source_vertices,
                outside_unit_uv=wrap, strip_triangles=triangles, lm_layouts=layouts,
                lm_candidate_pairs=len(light_uv)//2, lightmaps=lightmaps,
                lm_word_range=[min(light_uv),max(light_uv)] if light_uv else None,
                other_models=sorted(k for k,t in assets if t==b"MOD" and k not in names))


def object_report(fp, files, scene, kind, name, arg):
    """Read observations for this revision. The candidate transforms need visual confirmation."""
    mod = files[f"model/chara/om/{name}/{name}.mod"].read(fp)
    mrl = files[f"model/chara/om/{name}/{name}.mrl"].read(fp)
    base, = set(episode.materials(mrl).values())
    tex = files[base+".tex"].read(fp)
    desc, = read("<I", tex, 8)
    v, bones, count, _, nv, _, triangles = read("<4H3I", mod, 4)
    rec, vb, ib = read("<3I", mod, 52)
    if v!=230 or not bones:
        raise ValueError(f"unexpected object {name}")
    origin = read("<3f", mod, 80)
    scale, = read("<f", mod, 128+88*bones)
    points, weights, strips = [], [], []
    for i in range(count):
        p = rec+48*i
        n, = read("<H", mod, p+2)
        first, stream, layout, start, total = read("<5I", mod, p+12)
        if (layout, mod[p+10]) != (0xd6784014, 28):
            raise ValueError("unexpected prop layout")
        ids = read(f"<{total}H", mod, ib+2*start)
        strips.append(sum(len(set(t))==3 for t in zip(ids, ids[1:], ids[2:])))
        for j in range(first, first+n):
            pos = vb+stream+28*j
            points.append(tuple(.01*(x+scale*u) for x,u in zip(origin, read("<3f", mod, pos))))
            weights.append(read("<4B", mod, pos+24))
    if (len(points)!=nv or sum(strips)!=triangles or
            any(a>=bones or (y and b>=bones) or x+y!=255 for a,b,x,y in weights)):
        raise ValueError("inconsistent candidate prop interpretation")
    payload = scene["ep01_1_s100_"+arg]
    marker = kind.encode()+b"\0"
    offset = payload.index(marker)+len(marker)
    token, x, y, z, rx, ry, rz = read("<I6f", payload, offset)
    event = scene["ep01_1_s100_set_00_event"]
    pair = event.find(marker+b"\1\0\0\0"+name.encode()+b"\0")
    return dict(kind=kind, event_pair_offset=pair if pair>=0 else None, arg=arg,
                arg_position_offset=offset+4, token=f"{token:08x}",
                candidate_position_m=[round(.01*v,5) for v in (x,y,z)],
                next_three_floats=[round(v,6) for v in (rx,ry,rz)],
                vertices=nv, triangles_by_strip=strips, bones=bones,
                candidate_bounds_m=[[round(min(ax),4),round(max(ax),4)] for ax in zip(*points)],
                secondary_weights=sum(y!=0 for a,b,x,y in weights),
                invalid_if_actor_root_removed=sum(a>=bones-1 or (y!=0 and b>=bones-1)
                                                for a,b,x,y in weights),
                base=base, tex_format=tex[13], tex_size=[desc>>6&8191,desc>>19],
                tex_sha256=digest(tex))


def portal_report(fp, files, scene, out):
    """Test the hinge interpretation against independent, two-sided gameplay triggers."""
    with (out/"gates.csv").open() as f:
        doors = {(int(r["room"]),int(r["to"])):(float(r["x"]),float(r["z"]))
                 for r in csv.DictReader(f)}
    paired = {(i,j):((x+doors[j,i][0])/2,(z+doors[j,i][1])/2)
              for (i,j),(x,z) in doors.items() if i<j}
    event = scene["ep01_1_s100_set_00_event"]
    links = set(re.findall(rb"(uShipDoor\d+)\0\x01\0\0\0(om\d+)\0",event))
    arg = scene["ep01_1_s100_om02"]
    result = []
    for m in re.finditer(rb"(uShipDoor\d+)\0",arg):
        token, x, _, z, _, yaw, _ = read("<I6f",arg,m.end())
        name = f"om{token & 65535:04x}"
        if (m[1],name.encode()) not in links:
            raise ValueError("unverified door mapping")
        prefix = f"model/chara/om/{name}/{name}"
        mod = files[prefix+".mod"].read(fp)
        shell = files[prefix+"_scr00.mod"].read(fp)
        p, = read("<I",mod,52)
        layout, = read("<I",mod,p+20)
        centre = .005*(read("<f",shell,80)[0]+read("<f",shell,96)[0])
        a, b = .01*x+centre*cos(yaw),.01*z-centre*sin(yaw)
        error, rooms = min((hypot(a-u,b-v),ij) for ij,(u,v) in paired.items())
        result.append(dict(arg_position_offset=m.end()+4, kind=m[1].decode(), model=name,
                           layout=f"{layout:08x}/{mod[p+10]}", triangles=read("<I",mod,20)[0],
                           candidate_center_xz_m=[round(a,5),round(b,5)],
                           nearest_pair=rooms, distance_m=round(error,5)))
    return result


def prop_previews(fp, files, out):
    """Optional local-only mip-zero inspection, preserving source RGB before GU conversion."""
    if not shutil.which("ffmpeg"):
        return {}
    previews = {}
    for name in ("om1000","om1600"):
        root = f"model/chara/om/{name}/{name}"
        for paths in named_bindings(files[root+".mrl"].read(fp)).values():
            for path in paths:
                w,h,pixels = etc_rgb(files[path+".tex"].read(fp))
                file = name+"_"+Path(path).name+".png"
                subprocess.run(["ffmpeg","-v","error","-y","-f","rawvideo","-s",f"{w}x{h}",
                                "-pix_fmt","rgb24","-i","-","-frames:v","1",out/file],
                               input=pixels,check=True)
                previews[path] = file
    return previews


def edge_sweep(fp, stage, out):
    """Project the entire room, including normally culled and occluded triangles."""
    with (out/"views.csv").open() as f:
        views = [r for r in list(csv.reader(f))[1:] if r[1]=="4"]
    if not views:
        raise ValueError("no lower passage cameras in the replay")
    cameras = b"".join(pack("=15f", *map(float, r[2:])) for r in views)
    mod, = (d for e,_,d in card.members(stage,fp)
            if Path(e.name).name=="Rouka2" and d[:4]==b"MOD\0")
    groups = [(episode.static_vertices(mod,vs),idx) for _,vs,idx in episode.groups(mod)]
    results = []
    for edge in (1.38,1.6,2,2.5,3,4,6,None):
        cooked = [episode.subdivide(v,idx,edge or 1e6) for v,idx in groups]
        geometry = b"".join(data[24*j+12:24*j+24] for data,idx in cooked for j in idx)
        n = len(geometry)//36
        payload = pack("=II",len(views),n)+cameras+geometry
        hits, count, area, peak, candidates = subprocess.check_output([out/"guard"],input=payload).split()
        results.append(dict(edge_m=edge, triangles=n,
                            vertex_index_bytes=sum(len(v)+2*len(idx) for v,idx in cooked),
                            risk_frames=int(hits), triangle_frames=int(count),
                            peak_guard_candidates=int(candidates),
                            largest_area_px2=float(area),
                            peak_frame=int(views[int(peak)][0]) if int(hits) else None))
    return dict(room=4, cameras=len(views), results=results,
                note="Centred 4096 guard after near clip, >=0.5 px² in view. "
                     "No occlusion or GE rounding. Potential risk only, not missing pixels.")


def source_report(fp, out):
    card.check_image(fp)
    files = {f.name:f for f in card.files(fp)}
    rooms, textures, pooled = [], {}, defaultdict(list)
    for i, names in enumerate(episode.ROOMS,1):
        stage = files[f"archive/model/stage/s1/s100/s100_{i}_scroll.arc"]
        info = stage_report(card.members(stage, fp), names, textures, pooled)
        if i==5:
            sweep = edge_sweep(fp, stage, out)
        game = files[f"archive/game/stage/s100/s100_{i}_game.arc"]
        info["sidecars"] = [Path(e.name).name for e,_,d in card.members(game,fp)]
        rooms.append(info)
    archive = files["archive/game/scene/ep01_1_s100.arc"]
    scene = {Path(e.name).name:d for e,_,d in card.members(archive,fp)}
    ids = [("uShipDoor01","om1000","om02"),("uOMChainLock","om1600","om01"),
           ("uOMValveHandle","om1614","om02")]
    props = {n:object_report(fp,files,scene,k,n,a) for k,n,a in ids}
    maps = {k:digest(f.read(fp)) for k,f in files.items() if k.endswith("/om1600_BM.tex")}
    # Keep a maximum of three levels per texture for both variants. The first
    # must reconcile to EP04 before quoting any full-resolution projection.
    def cost(tex, limit):
        skip = max(0,max(tex["width"],tex["height"]).bit_length()-limit.bit_length())
        return sum(2*(tex["width"]>>i)*(tex["height"]>>i)
                   for i in range(skip,min(skip+3,tex["levels"])))
    world_costs = {str(size):sum(cost(t,size) for t in textures.values()) for size in (256,512)}
    return dict(sha256=card.SHA256, rooms=rooms, door_candidates=props, chain_maps=maps,
                portals=portal_report(fp,files,scene,out), previews=prop_previews(fp,files,out),
                lightmap_seams=seam_summary(pooled),
                edge_sweep=sweep, world_base=textures, world_16bit_bytes=world_costs)


def summarize(rows):
    if not rows:
        raise ValueError("missing measured frames")
    result = {"frames":len(rows)}
    for key in rows[0]:
        if key in {"frame","room","stage","fade","map","unlocked","near","ammo","hp","save"}:
            continue
        series = [r[key] for r in rows]
        values = sorted(series)
        result[key] = dict(p50=values[ceil(len(values)*.5)-1],
                           p95=values[ceil(len(values)*.95)-1], peak=values[-1],
                           first_peak_frame=rows[series.index(values[-1])]["frame"])
    return result


def trace_report(path, reference):
    with path.open() as f:
        rows = [{k:int(v) for k,v in row.items()} for row in csv.DictReader(f)]
    if not rows or any(r["frame"]!=i for i,r in enumerate(rows,1)) or rows[-1]["stage"]!=10:
        raise ValueError("incomplete probe")
    for r in rows:
        r["tex_flush_calls"] = r["tex_mode"]+r["tex_image"]
    locked = [r for r in rows if not r["unlocked"] and r["near"]==0]
    report = dict(all=summarize(rows), first_prompt=locked[0] if locked else None,
                  rooms=[summarize([r for r in rows if r["room"]==i]) for i in range(7)])
    if reference and (reference/"events.csv").is_file() and (reference/"route.txt").is_file():
        pairs = (reference/"route.txt").read_text().splitlines()[0].split()
        status = dict(zip(pairs[::2],map(int,pairs[1::2]),strict=True))
        with (reference/"events.csv").open() as f:
            events = list(csv.DictReader(f))
        # The full replay records seconds relative to frame 5. Check observable state,
        # not byte or pose identity across CPU architectures.
        differences = []
        for event in events:
            i = round(float(event["seconds"])*30)+4
            if not 0<=i<len(rows) or any(rows[i][k]!=int(event[k]) for k in ("room","ammo","hp")):
                differences.append(event["event"])
        report["ppsspp_crosscheck"] = dict(landmarks=len(events), differing_state=differences,
            same_frames=status["frames"]==len(rows),
            same_world_peak=status["peak_world_triangles"]==report["all"]["world_triangles"]["peak"])
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("--reference", type=Path, default=Path("build/memstick"))
    args = parser.parse_args()
    out = Path("build/graphics-audit")
    ledger = pack_ledger(Path("build/Episode1/episode.bin").read_bytes())
    with (out/"trace.csv").open("wb") as trace:
        subprocess.run([out/"probe"],stdout=trace,check=True)
    probe = trace_report(out/"trace.csv",args.reference)
    with args.image.open("rb") as fp:
        src = source_report(fp, out)
    hashes = sorted(t["clut8"]["ep04_sha256"] for t in src["world_base"].values())
    if (src["world_16bit_bytes"]["256"] != ledger["by_type"]["world_maps"] or
            hashes!=ledger["world_map_hashes"]):
        raise ValueError("material census and EP04 world texture data differ")
    first = src["edge_sweep"]["results"][0]
    room = ledger["scenes"][4]
    if (3*first["triangles"]!=room["indices"] or
            first["vertex_index_bytes"]!=room["vertex_bytes"]+2*room["indices"] or
            src["edge_sweep"]["cameras"]!=probe["rooms"][4]["frames"]):
        raise ValueError("geometry sweep and current pack differ")
    result = dict(note="Host GU call counts only. No hardware time, GPU traffic or fragment counts.",
                  source=src, pack=ledger, probe=probe)
    path = out/"audit.json"
    path.write_text(json.dumps(result,indent=2,allow_nan=False)+"\n")
    print(path, result["pack"]["bytes"], "bytes", result["probe"]["all"]["frames"], "frames")
    print("Full replay cross-check", result["probe"].get("ppsspp_crosscheck","unavailable"))
    graphics_review.generate(out,args.reference,result)


if __name__ == "__main__":
    main()
