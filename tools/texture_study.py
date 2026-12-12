"""Measure which world maps contribute visible differences on PSP.

Compare full frames from identical cameras, first with the selected world
levels, then with the large levels skipped. Attribute changed pixels using
the independent flat-color world pass. The counts include alpha overlays
and approximate the contribution of each surface, not fidelity to Azahar.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
from struct import unpack_from as read
import sys

import gallery
import replay


def sources(pack,metadata,table):
    """Join geometry labels to exact packed index ranges and MRL base names."""
    records={}
    lookup={}
    for room,stage in enumerate(metadata["stages"]):
        if stage["room"]!=room:
            raise ValueError("stage order mismatch")
        start=read("<I",pack,4+4*room)[0]
        batches=read("<I",pack,start)[0]
        groups={}
        for k in range(batches):
            _,index,tex,_,n,w,h,flags=read("<8I",pack,start+32+44*k)
            key=(index,tex,w,h,1+(flags&255))
            groups[key]=groups.get(key,0)+n
        for ((index,tex,w,h,levels),n),item in zip(groups.items(),stage["groups"],strict=True):
            if (n,w,h,levels)!=(item["indices"],item["width"],item["height"],item["mips"]):
                raise ValueError("geometry manifest differs from pack")
            name=item["base"]
            if index in lookup:
                raise ValueError("duplicate geometry")
            lookup[index]=name
            if max(w,h)<=256:
                continue
            row=records.setdefault(name,dict(texture=tex,width=w,height=h,bytes=2*w*h,rooms=[]))
            if (tex,w,h)!=(row["texture"],row["width"],row["height"]):
                raise ValueError("inconsistent base map")
            if room not in row["rooms"]:
                row["rooms"].append(room)
    labels=[tuple(map(int,row.split())) for row in table.splitlines()]
    if [offset for label,offset in labels]!=list(lookup):
        raise ValueError("surface table differs from pack")
    return records,{label:lookup[offset] for label,offset in labels}


def changed(a,b,labels):
    count=Counter()
    for x,y,label in zip(a,b,labels,strict=True):
        if x!=y:
            count[label]+=1
    return count


def measure(runs,pack,metadata):
    identities=[]
    profiles=[]
    views=[]
    sticks=[]
    for name,mode in zip(runs,("gallery","gallery-small","gallery-ids"),strict=True):
        folder=gallery.ROOT/replay.run_path(name).name
        proof=gallery.evidence(folder)
        if proof!=json.loads((folder/"gallery.json").read_text()):
            raise ValueError(f"gallery {name} changed after capture")
        fields=proof["identity"]
        if fields[0]!=mode or fields[4]!="software":
            raise ValueError("expected matching software-rendered gallery, gallery-small, gallery-ids")
        identities.append(fields)
        views.append(list(proof["frames"]))
        profiles.append(proof.get("profile"))
        sticks.append(folder/"stick")
    if (any(p!=profiles[0] for p in profiles) or any(v!=views[0] for v in views) or
            len({tuple(f[2:]) for f in identities})!=1 or len({f[1] for f in identities})!=3 or
            replay.digest(pack)!=identities[0][2]):
        raise ValueError("inconsistent gallery inputs")
    data=pack.read_bytes()
    replay.pages.validate(data,archive=True)
    details,ids=sources(data,json.loads(metadata.read_text()),(sticks[2]/"surfaces.txt").read_text())
    counts={name:Counter() for name in details}
    unassigned=total=0
    for view in views[0]:
        diff=changed(*(gallery.colors(s/(view+".raw")) for s in sticks))
        for label,n in diff.items():
            total+=n
            path=ids.get(label)
            if path in counts:
                counts[path][view]+=n
            else:
                unassigned+=n
    for name,row in details.items():
        found=counts[name]
        peak,amount=found.most_common(1)[0] if found else (None,0)
        row.update(changed=sum(found.values()),views=len(found),peak_view=peak,peak_pixels=amount,
                   samples=dict(found))
    return dict(runs=runs,pack=identities[0][2],metadata=replay.digest(metadata),source=identities[0][3],
                views=len(views[0]),changed=total,unassigned=unassigned,maps=details)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("runs",nargs=3,metavar="GALLERY")
    parser.add_argument("--pack",type=Path,default=replay.PACK)
    parser.add_argument("--metadata",type=Path)
    args=parser.parse_args()
    report=measure(args.runs,args.pack,args.metadata or args.pack.with_suffix(".json"))
    dest=gallery.ROOT/replay.run_path(args.runs[0]).name/"textures.json"
    text=json.dumps(report,indent=2)+"\n"
    if dest.exists():
        if dest.read_text()!=text:
            raise ValueError("preserving a different texture study")
    else:
        with dest.open("x") as f:
            f.write(text)
    print(dest,report["changed"],"changed pixels,",report["unassigned"],"unassigned")
    for name,row in sorted(report["maps"].items(),key=lambda pair:-pair[1]["changed"]):
        print(name,row["bytes"],"bytes",row["changed"],"changed, peak",
              row["peak_pixels"],row["peak_view"])


if __name__=="__main__":
    try:
        main()
    except (OSError,ValueError) as error:
        sys.exit(f"Texture study failed. {error}")
