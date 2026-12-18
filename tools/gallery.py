"""Render non-timed art fixtures on a clean disposable stick."""
import argparse
from array import array
from collections import Counter
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import replay

ROOT=Path("build/galleries")
ROUTE=(460,858,1224,1481,1751,1802,1961,1967,2334,2563)
VIEWS = ("deck pause map walk run back sidestepL sidestepR left right focus drop released opening first grip clear".split()+
         "attack prompt1 damage prompt3 release1 escape release3 defeat late kick fire2 fire3".split()+
         [f"portal{i:02}" for i in range(12)]+[f"bend{i:02}" for i in range(1,9)]+
         [f"route{i:04}" for i in ROUTE]+[f"reverse{i:04}" for i in ROUTE if 1224<=i<=1967]+
         [f"route{i:04}" for i in range(1177,1241) if i not in (1188,1224)]+
         "portrait swing land settle floor impact recoil links slump openable".split()+
         [f"route{i:04}" for i in range(456,479) if i in (464,470) or not i%3]+
         [f"fan{tick:03}" for tick in (0,3,13,238,239,240)]+
         ("intro rail stairs crates lock landing fabric nearFan rowFans passage store lower dining "
          "zoneBefore zoneEdge zoneAfter galley checkDrain grate call reply dim").split()+
         [f"aim{i:02}" for i in range(54)])


def captured_views(folder):
    # The earlier 137-view manifest predates settings.json. Require that
    # complete, ordered list and hashes. A partially written current run
    # must never be silently interpreted as an older, shorter capture.
    proof=folder/"gallery.json"
    if proof.is_file():
        data=json.loads(proof.read_text())
        profile=(folder/"settings.json").is_file()
        n=data.get("required_views")
        if (profile and "profile" in data and n in (170,175) and
                list(data.get("frames",{}))==VIEWS[:n]):
            return VIEWS[:n]
        earlier=147 if profile else 137
        # New runs explicitly record their required count, even if a
        # capture was interrupted just after the earlier set of frames.
        if (profile==("profile" in data) and "required_views" not in data and len(VIEWS)>earlier
                and list(data.get("frames",{}))==VIEWS[:earlier]):
            return VIEWS[:earlier]
    return VIEWS


def colors(raw):
    data=raw.read_bytes()
    if len(data)!=512*272*2:
        raise ValueError(f"truncated framebuffer {raw}")
    pixels=array("H",b"".join(data[i:i+960] for i in range(0,len(data),1024)))
    if sys.byteorder!="little":
        pixels.byteswap()
    return pixels


def check_fans(stick,coverage):
    # The name plate times out during this sequence. Compare only the
    # two visible shafts, clear of the HUD, with identical camera and pose.
    def shafts(tick):
        image=colors(stick/f"fan{tick:03}.raw")
        return tuple(b"".join(image[480*y+x:480*y+x+128].tobytes()
                              for y in range(66,202)) for x in (96,256))

    start=shafts(0)
    if shafts(240)!=start:
        raise ValueError("cargo fan loop discontinuity")
    for tick in (3,13):
        for n,(before,after) in enumerate(zip(start,shafts(tick))):
            changed=sum(a!=b for a,b in zip(before,after))
            if (coverage and changed) or (not coverage and changed<100):
                raise ValueError(f"unexpected fan motion in shaft {n} at {tick}")


def aim_stability(frames):
    """Count single-frame surface reversals during the uninterrupted aim cut."""
    # One ID per mesh. A B A in three frames at a pixel catches the rear
    # surface briefly replacing a nearer one. Allow moving edges and alpha
    # tests. Omit the last three views, which intentionally cut to shoulder.
    def region(frame,x,y,w,h):
        return array("H",(pixel for j in range(y,y+h)
                          for pixel in frame[480*j+x:480*j+x+w]))

    bounds=((70,67,42,78),(275,65,140,75))
    def reversals(a,b,c):
        return sum(x==z and x!=y for x,y,z in zip(a,b,c,strict=True))

    counts=[]
    changes=[]
    last=prior=None
    for frame in frames:
        if len(frame)!=480*272:
            raise ValueError("invalid aim dimensions")
        parts=[region(frame,*box) for box in bounds]+[frame]
        counts.append(Counter(parts[0]))
        if prior is not None:
            changes.append([reversals(*triple) for triple in zip(prior,last,parts,strict=True)])
        prior,last=last,parts
    if len(counts)!=51:
        raise ValueError("incomplete galley aim sequence")
    # Only the refrigerator and the note occupy the first rectangle.
    # The note can disappear even on frame zero. Identify the smaller
    # surface over the whole clip, independent of batch order and IDs.
    surfaces=sum(counts,Counter())
    if len(surfaces)!=2 or 0 in surfaces:
        raise ValueError("missing refrigerator note or changed framing")
    note=min(surfaces,key=surfaces.get)
    counts=[row[note] for row in counts]
    totals=[sum(r) for r in zip(*changes)]
    peaks=[max(r) for r in zip(*changes)]
    return dict(note_pixels=[min(counts),max(counts)],reversals=totals,peak=peaks)


