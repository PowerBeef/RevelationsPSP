"""Build one PSP T8 palette across all mips of a graded coverage map."""
from collections import Counter, defaultdict
from heapq import heappop, heappush
from struct import pack

from cook import decode


def tiles(indices,w,h):
    if w<16 or h<8 or w%16 or h%8 or len(indices)!=w*h:
        raise ValueError("invalid T8 swizzle dimensions")
    out=bytearray()
    for y in range(0,h,8):
        for x in range(0,w,16):
            for row in range(y,y+8):
                start=row*w+x
                out.extend(indices[start:start+16])
    return out


def palette(samples):
    """Frequency-weighted median cut with independent A4 slices.

    Allocate colors where their error is most visible. Never combine two
    coverage values, even in the smallest mip. Nonzero weight on transparent
    texels retains the source edge colors for bilinear filtering.
    """
    if not samples:
        raise ValueError("empty T8 coverage map")
    bins=defaultdict(list)
    for color,n in sorted(samples.items()):
        if len(color)!=4 or not 0<=color[3]<=15 or n<=0:
            raise ValueError("invalid RGB/A4 histogram")
        bins[color[3]].append((color,n))
    queue=[]
    def add(bucket):
        total=sum(n for c,n in bucket)
        alpha=bucket[0][0][3]
        mean=tuple((sum(c[k]*n for c,n in bucket)+total//2)//total for k in range(3))
        sse=[sum(n*(c[k]-mean[k])**2 for c,n in bucket) for k in range(3)]
        axis=max(range(3),key=sse.__getitem__)
        weight=(alpha+1)**2
        heappush(queue,(-sse[axis]*weight,bucket[0][0],axis,mean,alpha,total,bucket))
    for bucket in bins.values():
        add(bucket)
    while len(queue)<256 and queue[0][0]<0:
        _,_,axis,_,_,total,bucket=heappop(queue)
        bucket.sort(key=lambda r:r[0][axis])
        # Choose a median between distinct values along the split axis.
        running=0
        distance,cut=total+1,0
        for i in range(1,len(bucket)):
            color,count=bucket[i-1]
            running+=count
            if color[axis]==bucket[i][0][axis]:
                continue
            d=abs(total-2*running)
            if d<distance:
                distance,cut=d,i
        if not cut:
            raise ValueError("empty T8 palette split")
        add(bucket[:cut])
        add(bucket[cut:])
    clut=bytearray()
    centers=defaultdict(list)
    for i,(_,_,_,mean,a,total,bucket) in enumerate(sorted(queue)):
        clut.extend(pack("4B",*mean,a*17))
        centers[a].append((*mean,i))
    # A median plane need not be the nearest-color boundary. Reassign
    # samples to the closest center in their own coverage slice. This can
    # only decrease RGB squared error and retains every source A4 value.
    lookup={}
    squared=weight=worst=0
    for color,n in samples.items():
        r,g,b,a=color
        best=3*256*256
        for x,y,z,i in centers[a]:
            d=(x-r)**2+(y-g)**2+(z-b)**2
            if d<best:
                best=d
                chosen=i
                peak=max(abs(x-r),abs(y-g),abs(z-b))
        lookup[color]=chosen
        squared+=n*best*a*a
        weight+=3*n
        worst=max(worst,peak*a)
    clut.extend(bytes(1024-len(clut)))
    return clut,lookup,dict(colors=len(queue),source_colors=len(samples),
                            rgb_rms=round((squared/weight)**.5/15,4),peak=round(worst/15,3))


def indexed(tex,levels,limit=256):
    if len(tex)<16 or tex[13]!=12 or not 1<=levels<=4:
        raise ValueError("expected ETC1A4 for T8 coverage")
    images=[]
    samples=Counter()
    for level in range(levels):
        w,h,rgb,alpha=decode(tex,level,limit)
        colors=list(zip(rgb[0::3],rgb[1::3],rgb[2::3],alpha,strict=True))
        samples.update(colors)
        images.append((w,h,colors))
    if not any(c[3]==0 for c in samples) or not any(c[3]>=8 for c in samples):
        raise ValueError("unexpected world coverage distribution")
    clut,lookup,quality=palette(samples)
    for w,h,colors in images:
        clut.extend(tiles(bytes(lookup[c] for c in colors),w,h))
    quality["bytes"]=len(clut)
    return images[0][0],images[0][1],clut,quality
