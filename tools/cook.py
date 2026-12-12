"""Convert one known static MOD + MRL pair into a PSP GU scene."""
from pathlib import Path
from struct import pack, pack_into, unpack_from
import sys
import zlib
from card import check_image, files, members

ARCHIVE = "archive/model/stage/s1/s100/s100_1_scroll.arc"
MODEL = "model/stage/s1/s100/scr01/Kanpan"
MODIFIERS = ((2, 8), (5, 17), (9, 29), (13, 42), (18, 60), (24, 80),
             (33, 106), (47, 183))


def etc_block(bits):
    """Decode little-endian PICA ETC1 RGB, in row order. Alpha handled separately."""
    colors = [[], []]
    for shift in (56, 48, 40):
        byte = bits >> shift & 255
        if bits & (1 << 33):
            first = byte >> 3
            second = first + ((byte & 7) ^ 4) - 4
            if not 0 <= second < 32:
                raise ValueError("invalid differential ETC1 block")
            colors[0].append((first << 3) | (first >> 2))
            colors[1].append((second << 3) | (second >> 2))
        else:
            colors[0].append((byte >> 4) * 17)
            colors[1].append((byte & 15) * 17)
    for y in range(4):
        for x in range(4):
            half = (y if bits & (1 << 32) else x) >> 1
            table = bits >> (37 - 3*half) & 7
            i = 4*x + y
            delta = MODIFIERS[table][bits >> i & 1]
            if bits >> (i+16) & 1:
                delta = -delta
            yield tuple(min(255, max(0, c + delta)) for c in colors[half])


def mip(tex, extra=0, limit=128):
    if len(tex)<20 or extra<0 or limit<8:
        raise ValueError("truncated TEX or invalid mip")
    desc = unpack_from("<I", tex, 8)[0]
    levels, width, height = desc & 63, desc >> 6 & 8191, desc >> 19
    fmt = tex[13]
    if tex[:5] != b"TEX\0\xa5" or fmt not in (11, 12) or not levels:
        raise ValueError("unexpected stage TEX")
    level = 0
    while max(width, height) > limit:
        width //= 2
        height //= 2
        level += 1
    width >>= extra
    height >>= extra
    level += extra
    if level >= levels or min(width, height) < 8 or width % 8 or height % 8:
        raise ValueError("no suitable mip")
    header=16+4*levels
    if header>len(tex) or width&(width-1) or height&(height-1):
        raise ValueError("invalid TEX extent")
    offsets=unpack_from(f"<{levels}I",tex,16)
    if offsets[0] or any(a>=b for a,b in zip(offsets,offsets[1:])):
        raise ValueError("invalid TEX mip offsets")
    p=header+offsets[level]
    end=header+offsets[level+1] if level+1<levels else len(tex)
    if end>len(tex) or p+width*height//(2 if fmt==11 else 1)>end:
        raise ValueError("truncated TEX mip")
    return width,height,fmt,p