def check_aim(stick):
    report=aim_stability(colors(stick/f"aim{i:02}.raw") for i in range(51))
    low,high=report["note_pixels"]
    if low<240 or high>370:
        raise ValueError(f"galley note coverage changed {report}")
    # A stable edge may toggle by a pixel as the target moves. Fail both
    # repeated shimmer and a single large excursion, even with culling off.
    for metric,limits in (("reversals",(64,300,2400)),("peak",(16,48,160))):
        if any(n>m for n,m in zip(report[metric],limits,strict=True)):
            raise ValueError(f"galley aim flicker {report}")
    return report


def triangle_counts(path,views,full):
    """Convert the submitted triangle count back to its pre-clip total."""
    rows={}
    for line in path.read_text().splitlines():
        name,*values=line.split()
        total,sent,removed,generated=map(int,values)
        retained=sent-generated+removed
        if (name in rows or not 0<retained<=total or not 0<=removed<=generated<=sent
                or removed>retained or (full and retained!=total)):
            raise ValueError(f"unexpected triangle coverage in {name}")
        rows[name]=(total,retained,removed,generated)
    if set(rows)!=set(views) or (not full and all(t==r for t,r,_,_ in rows.values())):
        raise ValueError("incomplete gallery or no visibility rejection")
    return rows


def match_triangles(a,b,views):
    optimized=triangle_counts(a,views,False)
    reference=triangle_counts(b,views,True)
    for view,(total,retained,removed,generated) in optimized.items():
        if reference[view]!=(total,total,removed,generated):
            raise ValueError(f"different source or clipping in {view}")
    return sum(row[1] for row in optimized.values()),sum(row[1] for row in reference.values())


def evidence(folder):
    fields=(folder/"identity.txt").read_text().split()
    if (len(fields)!=6 or fields[4] not in ("software","accelerated") or
        not all(re.fullmatch(r"[0-9a-f]{64}",fields[i]) for i in (1,2,3,5))):
        raise ValueError("incomplete gallery identity")
    frames={}
    coverage=fields[0] in ("gallery-ids","gallery-ids-full")
    proof=dict(identity=fields,frames=frames)
    settings=folder/"settings.json"
    if settings.is_file():
        proof["profile"]=json.loads(settings.read_text())
    if coverage:
        path=folder/"stick/surfaces.txt"
        labels=[tuple(map(int,row.split())) for row in path.read_text().splitlines()]
        palette={v for v,key in labels}
        if (len(labels)!=len(palette) or len(labels)!=len({key for v,key in labels})
                or len(labels)<7 or 0 in palette):
            raise ValueError("incomplete world surface table")
        proof["surfaces"]=replay.digest(path)
        observed=set()
    views=captured_views(folder)
    geometry=folder/"stick/geometry.txt"
    if geometry.is_file():
        triangle_counts(geometry,views,fields[0].endswith("-full"))
        proof["geometry"]=replay.digest(geometry)
    if len(views)>147:
        proof["required_views"]=len(views)
    for view in views:
        raw=folder/"stick"/(view+".raw")
        if coverage:
            ids=set(colors(raw))-{0}
            if not ids or ids-palette:
                raise ValueError(f"missing or unexpected surface id in {view}")
            observed.update(ids)
        else:
            replay.check_frame(raw)
        frames[view]=replay.digest(raw)
    if "fan240" in views:
        check_fans(folder/"stick",coverage)
    if coverage and len(observed)<7:
        raise ValueError("incomplete world coverage")
    return proof


