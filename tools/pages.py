"""Plan immovable, aligned PSP extents for every adjacent pair, then split a local pack."""
from collections import defaultdict
import hashlib
from pathlib import Path
from struct import pack, pack_into, unpack_from as read
import sys
import zlib

MESH, MAP = 1, 2
PAGE_SIZE=24
HEADER=96
TOKEN=1 << 31


def simultaneous(mask,other):
    return (mask | (mask<<1) | (mask>>1)) & other


def layout(segments,order):
    """Place aligned ranges in the first gap shared by all of their rooms."""
    used=[]
    slots=[0]*len(order)
    for i in order:
        start=0
        size,mask=segments[i]["bytes"],segments[i]["mask"]
        for offset,length,other in sorted(used):
            if start+size<=offset:
                break
            if simultaneous(mask,other):
                start=max(start,offset+length)
        slots[i]=start
        used.append((start,size,mask))
    return max(off+size for off,size,_ in used),slots


def allocate(segments):
    """Try to keep a shared page across intervening rooms.

    Protect the busiest adjacent pair first. Place its long-lived pages
    before the temporary ones. Prefer this layout on a tie, but keep the
    original size-ordered solution whenever it needs less space. Extended
    lifetimes influence slot placement only, never what is fetched.
    """
    if not segments:
        raise ValueError("empty page plan")
    extended=[]
    for s in segments:
        mask=s["mask"]
        if not 0<mask<128 or s["bytes"]<=0 or s["bytes"]%64:
            raise ValueError("invalid page lifetime or size")
        first=mask&-mask
        extended.append(dict(mask=(1<<mask.bit_length())-first,bytes=s["bytes"],first=first))
    def cost(pair):
        return sum(s["bytes"] for s in extended if s["mask"]&pair)
    busiest=max((3<<i for i in range(6)),key=cost)
    ids=range(len(segments))
    priority=sorted(ids,key=lambda i:(not (extended[i]["mask"]&busiest),extended[i]["first"]))
    best,slots=layout(extended,priority)
    size,trial=layout(segments,sorted(ids,key=lambda i:-segments[i]["bytes"]))
    if size<best:
        best,slots=size,trial
    for segment,offset in zip(segments,slots):
        segment["slot"]=offset
    return best


class Builder:
    def __init__(self):
        self.chunks=[]

    def store(self,data,kind):
        if not data or kind not in (MAP,MESH):
            raise ValueError("invalid resource")
        self.chunks.append((data,kind))
        return TOKEN+len(self.chunks)-1

    def finish(self,blob,rooms,actors,bank,fixtures=()):
        patches=defaultdict(set)
        masks=defaultdict(int)
        def visit(offset,n,mask):
            for i in range(n):
                batch=offset+i*44
                for k in range(3):
                    field=batch+k*4
                    token,=read("<I",blob,field)
                    if token<TOKEN:
                        continue
                    key=token-TOKEN
                    if key>=len(self.chunks) or self.chunks[key][1]!=(MAP if k==2 else MESH):
                        raise ValueError("bad resource binding")
                    patches[key].add(field)
                    masks[key]|=mask
        for room,p in enumerate(rooms):
            visit(p+32,read("<I",blob,p)[0],1<<room)
        visit(actors[2]+32,read("<I",blob,actors[2])[0],1<<6)
        for i in range(7):
            _,_,p,n=read("<4I",blob,bank+32*i)
            visit(p,n,(3<<i) if i<6 else 1)
        for offset,mask in fixtures:
            visit(offset,1,mask)
        if len(masks)!=len(self.chunks):
            raise ValueError("orphan resource")
        pieces=defaultdict(bytearray)
        refs={}
        for i,(data,kind) in enumerate(self.chunks):
            name=masks[i],kind
            chunk=pieces[name]
            chunk.extend(bytes(-len(chunk)%16))
            refs[i]=(name,len(chunk))
            chunk.extend(data)
        table=len(blob)
        blob.extend(bytes(PAGE_SIZE*len(pieces)))
        blob.extend(bytes(-len(blob)%64))
        resident=len(blob)
        records=[]
        offsets={}
        for (mask,kind),chunk in sorted(pieces.items()):
            chunk.extend(bytes(-len(chunk)%64))
            offsets[mask,kind]=len(blob)
            records.append(dict(offset=len(blob),bytes=len(chunk),mask=mask,kind=kind,
                                crc32=zlib.crc32(chunk),sha256=hashlib.sha256(chunk).hexdigest()))
            blob.extend(chunk)
        for i,(name,delta) in refs.items():
            for p in patches[i]:
                pack_into("<I",blob,p,offsets[name]+delta)
        arena=allocate(records)
        if arena>11*1024**2 or len(records)>96 or resident+arena>18*1024**2:
            raise ValueError(f"room pool exceeds PSP budget. Resident {resident}, pool {arena}")
        for i,r in enumerate(records):
            pack_into("<6I",blob,table+PAGE_SIZE*i,r["offset"],r["bytes"],r["slot"],
                      r["crc32"],r["mask"],r["kind"])
        pack_into("<4I",blob,64,resident,arena,len(records),table)
        return dict(resident_bytes=resident,pool_bytes=arena,asset_bytes=len(blob)-resident,
                    segments=records)


def validate(data,*,archive=False):
    # The offline texture study also understands EP13 through EP15 directories. Runtime
    # builds, splits, replay and device packaging accept the current ABI only.
    versions=(b"EP13",b"EP14",b"EP15",b"EP16") if archive else (b"EP16",)
    if len(data)<HEADER or data[:4] not in versions or read("<I",data,52)[0]!=len(data):
        raise ValueError("expected complete EP16" if not archive else "unsupported archive")
    resident,arena,count,table=read("<4I",data,64)
    if not (HEADER<=table<=resident-PAGE_SIZE*count and 0<count<=96 and
            resident<len(data) and not resident%64 and 0<arena<=11*1024**2):
        raise ValueError("bad page table")
    seen=[]
    next_offset=resident
    for i in range(count):
        pos,size,slot,digest,mask,kind=read("<6I",data,table+PAGE_SIZE*i)
        if (not 0<mask<128 or kind not in (MAP,MESH) or pos!=next_offset or
            size<=0 or (slot|size)%64 or slot+size>arena or pos+size>len(data) or
            zlib.crc32(data[pos:pos+size])!=digest):
            raise ValueError("damaged page or bad alignment")
        for old,n,other in seen:
            if simultaneous(mask,other) and slot<old+n and old<slot+size:
                raise ValueError("live page overlap")
        seen.append((slot,size,mask))
        next_offset+=size
    if next_offset!=len(data):
        raise ValueError("bad page coverage")
    return resident


if __name__=="__main__":
    data=Path(sys.argv[1]).read_bytes()
    n=validate(data)
    out=Path(sys.argv[2])
    if out.name not in ("resident.bin","rooms.bin"):
        raise SystemExit("unknown EP16 component")
    out.write_bytes(data[:n] if out.name=="resident.bin" else data[n:])
