"""Measure movie eye and picture phase inside qualified intervals of the reviewed take."""
import argparse
from bisect import bisect_left
import csv
import json
from pathlib import Path
from statistics import median
import subprocess
import sys
from tempfile import TemporaryDirectory

import card
import encounter
import replay
import review
import story
import timing


# These windows are specific to the reference.mp4 identified by review.reference_id.
# Each audio match establishes a local origin. Never continue it over a counter gap.
WINDOWS={"GALLEY":(688,692,709),"ENDING":(1160,1193,1213)}
W,H=64,38
STEP=W*H
RATE=13000
PROBES=(.25,1.25,2.2,3.,4.,6.11,8.12,10.2,12.,13.33,15.,16.25,17.,18.25)


def ffmpeg(*args,pcm=None):
    return subprocess.check_output(["ffmpeg","-v","error","-nostdin","-xerror",*args,"-"],input=pcm)


def film_pcm(path,info):
    """Take the actual local 44.1 kHz stereo movie payload, excluding tail padding."""
    pcm=bytearray()
    with path.open("rb") as f:
        f.seek(story.HEADER.size+info["subtitles"]*story.CAPTION.size)
        for tick in range(info["ticks"]):
            pos,n,valid,_=story.PACKET.unpack(f.read(story.PACKET.size))
            block=f.read(4*story.SAMPLES)
            if tick!=pos or valid>story.SAMPLES or len(block)!=4*story.SAMPLES or n>story.MAX_JPEG:
                raise ValueError("bad audio packet")
            pcm.extend(block[:4*valid])
            f.seek(n,1)
        if f.tell()!=info["bytes"] or len(pcm)!=4*info["samples"]:
            raise ValueError("bad movie extent")
    return pcm


