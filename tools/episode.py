"""Build the Episode 1 route from the supplied US card's stage and player data."""
from motion import BANKS, rig, bind_vertices, attachment
from pathlib import Path
from struct import pack, pack_into, unpack_from as read
from math import floor
import csv
import sys
import zlib

from card import check_image, files, members
from cook import materials, texture

ROOMS = (("Kanpan", "Kanpan2"), ("Souko1", "Souko1_oku"), ("Rouka1",),
         ("Souko2",), ("Rouka2",), ("Shokudo",), ("Galley",))
# Lower detail body, accessories and hands. Use the separate opaque scalp
# and cutout strands for Jill. The combined distant LOD shows holes up close.
PLAYER = (8, 9, 10, 11, 21, 36, 28, 30, 32, 34, 17, 24, 23)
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
    for f in files(fp):
        if f.name in {f"archive/model/stage/s1/s100/s100_{i}_scroll.arc" for i in range(1,8)}:
            for entry, _, data in members(f, fp):
                if data[:4] in (b"MOD\0", b"MRL\0", b"TEX\0"):
                    assets[Path(entry.name).name, data[:3].decode()] = data
        if ((f.ext in (".tex",".mod",".mrl") and
             (any("/"+n+"/" in f.name for n in ACTORS) or
              Path(f.name).stem in DETAIL or Path(f.name).stem.removesuffix("_BM") in DETAIL or
              Path(f.name).stem in ("pl1020_skin_BM","pl1020_skin_NM","em1000_02_BM","em1000_02_NM"))) or
             (f.ext==".lmt" and Path(f.name).stem in BANKS)):
            assets[Path(f.name).stem, f.ext[1:].upper()] = f.read(fp)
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
                                    (0x3f78800c, 32), (0x82917009, 24), (0xf606f017, 36), (0x43fb3015, 32)}:
            raise ValueError("unsupported vertex format")
        pos = names + ((flags >> 12) & 4095)*128
        key = zlib.crc32(mod[pos:pos+128].split(b"\0")[0]) ^ 0xffffffff
        verts = [vb + stream + k*stride for k in range(start, start+nv)]
        indices = [k-start for k in read(f"<{num}H", mod, ib+2*first)]
        if min(indices) < 0 or max(indices) >= nv:
            raise ValueError("bad group index")
        yield key, verts, indices


def collision(mod, walls, visible=()):
    """Reduce standing faces to bounded XZ edges. Keep the height of each edge."""
    output = []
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
                if hi-lo < (.28 if mesh is not mod else .1):
                    continue
                # A jamb may have three distinct XZ projections. Test distance
                # from its longest horizontal span instead of vertex equality.
                a,b,c=sorted((x,z) for x,y,z in points)
                def dist(pair):
                    (x,z),(X,Z)=pair
                    return (X-x)**2+(Z-z)**2
                start,end=max(((a,b),(b,c),(a,c)),key=dist)
                length=dist((start,end))**.5
                if length < (.25 if mesh is not mod else .001):
                    continue
                area=abs((b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1]))
                # Sloping trim can span an entire staircase but measure only
                # centimetres vertically. Use its actual vertical thickness.
                (x,y,z),(X,Y,Z),(u,v,w)=points
                thickness=max(abs((Y-y)*(u-x)-(v-y)*(X-x)),
                              abs((Y-y)*(w-z)-(v-y)*(Z-z)))/length
                if mesh is not mod and thickness<.24:
                    continue
                if area>length*.025:
                    continue
                output.append(pack("<6f",*start,*end,lo,hi))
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
        indices.extend(sorted(cell))
        offsets.append(257+len(indices))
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