def compare(optimized,full):
    folders=[ROOT/replay.run_path(n).name for n in (optimized,full)]
    keys=[]
    tables=[]
    profiles=[]
    views=[]
    for folder in folders:
        proof=evidence(folder)
        path=folder/"gallery.json"
        if path.is_file():
            if json.loads(path.read_text())!=proof:
                raise ValueError(f"gallery changed after capture in {folder}")
        elif "profile" in proof:
            raise ValueError(f"incomplete gallery in {folder}")
        else:
            print("Older gallery without per-frame hashes",folder)
        keys.append(proof["identity"])
        views.append(list(proof["frames"]))
        tables.append(proof.get("surfaces"))
        profiles.append(proof.get("profile"))
    if (keys[0][0] not in ("gallery","gallery-ids") or keys[1][0]!=keys[0][0]+"-full" or
            keys[0][1]==keys[1][1] or tables[0]!=tables[1] or profiles[0]!=profiles[1] or
            keys[0][2:]!=keys[1][2:] or views[0]!=views[1]):
        raise ValueError("compare matching optimized and full-world builds")
    geometry=[folder/"stick/geometry.txt" for folder in folders]
    if any(path.is_file() for path in geometry):
        if not all(path.is_file() for path in geometry):
            raise ValueError("missing geometry reference")
        visible,total=match_triangles(*geometry,views[0])
        print(f"Submitted {visible:,} of {total:,} source triangles, full reference verified")
    failures={}
    maximum=[0]*3
    for view in views[0]:
        a,b=[colors(d/"stick"/(view+".raw")) for d in folders]
        if a==b:
            continue
        failures[view]=0
        for x,y in zip(a,b):
            if x==y:
                continue
            failures[view]+=1
            for i,(shift,mask) in enumerate(((0,31),(5,63),(11,31))):
                maximum[i]=max(maximum[i],abs(((x>>shift)&mask)-((y>>shift)&mask)))
    if failures:
        raise ValueError(f"{sum(failures.values())} of {len(views[0])*480*272} visible pixels "
                         f"differ in {len(failures)} views, largest RGB565 steps {maximum}. "
                         f"First differences {list(failures.items())[:6]}")
    if keys[0][0]=="gallery-ids" and "aim53" in views[0]:
        print("Galley aim, 51 frames",check_aim(folders[0]/"stick"))
    print(len(views[0]),"matched native fixtures with and without cell rejection")


def export_views(root,views):
    stick=root/"stick"
    args=["ffmpeg","-v","error","-f","rawvideo","-s","512x272","-pix_fmt","bgr565le",
          "-i","pipe:0","-vf","crop=480:272:0:0","-start_number","1",root/"still-%03d.png"]
    with subprocess.Popen(args,stdin=subprocess.PIPE) as batch:
        for view in views:
            batch.stdin.write((stick/(view+".raw")).read_bytes())
        batch.stdin.close()
        if batch.wait():
            raise subprocess.CalledProcessError(batch.returncode,args)
    for i,view in enumerate(views,1):
        (root/f"still-{i:03}.png").rename(root/(view+".png"))


SUIT_VIEWS=("entry","stand","walking","settled")


def suit_delta(deck,dining):
    def view(stick,name):
        path=stick/(name+".raw")
        replay.check_frame(path)
        return colors(path)
    if view(deck,"entry")==view(dining,"entry"):
        raise ValueError("suit test needs different starting rooms")
    delta={}
    for name in SUIT_VIEWS[1:]:
        a,b=view(deck,name),view(dining,name)
        delta[name]=sum(x!=y for x,y in zip(a,b,strict=True))
    return delta


