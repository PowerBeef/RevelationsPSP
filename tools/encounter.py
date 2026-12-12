"""Local timing probes for the reviewed US Azahar take. No wall-clock alignment."""
from bisect import bisect_left
from math import isfinite, sqrt
from pathlib import Path
from statistics import median
import hashlib
import json
import subprocess
import struct

# Names match the capture events. Use video pixels for HUD edges and reviewed
# annotations for the less precise poses. Never carry a duration across a retry.
PROMPTS = (("prompt1", "release1"), ("damage", "escape"), ("prompt3", "release3"))
SPANS = (
    ("Opening shots 1–2", "fire", "fire2"),
    ("Opening shots 2–3", "fire2", "fire3"),
    ("Opening shot to first prompt", "fire", "prompt1"),
    ("First prompt", "prompt1", "release1"),
    ("First release to swipe", "release1", "swipe"),
    ("Swipe to second prompt", "swipe", "damage"),
    ("Second prompt", "damage", "escape"),
    ("Second release to kick", "escape", "kick"),
    ("Second release to third prompt", "escape", "prompt3"),
    ("Third prompt", "prompt3", "release3"),
    ("Third release to partner view", "release3", "support"),
    ("Opening shot to final recoil", "fire", "defeat"),
    ("Final recoil to landing", "defeat", "down"),
)
TOLERANCE = .100  # Three simulation ticks. Applies only to HUD-to-HUD transitions.


def clock(timing, start, end):
    """Require contiguous coverage over the whole measured span, not just its ends."""
    if not (isfinite(start) and isfinite(end) and 0 <= start < end):
        raise ValueError("invalid time span")
    speeds, fps, gaps = [], [], []
    last = start
    for row in timing:
        a, b = float(row["start_s"]), float(row["end_s"])
        if b <= start or a >= end:
            continue
        if (not isfinite(a) or not isfinite(b) or a > last+1e-6 or
                (speeds and a < last-1e-6) or b <= last or row["flags"] != "review"):
            return None
        speed, rate = int(row["speed_pct"]), int(row["game_fps"])
        gap = float(row["max_video_gap_ms"])
        if not (98 <= speed <= 102 and 28 <= rate <= 32 and 0 <= gap <= 100):
            return None
        speeds.append(speed)
        fps.append(rate)
        gaps.append(gap)
        last = b
    if last < end or not speeds:
        return None
    return dict(speed_pct=[min(speeds),max(speeds)], game_fps=[min(fps),max(fps)],
                max_video_gap_ms=max(gaps))


def crop(root, pts, start, end, region, w, h):
    stamps = pts[bisect_left(pts,start):bisect_left(pts,end)]
    raw = subprocess.check_output([
        "ffmpeg","-v","error","-ss",str(start),
        "-i",root/"reference.mp4","-an","-vf",f"trim=end={end-start},crop={region}:exact=1,scale={w}:{h}:flags=area",
        "-fps_mode","passthrough","-enc_time_base:v","demux","-pix_fmt","gray","-f","rawvideo","-"])
    step = w*h
    if not stamps or len(raw) != len(stamps)*step:
        raise ValueError(f"crop has {len(raw)/step} frames for {len(stamps)} timestamps at {start}")
    return stamps,[raw[i:i+step] for i in range(0,len(raw),step)]


def normalize(pixels):
    mean = sum(pixels)/len(pixels)
    norm = sqrt(sum((v-mean)**2 for v in pixels))
    return [(v-mean)/max(1,norm) for v in pixels]


def similarity(template, pixels):
    return sum(x*y for x,y in zip(template,normalize(pixels),strict=True))


def groups(times, scores, threshold=.6):
    """Join the blinking Y icon across brief dips. Ignore isolated lookalikes."""
    runs = []
    for t, score in zip(times,scores,strict=True):
        if score < threshold:
            continue
        if not runs or t-runs[-1][-1] > .5:
            runs.append([])
        runs[-1].append(t)
    return [(r[0],r[-1]) for r in runs if len(r)>=10 and r[-1]-r[0]>=1]


def shots(root, pts):
    # Classify the visible ammunition counter during the opening fade. The
    # 6, 5, 4 and 3 exemplars are from this take's lower-screen HUD.
    times, frames = crop(root,pts,1137.5,1140.1,"330:116:890:580",165,58)
    digits = [b"".join(f[y*165+78:y*165+98] for y in range(43,58)) for f in frames]
    templates = [normalize(digits[bisect_left(times,t)]) for t in (1137.78,1138.22,1138.88,1139.75)]
    found = []
    for t, digit in zip(times,digits):
        scores = [similarity(ref,digit) for ref in templates]
        best = max(scores)
        if best < .90:
            continue
        value = 6-scores.index(best)
        if not found or found[-1][0]!=value:
            found.append((value,t))
    if [a for a,t in found]!=[6,5,4,3]:
        raise ValueError(f"unexpected ammo sequence {found}")
    return {k:t for k,(_,t) in zip(("fire","fire2","fire3"),found[1:],strict=True)}