def subdivide(data, indices, max_edge):
    """Split long edges offline to stay within the GE's projected vertex range."""
    vertices = [read("<ffIfff", data, p) for p in range(0, len(data), 24)]
    midpoints = {}
    result = []

    def dist2(a, b):
        u, v = vertices[a], vertices[b]
        return sum((u[i]-v[i])**2 for i in (3, 4, 5))

    def add(a, b, c):
        ab, bc, ca = dist2(a, b), dist2(b, c), dist2(c, a)
        if max(ab, bc, ca) < max_edge**2:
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
            point[2] = 0xff000000 | (((u[2]&255)+(v[2]&255))//2)*0x010101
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


def galley_lights(data):
    """Low ambient fill and a cool pool around the rear galley counter."""
    data=bytearray(data)
    for i in range(0,len(data),24):
        tint,x,y,z=read("<I3f",data,i+8)
        fill=(tint&255)*.56
        wall=1/(1+((x+3.4)/1.4)**2+((y+3.92)/.82)**2+((z-143.7)/1.1)**2)
        overhead=1/(1+((x+2.4)/2.4)**2+((y+3.1)/1.4)**2+((z-137.8)/2.5)**2)
        r,g,b=[min(255,int(fill+overhead*42+c*wall)) for c in (32,210,214)]
        pack_into("<I",data,i+8,0xff000000|(b<<16)|(g<<8)|r)
    return data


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


def actor_texture(assets,base,limit,cutout,mip):
    original=texture(assets[base,"TEX"],mip,limit,cutout)
    if base in ("pl1010_skin_BM","pl1020_skin_BM","em1000_BM","em1000_02_BM"):
        normal=texture(assets[base[:-2]+"NM","TEX"],mip,limit)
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


def build(fp):
    assets = load(fp)
    blob = bytearray(64)
    textures = {}

    def append(data):
        blob.extend(bytes(-len(blob) % 16))
        start = len(blob)
        blob.extend(data)
        return start

    def scene(models, room):
        batches = bytearray()
        for name in models:
            mod = assets[name, "MOD"]
            bindings = materials(assets[name, "MRL"])
            player = room == 0
            item = name in DETAIL
            if not item:
                rig_offset = rig(assets,name,append) if player else 0
            selected = DETAIL[name] if item else ACTORS[name] if player else None
            for group,(key,verts,idx) in enumerate(groups(mod,selected)):
                variant = 0
                if item:
                    variant = CLOSE if name=="wp1800" else HELD
                elif player:
                    variant = HANDS.get(name,{}).get(selected[group],0)
                base = Path(bindings[key]).name
                scalp = name=="pl1010" and selected[group]==36
                cutout = base.endswith(("_hair00_BM","_net_BM")) and not scalp
                if (base,cutout) not in textures:
                    tex = assets[base, "TEX"]
                    limit = 512 if player else 256
                    width, height, pixels = actor_texture(assets,base,limit,cutout,0)
                    desc = read("<I", tex, 8)[0]
                    original = max(desc >> 6 & 8191, desc >> 19)
                    skipped = max(0, original.bit_length()-limit.bit_length())
                    mips = min(2, (desc & 63)-1-skipped)
                    for mip in range(1, mips+1):
                        pixels.extend(actor_texture(assets,base,limit,cutout,mip)[2])
                    textures[base,cutout] = append(pixels), width, height, mips | (int(cutout)<<8)
                texoff, w, h, mips = textures[base,cutout]
                if item:
                    data = attachment(mod,verts,assets[models[0],"MOD"])
                else:
                    data = bind_vertices(mod,verts) if player else static_vertices(mod,verts)
                if not player:
                    # The corridors need a tighter limit than the broad deck.
                    data, idx = subdivide(data, idx, (1.85,1.65,1.15,1.25,1.38,1.25,1.25)[room-1])
                if room==7:
                    data=galley_lights(data)
                vo = append(data)
                # Cull groups of nearby triangles without duplicating the vertex buffer.
                cells = {}
                if player:
                    cells[None] = idx
                else:
                    xyz = [read("<3f", data, j+12) for j in range(0,len(data),24)]
                    for j in range(0, len(idx), 3):
                        tri = idx[j:j+3]
                        tile = tuple(sum(xyz[k][ax] for k in tri)//18 for ax in (0,2))
                        cells.setdefault(tile, []).extend(tri)
                for sub in cells.values():
                    if len(sub)>65535:
                        raise ValueError("GE index count exceeds 16 bits")
                    io = append(pack(f"<{len(sub)}H", *sub))
                    x = z = radius = 0
                    if not player:
                        xs, _, zs = zip(*(xyz[k] for k in sub))
                        x, z = (min(xs)+max(xs))/2, (min(zs)+max(zs))/2
                        radius = max((a-x)**2+(b-z)**2 for a,b in zip(xs,zs))**.5+.01
                    batches.extend(pack("<8I3f", vo, io, texoff, len(verts) if player else len(xyz),
                                        len(sub), w, h, mips|variant, x, z, radius))
        floor = walls = b""
        chart_count = bins = 0
        if room:
            floor = collision(assets[f"s100_scr_f{room}", "MOD"], False)
            # Complement the simplified walls with actual cabinets, vertical
            # bulkheads and shelf faces from the rooms beyond the first hatch.
            visible = [assets[name,"MOD"] for name in models] if room>=4 else []
            shell = assets[f"s100_scr_w{room}", "MOD"]
            walls = collision(shell, True, visible)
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
    pack_into("<4s14I", blob, 0, b"EP04", *rooms, *actors, offset, len(pcm)//2, len(blob), cues)
    print(len(blob), "bytes including", len(textures), "textures")
    return blob


if __name__ == "__main__":
    with Path(sys.argv[1]).open("rb") as fp:
        Path(sys.argv[2]).write_bytes(build(fp))