def suit_check(name,emulator):
    command=shutil.which(emulator)
    if not command:
        raise ValueError("set PPSSPP to the PPSSPPSDL executable")
    root=ROOT/replay.run_path(name).name
    root.mkdir(parents=True)
    app=Path("build/gallery/EBOOT.PBP")
    pack=replay.PACK.read_bytes()
    program=replay.verify_pbp(app,pack,replay.pages.validate(pack))
    source=replay.source_id()
    result=dict(program=program,source=source,emulator=replay.digest(Path(command)),
                profile=replay.settings(True),frames={})
    for room,marker in (("deck","D"),("dining","R")):
        path=root/room
        stick=path/"stick"
        ini=replay.profile(stick,accelerated=True)
        (stick/"suit.mode").write_text(marker,encoding="ascii")
        with (path/"run.log").open("xb") as log:
            subprocess.run([command,"--windowed","--pause-menu-exit","--memstick",stick.absolute(),
                            app.absolute()],stdout=log,stderr=subprocess.STDOUT,check=True,timeout=90)
        replay.verify_profile(ini,accelerated=True)
        if replay.digest(app)!=program or replay.source_id()!=source:
            raise ValueError("build changed while testing suit startup")
        result["frames"][room]={v:replay.digest(stick/(v+".raw")) for v in SUIT_VIEWS}
        export_views(path,SUIT_VIEWS)
    result["pixels"]=suit_delta(root/"deck/stick",root/"dining/stick")
    if any(result["pixels"].values()):
        raise ValueError(f"galley suit changed with starting room: {result['pixels']}")
    (root/"suit.json").write_text(json.dumps(result,indent=2)+"\n")
    print("Deck and dining starts match across all three native galley views",root)


def generate(name,emulator,mode='gallery',accelerated=False):
    command=shutil.which(emulator)
    if not command:
        raise ValueError("set PPSSPP to the PPSSPPSDL executable")
    root=ROOT/replay.run_path(name).name
    root.mkdir(parents=True)
    stick=root/"stick"
    ini=replay.profile(stick,accelerated=accelerated)
    settings=replay.settings(accelerated)
    (root/"settings.json").write_text(json.dumps(settings,indent=2)+"\n")
    app=Path("build")/mode/"EBOOT.PBP"
    pack=replay.PACK.read_bytes()
    exe=replay.verify_pbp(app,pack,replay.pages.validate(pack))
    source=replay.source_id()
    renderer="accelerated" if accelerated else "software"
    (root/"identity.txt").write_text(f"{mode} {exe} {replay.digest(replay.PACK)} {source} "
                                     f"{renderer} {replay.digest(Path(command))}\n")
    with (root/"run.log").open("xb") as log:
        subprocess.run([command,"--windowed","--pause-menu-exit","--memstick",stick.absolute(),
                        app.absolute()],stdout=log,stderr=subprocess.STDOUT,check=True)
    replay.verify_profile(ini,accelerated=accelerated)
    if (exe!=replay.digest(app) or source!=replay.source_id() or
            (root/"identity.txt").read_text().split()[2]!=replay.digest(replay.PACK)):
        raise ValueError("build changed while recording gallery")
    # Convert the ordered raw sequence with one decoder. Only visible pixels
    # are exported. Keep the original pitch and buffers for exact comparisons.
    proof=evidence(root)
    if "geometry" not in proof:
        raise ValueError("missing triangle counts in new capture")
    export_views(root,VIEWS)
    if mode=="gallery-vector":
        positions,error=(stick/"skin.txt").read_text().split()
        if int(positions)<10000 or not 0<=float(error)<=.00001:
            raise ValueError(f"VFPU position check failed {positions} vertices, {error} m")
        print(positions,"checked against scalar skinning, peak error",error,"m")
    if proof!=evidence(root):
        raise ValueError("gallery changed while exporting stills")
    (root/"gallery.json").write_text(json.dumps(proof,indent=2)+"\n")
    print(len(VIEWS),"non-timed native fixtures in",root)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run",default="")
    parser.add_argument("--emulator",default=replay.EMU)
    parser.add_argument("--accelerated",action="store_true")
    parser.add_argument("--suit",action="store_true")
    parser.add_argument("--build",default="gallery",choices=("gallery","gallery-full","gallery-raw",
                        "gallery-ids","gallery-ids-full","gallery-small",
                        "gallery-vector","gallery-scalar","gallery-rigid","gallery-compact","gallery-matte"))
    parser.add_argument("--compare",nargs=2,metavar=("OPTIMIZED","FULL"))
    args=parser.parse_args()
    try:
        if args.suit:
            suit_check(args.run,args.emulator)
        elif args.compare:
            compare(*args.compare)
        else:
            generate(args.run or replay.timestamp(),args.emulator,args.build,args.accelerated)
    except (ValueError,OSError,subprocess.SubprocessError) as error:
        sys.exit(f"Gallery failed. {error}")