def edge_times(polls, samples):
    """Estimate video time, carrying the last poll rate beyond the final bracket."""
    if len(samples)<2 or any(a>=b or x>=y for (a,x),(b,y) in zip(samples,samples[1:])):
        raise ValueError("unordered input anchors")
    k=0
    for poll in polls:
        if poll<samples[0][0]:
            continue
        while k+2<len(samples) and samples[k+1][0]<=poll:
            k+=1
        (p0,t0),(p1,t1)=samples[k:k+2]
        yield t0+(poll-p0)*(t1-t0)/(p1-p0)


def project_edges(polls, samples, anchors):
    """Approximate 30 Hz press offsets relative to each visible prompt."""
    ticks=[[] for pair in PROMPTS]
    for t in edge_times(polls,samples):
        for bucket,(start,end) in zip(ticks,PROMPTS):
            if anchors[start]<=t<anchors[end]:
                tick=max(1,round((t-anchors[start])*30))
                if tick>255 or (bucket and tick-bucket[-1]<2):
                    raise ValueError("press edges cannot be represented at 30 Hz")
                bucket.append(tick)
    return ticks


def project_actions(polls, samples, anchors, end):
    """Outside the prompts, use the alternating input as close-attack attempts.

    Keep even the out-of-range inputs. The shared simulation decides whether
    the player can act and whether each animation reaches the opponent.
    """
    times=[round((t-anchors["fire"])*30) for t in edge_times(polls,samples)
           if anchors["fire"]<=t<end and
           not any(anchors[a]<=t<anchors[b] for a,b in PROMPTS)]
    if not times or times[-1]>65535 or any(b-a<2 for a,b in zip(times,times[1:])):
        raise ValueError("unrepresentable action sequence")
    return times


def action_fixture(times):
    return ("// Approximate X edges outside the prompts, relative to opening fire.\n"+
            "".join("    "+",".join(map(str,times[i:i+16]))+",\n" for i in range(0,len(times),16)))


def fixture(presses):
    return ("// Approximate Y press ticks from the reviewed take. See tools/reference.py.\n"+
            "".join("    {"+",".join(map(str,group))+",0},\n" for group in presses))


def measure(root, out, timing, marks, polls, samples):
    pts = [float(t) for t in (root/"video_pts.txt").read_text().splitlines() if t.strip()]
    if not pts or any(not isfinite(t) or t<0 for t in pts) or any(a>=b for a,b in zip(pts,pts[1:])):
        raise ValueError("invalid video timestamps")
    anchors = shots(root,pts)
    times, frames = crop(root,pts,1137,1193,"60:60:823:358",22,22)
    template = normalize(frames[bisect_left(times,1160.80)])
    cues = groups(times,(similarity(template,f) for f in frames))
    if len(cues)!=len(PROMPTS):
        raise ValueError(f"expected three visible winning prompts, got {cues}")
    for pair, cue in zip(PROMPTS,cues,strict=True):
        anchors.update(zip(pair,cue))
    hud = set(anchors)
    poses = {r["event"]:float(r["video_seconds"]) for r in marks}
    for k,t in anchors.items():
        if abs(t-poses[k])>.50:
            raise ValueError(f"HUD edge no longer matches reviewed landmark {k}")
    spans = []
    for name,a,b in SPANS:
        start,end = anchors.get(a,poses[a]), anchors.get(b,poses[b])
        status = clock(timing,start,end)
        spans.append(dict(name=name, start=a, end=b, begin_s=start, end_s=end,
                          method="HUD" if {a,b}<=hud else "visual", clock=status,
                          reference_s=round(end-start,4) if status else None))
    # A distinct unsuccessful attempt. Never subtract this offset from a win.
    times, frames = crop(root,pts,969,980,"60:60:823:358",22,22)
    failed = groups(times,(similarity(template,f) for f in frames))
    if len(failed)!=1:
        raise ValueError(f"expected one visible missed prompt, got {failed}")
    a,b = failed[0]
    status = clock(timing,a,b)
    presses=None
    actions=None
    if clock(timing,samples[0][1],poses["defeat"]):
        presses=project_edges(polls["Y"],samples,anchors)
        actions=project_actions(polls["X"],samples,anchors,poses["defeat"])
        (out/"grab_inputs.inc").write_text(fixture(presses))
        (out/"action_inputs.inc").write_text(action_fixture(actions))
    result = dict(anchors=anchors,spans=spans,estimated_press_ticks=presses,
                  estimated_action_ticks=actions,
                  timeout=dict(begin_s=a,end_s=b,clock=status,
                  reference_s=round(b-a,4) if status else None))
    return result


