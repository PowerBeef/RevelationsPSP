"""Exercise story playback in a private PPSSPP installation and test stick."""
import argparse
import csv
import json
from pathlib import Path
import shutil
import subprocess
import sys
import zlib

import parity

import replay
import story


def bad_copy(src,path):
    # Flip one PCM byte after prefilling the ten-slot ring. Leave the
    # complete local movie untouched, and preserve all header lengths.
    shutil.copyfile(src,path)
    with path.open("r+b") as f:
        header=story.HEADER.unpack(f.read(story.HEADER.size))
        f.seek(header[9]*story.CAPTION.size,1)
        for _ in range(12):
            n=story.PACKET.unpack(f.read(story.PACKET.size))[1]
            f.seek(4*story.SAMPLES+n,1)
        f.seek(story.PACKET.size,1)
        pos=f.tell()
        byte=f.read(1)
        f.seek(pos)
        f.write(bytes([byte[0]^1]))


def packet_check(path,row,stats,pictures):
    """Read the exact played prefix. Verify audio across packet boundaries."""
    left=stats["samples"]
    audio=0
    matches={}
    with path.open("rb") as f:
        head=story.HEADER.unpack(f.read(story.HEADER.size))
        if (head[0]!=b"RVM1" or head[1]!=row["id"].encode() or head[6]!=row["frames"]
                or head[7]!=row["samples"] or head[8]!=row["ticks"] or head[9]!=row["subtitles"]
                or head[10]!=row["lead"] or head[11]!=row["bytes"]):
            raise ValueError("movie manifest and stream disagree")
        entries=[story.CAPTION.unpack(f.read(story.CAPTION.size)) for _ in range(head[9])]
        for i in range(head[8]):
            index,n,valid,crc=story.PACKET.unpack(f.read(story.PACKET.size))
            pcm=f.read(4*story.SAMPLES)
            image=f.read(n)
            if (index!=i or n>story.MAX_JPEG or valid!=min(story.SAMPLES,max(0,head[7]-i*story.SAMPLES))
                    or len(pcm)!=4*story.SAMPLES or len(image)!=n or
                    zlib.crc32(image,zlib.crc32(pcm))!=crc):
                raise ValueError(f"unexpected packet {i}")
            take=min(story.SAMPLES,left)
            audio=zlib.crc32(pcm[:4*take],audio)
            left-=take
            if i in pictures:
                visible=any(a<=i<b for a,b,_ in entries)
                matches[str(i)]=compare_picture(pictures[i],image,visible)
        if f.read(1) or left or audio!=stats["crc"] or len(matches)!=len(pictures):
            raise ValueError(f"movie audio or video evidence mismatch in {path.name}")
    return matches


def compare_picture(path,jpeg,subtitle):
    data=path.read_bytes()
    if len(data)!=512*272*2 or not jpeg:
        raise ValueError("truncated sample or empty picture")
    # The 3DS eye fills the height. The 13-pixel bars and stride padding
    # are excluded from the color error. Only bars must be black.
    for start in range(0,len(data),1024):
        if any(data[start:start+26]) or any(data[start+934:start+960]):
            raise ValueError("movie outside the centered 454-pixel frame")
    src=subprocess.check_output(["ffmpeg","-v","error","-f","mjpeg","-i","-","-frames:v","1",
                                 "-pix_fmt","rgb24","-f","rawvideo","-"],input=jpeg)
    actual=parity.frame(path)
    stop=400*180*3
    mae=sum(abs(a-b) for a,b in zip(src[:stop],actual[:stop],strict=True))/stop
    white=sum(a-b>80 and a>180 for a,b in zip(actual[stop:],src[stop:],strict=True))
    if mae>8 or (subtitle and white<60):
        raise ValueError(f"unexpected video frame {path.name}, error {mae:.2f}, glyph coverage {white}")
    return dict(rgb_mae=round(mae,3),subtitle=subtitle,sha256=replay.digest(path))


def check_row(row,quick):
    case=row["case"]
    outcome=(1 if quick else 0) if case<6 else (1,4,2,3)[case-6]
    expected_pauses=int(case==6 or (case==0 and quick))
    if (row["result"]!=outcome or row["error"] or row["pauses"]!=expected_pauses or
            row["free_before"]!=row["free_after"] or row["free_min"]<3*1024*1024):
        raise ValueError(f"movie state, pause or memory failure in case {case}")
    expected=(0,0,10,0) if case==0 else (6,2,6,0) if case==1 else (6,10,3,1)
    if tuple(row[key] for key in ("room","stage","ammo","done"))!=expected:
        raise ValueError(f"wrong gameplay handoff in case {case}")
    if case==8:
        if any(row[k] for k in ("frames","samples","jpegs")):
            raise ValueError("missing movie advanced the clock")
        return
    if not row["jpegs"] or not row["samples"]:
        raise ValueError("no decoded frames or audio")
    if case==9 and row["frames"]>=12:
        raise ValueError("damaged packet was presented")
    if not outcome:
        if (row["frames"]+row["drops"]!=row["ticks"] or row["samples"]!=row["ticks"]*story.SAMPLES):
            raise ValueError("movie ended early")
    elif row["samples"]>=row["ticks"]*story.SAMPLES:
        raise ValueError("movie did not stop early")