def anchors(pcm,seek,start,end,rows):
    mono=ffmpeg("-f","s16le","-ar",str(story.RATE),"-ac","2","-i","-",
                "-ar",str(RATE),"-ac","1","-f","s16le",pcm=pcm)
    ref=ffmpeg("-ss",str(seek),"-i",review.TAKE/"reference.mp4","-vn","-t","56",
               "-af","volume=35dB","-ac","1","-ar",str(RATE),"-f","s16le")
    if len(ref)!=56*RATE*2:
        raise ValueError("missing reference soundtrack")
    result=[]
    for offset in PROBES:
        if offset>=end-start:
            continue
        pos=round(offset*RATE)*2
        clip=mono[pos:pos+2*(RATE//10+1)]
        if len(clip)!=2*(RATE//10+1) or not any(clip):
            continue
        hits=subprocess.check_output(["build/match-cue"],input=clip+ref)
        scores=sorted(((float(score),seek+int(i)/RATE) for i,score in
                       (line.split() for line in hits.splitlines())),reverse=True)
        if not scores or scores[0][0]<.65 or (len(scores)>1 and scores[0][0]-scores[1][0]<.1):
            continue
        confidence,pts=scores[0]
        if start<=pts<end and encounter.clock(rows,pts,pts+.1):
            result.append(dict(source_s=offset,pts=pts,correlation=confidence))
    return result


def normalize(frame):
    # Leave out letterboxing and the lower subtitle region.
    area=frame[W*3:W*(H-5)]
    avg=sum(area)/len(area)
    scale=max(3,(sum((x-avg)**2 for x in area)/len(area))**.5)
    return [round(32*(x-avg)/scale) for x in area]


def difference(a,b):
    return sum(abs(x-y) for x,y in zip(a,b,strict=True))


def local_clock(anchor,source,pts,rows):
    # Both the matching audio template and the picture need coverage.
    # Only compare nearby moments, even in a long stable interval.
    if abs(anchor["source_s"]-source)>1.5:
        return None
    base=anchor["pts"]
    span=encounter.clock(rows,min(base,pts-.017),max(base+.1,pts+.017))
    if span:
        return dict(offset_s=round(pts-base+anchor["source_s"]-source,6),clock=span)


def pictures(movie,reference,stamps,audio,rows):
    if len(movie)%2 or len(reference)!=len(stamps) or not audio:
        raise ValueError("no aligned audio or incomplete stereo pairs")
    src=[normalize(f) for f in movie]
    dest=[normalize(f) for f in reference]
    matches=[]
    for i in range(12,len(src)-6,12):
        if difference(src[i],src[i+4])<=STEP*4:
            continue
        t=i/60
        anchor=min(audio,key=lambda a:abs(a["source_s"]-t))
        if abs(anchor["source_s"]-t)>1.5:
            continue
        predicted=anchor["pts"]+t-anchor["source_s"]
        low,high=(bisect_left(stamps,predicted+k) for k in (-.33,.33))
        if low==high:
            continue
        errors=[min((difference(src[i+eye],dest[j])/len(dest[j]),j,eye)
                    for j in range(low,high)) for eye in range(2)]
        error,j,eye=min(errors)
        span=local_clock(anchor,t,stamps[j],rows)
        if (not span or error>=9 or abs(span["offset_s"])>=.28 or
                abs(errors[0][0]-errors[1][0])<.1):
            continue
        matches.append(dict(source_s=t,pts=stamps[j],anchor_s=anchor["source_s"],
                            eye="odd" if eye else "even",error=round(error,3),**span))
    return matches


def summary(matches,info):
    if len(matches)<5:
        raise ValueError("insufficient qualified moving footage")
    delta=median(m["offset_s"] for m in matches)
    same=sum(m["eye"]==info["eye"] for m in matches)
    if same*10<9*len(matches) or abs(delta*story.FPS-info["lead"])>1:
        raise ValueError("review eye selection and local movie timing")
    return dict(moving_pairs=len(matches),same_eye=same,median_offset_ms=round(1000*delta,2),
                selected_eye=info["eye"],lead_ticks=info["lead"])


def compare(image,name):
    out=Path("build/movie-reference")/replay.run_path(name).name
    out.mkdir(parents=True)
    proof=dict(take=review.reference_id(),movies={})
    timing.analyze(review.TAKE,out)
    with (out/"timing.csv").open(newline="") as f:
        rows=list(csv.DictReader(f))
    times=[float(t) for t in (review.TAKE/"video_pts.txt").read_text().splitlines()]
    manifest=json.loads((story.BUILD/"story.json").read_text())
    with image.open("rb") as fp,TemporaryDirectory(dir=out) as tmp:
        card.check_image(fp)
        files={f.name:f for f in card.files(fp)}
        for stem,clip,_,lead in story.ROUTE:
            if stem not in WINDOWS:
                continue
            path=story.BUILD/(stem+".RVM")
            info=manifest[stem]
            src=f"demo/d3/{clip}/{clip}.moflex"
            movie=Path(tmp)/"source.moflex"
            movie.write_bytes(files[src].read(fp))
            if (info["id"]!=clip or info["lead"]!=lead or info["sha256"]!=replay.digest(path)
                    or info["sources"][src]!=replay.digest(movie)):
                raise ValueError("the local movie or its source changed")
            seek,start,end=WINDOWS[stem]
            audio=anchors(film_pcm(path,info),seek,start,end,rows)
            raw=ffmpeg("-f","moflex","-i",movie,"-vf",f"scale={W}:{H}:flags=area","-an",
                       "-pix_fmt","gray","-fps_mode","passthrough","-f","rawvideo")
            if len(raw)!=info["frames"]*2*STEP:
                raise ValueError("movie pair count differs from conversion")
            src_frames=[raw[i:i+STEP] for i in range(0,len(raw),STEP)]
            pts,frames=encounter.crop(review.TAKE,times,start,end,"800:480:453:64",W,H)
            matched=pictures(src_frames,frames,pts,audio,rows)
            stats=summary(matched,info)
            proof["movies"][stem]=dict(id=clip,sha256=info["sha256"],anchors=audio,
                                       matches=matched,summary=stats)
            print(stem,stats,flush=True)
    with (out/"review.json").open("x") as f:
        json.dump(proof,f,indent=2)
        f.write("\n")
    print("Reference evidence",out/"review.json")


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("image",type=Path)
    cli.add_argument("--run",required=True)
    args=cli.parse_args()
    try:
        compare(args.image,args.run)
    except (ValueError,OSError,subprocess.SubprocessError) as e:
        sys.exit(f"Movie reference failed. {e}")