def decode(tex,extra=0,limit=8192):
    """Full RGB and independent A4, before platform quantization."""
    w,h,fmt,p=mip(tex,extra,limit)
    pixels=bytearray(w*h*3)
    coverage=bytearray([15])*(w*h)
    for y in range(0,h,8):
        for x in range(0,w,8):
            for quadrant in range(4):
                if fmt==12:
                    alpha,=unpack_from("<Q",tex,p)
                    p+=8
                for i,rgb in enumerate(etc_block(unpack_from("<Q",tex,p)[0])):
                    j=(y+4*(quadrant//2)+i//4)*w+x+4*(quadrant%2)+i%4
                    pixels[3*j:3*j+3]=bytes(rgb)
                    if fmt==12:
                        coverage[j]=(alpha>>(4*((i%4)*4+i//4)))&15
                p+=8
    return w,h,pixels,coverage


def swizzle_t4(coverage,width,height):
    """Pack low-nibble-first, 16 bytes by 8 rows per PSP swizzle tile."""
    if (width<=0 or height<=0 or width%32 or height%8 or
            len(coverage)!=width*height):
        raise ValueError("bad T4 dimensions")
    result=bytearray(width*height//2)
    for y in range(height):
        for x in range(0,width,2):
            a,b=coverage[y*width+x:y*width+x+2]
            if a>15 or b>15:
                raise ValueError("not a 4-bit sample")
            dest=((y//8)*(width//32)+x//32)*128+(y%8)*16+x%32//2
            result[dest]=a|b<<4
    return result


def texture(tex, extra=0, limit=128, cutout=False):
    width,height,fmt,p=mip(tex,extra,limit)
    # Both PICA macrotiles and a PSP swizzled 16-bit tile cover 8x8 texels.
    # Hair cards and netting use coverage. Other base maps can encode
    # material parameters in A4 and must stay opaque.
    if cutout and fmt!=12:
        raise ValueError("missing ETC1A4 coverage")
    result = bytearray()
    for _ in range(width * height // 64):
        tile = bytearray(128)
        for quadrant in range(4):
            if fmt == 12:
                alpha = unpack_from("<Q", tex, p)[0]
                p += 8
            bits = unpack_from("<Q", tex, p)[0]
            p += 8
            for i, (r, g, b) in enumerate(etc_block(bits)):
                x = (quadrant % 2)*4 + i % 4
                y = (quadrant // 2)*4 + i // 4
                rgb = (r >> 3) | ((g >> 2) << 5) | ((b >> 3) << 11)
                if cutout:
                    coverage = (alpha >> (4*((i%4)*4+i//4))) & 15
                    rgb = (r>>3) | ((g>>3)<<5) | ((b>>3)<<10) | ((coverage>=7)<<15)
                pack_into("<H", tile, (8*y + x)*2, rgb)
        result.extend(tile)
    return width, height, result


def materials(mrl):
    magic, version, count, tex_count, _, names, records = unpack_from("<4s6I", mrl)
    if (magic, version) != (b"MRL\0", 32):
        raise ValueError("expected MRL v32")
    paths = [None]
    for p in range(names, names + 76 * tex_count, 76):
        paths.append(mrl[p+12:p+76].split(b"\0")[0].replace(b"\\", b"/"))
    bindings = {}
    for p in range(records, records + 60*count, 60):
        key = unpack_from("<I", mrl, p+4)[0]
        start = unpack_from("<I", mrl, p+52)[0]
        for cmd in range(start, start + 12*mrl[p+24], 12):
            if mrl[cmd] & 15 == 3:
                name = paths[unpack_from("<I", mrl, cmd+4)[0]]
                if name and name.endswith(b"_BM"):
                    bindings[key] = name.decode()
    return bindings


def cook(fp):
    check_image(fp)
    archive = next(f for f in files(fp) if f.name == ARCHIVE)
    assets = {(e.name, data[:4]): data for e, _, data in members(archive, fp)}
    mod = assets[MODEL, b"MOD\0"]
    bindings = materials(assets[MODEL, b"MRL\0"])
    version, bones, groups, mats = unpack_from("<4H", mod, 4)
    if (version, bones, groups, mats) != (230, 0, 16, 16):
        raise ValueError("expected static Kanpan v230")
    names, records, vb, ib = unpack_from("<4I", mod, 48)
    center = unpack_from("<3f", mod, 64)
    blob = bytearray(pack("<4sIII", b"RPS2", groups, 0, 0) + bytes(groups * 32))
    cache = {}
    triangles = 0

    def append(data):
        blob.extend(bytes(-len(blob) % 16))
        offset = len(blob)
        blob.extend(data)
        return offset

    for i in range(groups):
        p = records + 48*i
        count, flags = unpack_from("<HI", mod, p+2)
        mat = (flags >> 12) & 4095
        name = mod[names+mat*128:names+(mat+1)*128].split(b"\0")[0]
        base = bindings[zlib.crc32(name) ^ 0xffffffff]
        if base not in cache:
            source = assets[base, b"TEX\0"]
            w, h, pixels = texture(source)
            for mip in (1, 2):
                pixels.extend(texture(source, mip)[2])
            cache[base] = (append(pixels), w, h)
        tex, w, h = cache[base]
        stride = mod[p+10]
        start, stream, layout, first, num = unpack_from("<5I", mod, p+12)
        if (layout, stride) not in {(0x1289500d, 28), (0x742d900e, 32),
                                    (0x59dc400b, 28), (0x3f78800c, 32)}:
            raise ValueError("unknown vertex layout")
        vertices = bytearray()
        for j in range(start, start + count):
            pos = vb + stream + stride*j
            x, y, z, nx, ny, nz, u, v = unpack_from("<3f3bx2f", mod, pos)
            # One baked directional term substitutes for the original material passes.
            light = max(92, min(255, int(166 + (.32*nx + .75*ny + .42*nz))))
            color = 0xff000000 | light * 0x010101
            vertices.extend(pack("<ffIfff", u, v, color, (x-center[0])*.01,
                                 (y-center[1])*.01, (z-center[2])*.01))
        indices = [k-start for k in unpack_from(f"<{num}H", mod, ib+2*first)]
        if not (0 <= min(indices) <= max(indices) < count):
            raise ValueError("index outside group")
        triangles += sum(len(set(t)) == 3 for t in zip(indices, indices[1:], indices[2:]))
        vo, io = append(vertices), append(pack(f"<{num}H", *indices))
        pack_into("<8I", blob, 16+32*i, vo, io, tex, count, num, w, h, 0)
    pack_into("<II", blob, 8, len(blob), triangles)
    print(f"{len(blob)} bytes, {groups} strips, {triangles} non-degenerate index triples, "
          f"{len(cache)} base maps, {sum(2*w*h*21//16 for _,w,h in cache.values())} texture bytes")
    return blob


if __name__ == "__main__":
    with Path(sys.argv[1]).open("rb") as fp:
        result = cook(fp)
    Path(sys.argv[2]).write_bytes(result)