def assess(root,proof):
    stick=root/"stick"
    install=root/"program"
    if replay.digest(install/"EBOOT.PBP")!=proof["program"]:
        raise ValueError("changed movie executable")
    with (stick/"story.csv").open(newline="") as f:
        rows=[{k:int(v) for k,v in row.items()} for row in csv.DictReader(f)]
    if rows!=proof["stats"] or [r["case"] for r in rows]!=list(range(10)):
        raise ValueError("incomplete or changed movie test")
    if (stick/"cold.txt").read_text().split()!=["1","3","15"] or (stick/"PSP/SAVEDATA/REVE02").exists():
        raise ValueError("unexpected checkpoint or live save directory")
    if not (stick/"PSP/SAVEDATA/REVE02TEST").is_dir():
        raise ValueError("missing disposable checkpoint")
    results={}
    for i,row in enumerate(rows):
        check_row(row,proof["quick"])
        if i>=6:
            continue
        stem,clip,_,_=(story.ROUTE+story.STUDY)[i]
        data=proof["movies"][stem]
        path=install/(stem+".RVM")
        if (data["id"]!=clip or data["ticks"]!=row["ticks"] or
                data["sha256"]!=replay.digest(path) or path.stat().st_size!=data["bytes"]):
            raise ValueError("changed movie file")
        pictures={}
        for index in range(1 if proof["quick"] else 3):
            frame,=stick.glob(f"scene-{i}-{index}-*.raw")
            tick=int(frame.stem.rsplit("-",1)[-1])
            if tick in pictures:
                raise ValueError("duplicate movie sample")
            pictures[tick]=frame
        results[stem]=packet_check(path,data,row,pictures)
        if not proof["quick"] and not row["drops"] and row["jpegs"]!=data["frames"]:
            raise ValueError("wrong number of decoded JPEGs")
        print(stem,row["frames"],"ticks shown,",row["drops"],"skipped,",row["starved"],
              "starvations, max observed lag",round(1000*row["lag"]/story.RATE,1),"ms")
    returns={}
    for i in range(11):
        frame=stick/f"return-{i}.raw"
        replay.check_frame(frame)
        returns[frame.name]=replay.digest(frame)
    return dict(pictures=results,returns=returns,
                peak_lag_samples=max(r["lag"] for r in rows[:6]),
                peak_early_samples=max(r["early"] for r in rows[:6]),
                minimum_free_bytes=min(r["free_min"] for r in rows),
                starvations=sum(r["starved"] for r in rows),drops=sum(r["drops"] for r in rows))


def verify(name):
    root=Path("build/stories")/replay.run_path(name).name
    proof=json.loads((root/"session.json").read_text())
    result=assess(root,proof)
    report=root/"review.json"
    result["session_sha256"]=replay.digest(root/"session.json")
    if report.exists():
        if json.loads(report.read_text())!=result:
            raise ValueError("movie evidence changed")
    else:
        with report.open("x") as f:
            json.dump(result,f,indent=2)
            f.write("\n")
    print("Verified movie playback and cold reload",report)
    if result["drops"] or result["starvations"] or max(result["peak_lag_samples"],
            result["peak_early_samples"])>story.SAMPLES:
        print("Review timing exceptions. The stream was validated separately from cadence.")


def run(name,emulator,quick,accelerated):
    command=shutil.which(emulator)
    if not command:
        raise ValueError("set PPSSPP to the PPSSPPSDL executable")
    root=Path("build/stories")/replay.run_path(name).name
    root.mkdir(parents=True)
    stick=root/"stick"
    ini=replay.profile(stick,accelerated=accelerated)
    install=root/"program"
    install.mkdir()
    app=install/"EBOOT.PBP"
    shutil.copyfile("build/story-test/EBOOT.PBP",app)
    pack=replay.PACK.read_bytes()
    proof=dict(quick=quick,profile=replay.settings(accelerated),source=replay.source_id(),
               program=replay.verify_pbp(app,pack,replay.pages.validate(pack)),
               emulator=replay.digest(Path(command)),movies={})
    for folder in (story.BUILD,Path("build/movie-study")):
        manifest=json.loads((folder/"story.json").read_text())
        for stem,clip,_,_ in (story.ROUTE if folder==story.BUILD else story.STUDY):
            target=install/(stem+".RVM")
            shutil.copyfile(folder/target.name,target)
            if manifest[stem]["id"]!=clip or manifest[stem]["sha256"]!=replay.digest(target):
                raise ValueError("movie changed since conversion")
            proof["movies"][stem]=manifest[stem]
    bad_copy(install/"INTRO.RVM",install/"BAD.RVM")
    for mode in ((1 if quick else 2),3):
        (stick/"story.mode").write_text(str(mode))
        with (root/f"session-{mode}.log").open("xb") as log:
            subprocess.run([command,"--windowed","--pause-menu-exit","--memstick",stick.absolute(),
                            app.absolute()],stdout=log,stderr=subprocess.STDOUT,
                           timeout=120 if mode!=2 else 900,check=True)
        replay.verify_profile(ini,accelerated=accelerated)
        if mode!=3:
            with (stick/"story.csv").open(newline="") as f:
                rows=[{k:int(v) for k,v in row.items()} for row in csv.DictReader(f)]
            if [row["case"] for row in rows]!=list(range(10)):
                raise ValueError("incomplete movie tests")
    if not (stick/"cold.txt").is_file():
        raise ValueError("missing cold boot check")
    if replay.source_id()!=proof["source"] or replay.digest(app)!=proof["program"]:
        raise ValueError("build changed during story playback")
    proof["stats"]=rows
    (root/"session.json").write_text(json.dumps(proof,indent=2)+"\n")
    print("Movie session",root)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run",required=True)
    parser.add_argument("--emulator",default=replay.EMU)
    parser.add_argument("--quick",action="store_true")
    parser.add_argument("--verify",action="store_true")
    parser.add_argument("--accelerated",action="store_true")
    args=parser.parse_args()
    try:
        if not args.verify:
            run(args.run,args.emulator,args.quick,args.accelerated)
        verify(args.run)
    except (ValueError,OSError,subprocess.SubprocessError) as e:
        sys.exit(f"Movie tests failed. {e}")