def cue_times(root, pack, matcher, name, rate, *flags):
    from episode import CUES
    size=rate//10+1
    with pack.open("rb") as f:
        header=struct.unpack("<4s14I",f.read(60))
        if header[0]!=b"EP04":
            raise ValueError("expected the EP04 cue table")
        f.seek(header[-1]+list(CUES).index(name)*12)
        data,count,step=struct.unpack("<3I",f.read(12))
        if step!=round(rate*65536/44100) or count<size:
            raise ValueError(f"invalid combat cue {name}")
        f.seek(data)
        sample=f.read(size*2)
    audio=subprocess.check_output([
        "ffmpeg","-v","error","-ss","1137","-i",root/"reference.mp4","-vn",
        "-t","56","-af","volume=35dB","-ac","1","-ar",str(rate),"-f","s16le","-"])
    if len(audio)!=56*rate*2:
        raise ValueError("short reference audio")
    hits=subprocess.check_output([matcher,*flags],input=sample+audio).decode()
    return [(1137+int(pos)/rate,float(score))
            for pos,score in (line.split() for line in hits.splitlines())]


def cadence(times,timing=None):
    # Compare consecutive cues within a flurry. Never span a long break,
    # missing frame coverage or an excluded emulator interval.
    gaps=[b-a for a,b in zip(times,times[1:]) if .3<=b-a<=.9 and
          (timing is None or clock(timing,a,b+.1))]
    return dict(count=len(times),intervals=len(gaps),
                median_s=round(median(gaps),4) if gaps else None)


def sound_matches(root, pack, matcher, timing, anchors):
    # Match only the sound onset. The first three HUD changes are positive
    # controls. A mixed soundtrack cannot identify the emitter or prove a hit.
    times=cue_times(root,pack,matcher,"wp1000_wep_fire_L",13000)
    if len(times)<3 or any(abs(t-anchors[k])>.10 for (t,_),k in
                            zip(times[:3],("fire","fire2","fire3"))):
        raise ValueError("audio template failed opening HUD cross-check")
    rows=[]
    for i,(t,score) in enumerate(times):
        valid=clock(timing,t,t+.1)
        rows.append(dict(video_seconds=round(t,4),correlation=score,
                         kind="opening" if i<3 else "candidate",review=bool(valid)))
    pairs=[]
    for left,right in zip(times[3:],times[4:]):
        a,b=left[0],right[0]
        if .65<=b-a<=.75 and clock(timing,a,b+.1):
            pairs.append(round(b-a,4))
    swings=cue_times(root,pack,matcher,"pl_swing_knife",11025,"--swing")
    reviewed=[(t,score) for t,score in swings if clock(timing,t,t+.1)]
    return dict(cues=rows,pair_gaps_s=pairs,
                swing_cues=[dict(video_seconds=round(t,4),correlation=score) for t,score in reviewed],
                swings=cadence([t for t,_ in reviewed],timing))


def fingerprint(report):
    data=json.dumps(report,sort_keys=True,allow_nan=False).encode()
    return hashlib.sha256(data).hexdigest()


def compare(folder, psp):
    path = Path(folder)/"encounter.json"
    if not path.is_file():
        return None
    report = json.loads(path.read_text())
    report["reference_sha256"]=fingerprint(report)
    for row in report["spans"]:
        a,b = [psp.get(row[k],{}).get("seconds") for k in ("start","end")]
        row.update(psp_s=None, delta_s=None, within_tolerance=None)
        if a is None or b is None or b<=a:
            continue
        row["psp_s"]=round(b-a,4)
        if row["clock"] and row["reference_s"] is not None:
            row["delta_s"]=round(row["psp_s"]-row["reference_s"],4)
            if row["method"]=="HUD":
                row["within_tolerance"]=abs(row["delta_s"])<=TOLERANCE
    report["hud_tolerance_s"]=TOLERANCE
    return report


def passed(report):
    if not report or not report.get("estimated_press_ticks") or not report.get("estimated_action_ticks"):
        return False
    spans=report["spans"]
    if [(s["name"],s["start"],s["end"]) for s in spans]!=list(SPANS):
        return False
    keys={key for pair in PROMPTS for key in pair} | {"fire","fire2","fire3"}
    return all(s["method"]=="HUD" and s["within_tolerance"] is True for s in spans
               if s["start"] in keys and s["end"] in keys)
