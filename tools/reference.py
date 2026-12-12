"""Extract the reviewed landmarks from this local Episode 1 recording."""
import csv
import argparse
import json
import hashlib
from pathlib import Path
import shutil
import subprocess
from inputs import decode
from encounter import measure, sound_matches

CTM_SHA256 = "ab6641b1a5beb2d1cb3557d42f77ba17d90cf78c81da8292a15983e17f8b4d3a"
VIDEO_SHA256 = "0c59d2e55cc6d62adb32a62bf28a0e4c83793d5d5ae91250d1764f2353e4fb5a"


def bursts(root, movie, timing, output=None):
    # Pad ranges bracketed by manual captures. The inputs alternate Y and X.
    windows = [(259926,261086,223,224), (261717,266860,225,227)]
    edges = {key:[] for key in ("Y","X")}
    held = set()
    for _,poll,device,buttons,*_ in decode(movie):
        if device!="pad":
            continue
        current = set(buttons.split())
        for key in current-held:
            if key in edges:
                edges[key].append(poll)
        held = current
    anchors = {int(n):float(t) for n,t,_ in (
        line.split(maxsplit=2) for line in (root/"native.txt").read_text().splitlines())}
    with ((output or root)/"qte.csv").open("w",newline="") as f:
        w=csv.writer(f)
        w.writerow(("first_poll","last_poll","approx_start_s","approx_end_s","y_edges",
                    "x_edges","approx_y_per_s","min_speed_pct","max_speed_pct","min_game_fps","max_game_fps"))
        for first,last,left,right in windows:
            a,b=anchors[left],anchors[right]
            spans=[r for r in timing if float(r["end_s"])>a and float(r["start_s"])<b]
            if (not spans or float(spans[0]["start_s"])>a or float(spans[-1]["end_s"])<b or
                any(r["flags"]!="review" for r in spans)):
                raise ValueError("missing or unreliable clock in the reference burst")
            y,x=(sum(first<=poll<=last for poll in edges[k]) for k in ("Y","X"))
            speeds=[int(r["speed_pct"]) for r in spans]
            fps=[int(r["game_fps"]) for r in spans]
            w.writerow((first,last,a,b,y,x,round(y/(b-a),2),min(speeds),max(speeds),min(fps),max(fps)))
    samples=[(poll,anchors[n]) for first,last,left,right in windows
             for poll,n in ((first,left),(last,right))]
    return edges,samples


def extract(root, out, marks, audio=False, clocks=None):
    movie = (root/"episode1.ctm").read_bytes()
    if hashlib.sha256(movie).hexdigest() != CTM_SHA256:
        raise ValueError("these annotations only apply to the reviewed input movie")
    out.mkdir(parents=True,exist_ok=True)
    with ((clocks or root)/"timing.csv").open() as f:
        timing = list(csv.DictReader(f))
    polls,samples=bursts(root,movie,timing,clocks)
    with marks.open() as f:
        rows = list(csv.DictReader(f))
    report=measure(root,out,timing,rows,polls,samples)
    if audio:
        report["audio"]=sound_matches(root,Path("build/Episode1/episode.bin"),
                                     Path("build/match-cue"),timing,report["anchors"])
    (out/"encounter.json").write_text(json.dumps(report,indent=2,allow_nan=False)+"\n")
    for row in rows:
        t = float(row["video_seconds"])
        window = next(r for r in timing if float(r["start_s"]) <= t < float(r["end_s"]))
        row["status"] = window["flags"]
        row["speed_pct"] = window["speed_pct"] if window["flags"] == "review" else ""
        row["game_fps"] = window["game_fps"] if window["flags"] == "review" else ""
        target = out/(row["event"]+".png")
        if row["native"]:
            shutil.copyfile(root/"native"/(row["native"].zfill(3)+".png"),target)
        else:
            subprocess.run(["ffmpeg","-v","error","-y","-ss",str(t),"-i",root/"reference.mp4",
                            "-vf","crop=800:480:453:64:exact=1,scale=400:240:flags=area",
                            "-frames:v","1",target],check=True)
    with (out/"events.csv").open("w",newline="") as f:
        w = csv.DictWriter(f,fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--audio-probe",action="store_true")
    extract(Path("build/take"),Path("build/azahar"),Path("docs/take.csv"),parser.parse_args().audio_probe)
