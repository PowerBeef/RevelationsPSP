"""Verify both focused PPSSPP runs and render them against the reviewed Azahar take."""
import argparse
import csv
import json
from pathlib import Path
import re
import subprocess
from bisect import bisect_right
from collections import Counter
from encounter import cadence, clock, fingerprint, PROMPTS

RATE=30
SIZE=512*272*2
STAGES=("QUIET","REVEAL","APPROACH","WINDUP","CATCH","GRAB","RELEASE",
        "RECOVERY","STAGGER","COLLAPSE","CLEAR","DEFEAT","RETRY")
ENCODE=["-c:v","libx264","-preset","veryfast","-crf","15","-pix_fmt","yuv420p",
        "-c:a","aac","-b:a","160k","-movflags","+faststart"]


def rows(file):
    with file.open(newline="") as stream:
        return list(csv.DictReader(stream))


def check_recording(root, result):
    """Raw capture and retry checks that need no Azahar input."""
    if (result["room"]!=6 or any(result[k]!=1 for k in ("done","audio","saved")) or
            result["missed_frames"]<=0 or result["frames"]<=0 or result["samples"]<=0 or
            result["video_frames"]!=result["frames"] or result["missed_frames"]!=result["missed_written"]):
        raise ValueError("unsuccessful focused replay")
    for key,file in (("frames","encounter"),("missed_frames","miss")):
        if (root/(file+".bgr565")).stat().st_size!=result[key]*SIZE:
            raise ValueError("incomplete framebuffer stream")
    sound_size=(root/"audio.s16le").stat().st_size
    min_samples=result["audio_start"]+result["frames"]*44100//RATE
    if (result["audio_start"]<result["missed_frames"]*44100//RATE or
        sound_size%4 or sound_size<4*max(result["samples"],min_samples)):
        raise ValueError("truncated audio")
    miss=rows(root/"miss.csv")
    if ([m["event"] for m in miss]!=["prompt","timeout","loss","retry"] or
        [int(m["taps"]) for m in miss]!=[0,1,1,0] or miss[3]["hp"]!="100" or
        miss[3]["ammo"]!=miss[0]["ammo"] or miss[1]["hp"]!="0"):
        raise ValueError("expected held-button failure and inventory-preserving retry")
    frames=[int(m["frame"]) for m in miss]
    if frames!=sorted(set(frames)) or frames[0]<1 or frames[-1]!=result["missed_frames"]:
        raise ValueError("unexpected failure trace timing")
    return miss


def validate(root, reference):
    pairs=(root/"route.txt").read_text().split()
    result=dict(zip(pairs[::2],map(int,pairs[1::2]),strict=True))
    miss=check_recording(root,result)
    fail_ticks=int(miss[1]["frame"])-int(miss[0]["frame"])
    observed=reference["timeout"]["reference_s"]
    if observed is None or abs(fail_ticks/RATE-observed)>.1:
        raise ValueError("timeout does not match the measured prompt")
    events=rows(root/"events.csv")
    trace=rows(root/"fight.csv")
    if (not events or events[0]["event"]!="fire" or float(events[0]["seconds"])!=0 or
            events[-1]["event"]!="victory" or len(trace)!=result["frames"]):
        raise ValueError("incomplete encounter")
    index={row["event"]:round(float(row["seconds"])*RATE) for row in events}
    if len(index)!=len(events) or list(index.values())!=sorted(set(index.values())):
        raise ValueError("encounter events out of order")
    with (root/"encounter.bgr565").open("rb") as stream:
        for key,frame in index.items():
            stream.seek(frame*SIZE)
            if stream.read(SIZE)!=(root/(key+".raw")).read_bytes():
                raise ValueError(f"event {key} belongs to another recording")
    support=[]
    swings=[]
    contacts=[]
    attempted=set(reference["estimated_action_ticks"])
    for i,r in enumerate(trace):
        if int(r["frame"])!=i+1 or int(r["tick"])!=int(trace[0]["tick"])+min(i,index["victory"]):
            raise ValueError("lost simulation tick")
        if int(r["assists"])!=len(support):
            if (r["clear"]!="1" or r["moving"]!="0" or int(r["stage"]) in (4,5,6)
                    or int(r["assists"])!=len(support)+1):
                raise ValueError(f"invalid support at tick {i}")
            support.append(i)
        if r["swing_cue"]=="1":
            swings.append(i)
        if r["close_hit"]=="1":
            if not swings or i-swings[-1]!=3:
                raise ValueError(f"unexpected contact frame {i}")
            contacts.append(i)
        prior=int(trace[i-1]["stage"]) if i else 2
        if prior in (2,3,7,8) and (r["command_cross"]=="1")!=(i in attempted):
            raise ValueError(f"outside-prompt commands diverged at tick {i}")
    for (start,end),presses in zip(PROMPTS,reference["estimated_press_ticks"],strict=True):
        duration=index[end]-index[start]
        sent=[i for i in range(1,duration+1) if trace[index[start]+i]["command_cross"]=="1"]
        if sent!=[p for p in presses if p<=duration] or len(sent)!=int(trace[index[end]]["taps"]):
            raise ValueError(f"recorded press sequence diverged at {start}")
    if not 0<len(contacts)<len(swings):
        raise ValueError("expected both contact and missed swings")
    return result, trace, dict(reference_sha256=fingerprint(reference),events=index,
          swings=cadence([i/RATE for i in swings]),swing_ticks=swings,close_hit_ticks=contacts,
          failed_prompt_ticks=fail_ticks,failed_prompt_s=round(fail_ticks/RATE,4),
          failed_start_frame=int(miss[0]["frame"]),support_ticks=support,
          support_pair_gaps_s=[(b-a)/RATE for a,b in zip(support,support[1:]) if b-a<30],
          vblank_histogram=dict(Counter(int(r["vblanks"]) for r in trace)),
          longer_frames=[int(r["frame"]) for r in trace if int(r["vblanks"])>2],
          frames=result["frames"],missed_frames=result["missed_frames"])


# Match the in-game labels. Keep counters outside the capture area.
def font():
    text=(Path(__file__).resolve().parents[1]/"runtime/labels.h").read_text()
    glyphs=[int(s,16) for s in re.findall("0x[0-9a-f]+",text.split("glyph[] = {")[1].split("}")[0])]
    alphabet=dict(zip("ABCDEFGHIJKLMNOPQRSTUVWXYZ",glyphs,strict=True))
    for char,pattern in zip("0123456789.:%-/ ",("75557","26227","71747","71717","55711",
             "74717","74757","71111","75757","75717","00002","02020","51245","00700","11244","00000"),strict=True):
        alphabet[char]=int(pattern,8)
    return alphabet


WIDTH,HEIGHT=1440,82
INK=bytes.fromhex("101a24")
MINT=bytes.fromhex("7ce5cb")
GOLD=bytes.fromhex("ffce83")
WHITE=bytes.fromhex("f2f7fa")
GRAY=bytes.fromhex("b8c3cd")


def bar(glyphs,counter,stamp,tick,trace):
    panel=bytearray(INK*(WIDTH*HEIGHT))
    def rect(x,y,w,h,c):
        for line in range(y,y+h):
            start=(line*WIDTH+x)*3
            panel[start:start+3*w]=c*w
    def label(x,y,text,color,k=3):
        for char in text:
            value=glyphs[char]
            for n in range(15):
                if value & (1 << (14-n)):
                    rect(x+k*(n%3),y+k*(n//3),k,k,color)
            x+=k*4
    rect(0,HEIGHT-4,720,4,MINT)
    rect(720,HEIGHT-4,720,4,GOLD)
    rect(719,12,2,52,bytes.fromhex("314455"))
    label(22,14,"AZAHAR / 3DS",MINT,4)
    label(742,14,"PPSSPP / PSP",GOLD,4)
    label(22,47,f"VIDEO  {stamp//60:02.0f}:{stamp%60:05.2f}",GRAY)
    label(390,17,f'{counter["speed_pct"]}% SPEED',WHITE)
    label(550,17,f'{counter["game_fps"]} APP FPS',WHITE)
    label(390,47,"RECORDED GAMEPLAY",GRAY)
    label(742,47,f"SIM  {tick/RATE:05.2f} S   30 HZ",GRAY)
    if trace:
        caption=STAGES[int(trace["stage"])]
        if caption=="GRAB":
            caption+=f"  {trace['taps']} TAPS"
    else:
        caption="HELD CROSS TEST"
    label(1120,17,caption,WHITE)
    label(1120,47,"PSP MIXER AUDIO",GRAY)
    return panel


def raw(root, file, time):
    return ["-f","rawvideo","-pix_fmt","bgr565le","-s","512x272","-r","30",
            "-ss",str(time),"-i",root/(file+".bgr565")]


def audio(root, start):
    return ["-f","s16le","-ar","44100","-ac","2","-ss",str(start),"-i",root/"audio.s16le"]


def render(root, take, out, report, trace, proof, result, failure=False, clocks=None):
    first=(proof["failed_start_frame"]-1) if failure else 0
    frames=(result["missed_frames"] if failure else result["frames"])-first
    stamp=report["timeout"]["begin_s"] if failure else report["anchors"]["fire"]
    sound=(first/RATE if failure else result["audio_start"]/44100)
    intervals=rows((clocks or take)/"timing.csv")
    if not clock(intervals,stamp,stamp+frames/RATE):
        raise ValueError("clip includes an unreviewable Azahar interval")
    ends=[float(r["end_s"]) for r in intervals]
    filters=("[0:v]fps=30:start_time=0,crop=800:480:453:64:exact=1,scale=720:432:flags=area,setsar=1[left];"
             "[1:v]crop=480:272:0:0,scale=720:408:flags=lanczos,pad=720:432:0:12:0x080e15,setsar=1[right];"
             "[left][right]hstack=shortest=1[game];"
             "[2:v]format=yuv420p[bar];[bar][game]vstack=shortest=1[panel]")
    command=["ffmpeg","-v","error","-y","-ss",str(stamp),"-t",str(frames/RATE),"-i",take/"reference.mp4",
             *raw(root,"miss" if failure else "encounter",first/RATE),
             "-f","rawvideo","-pix_fmt","rgb24","-s",f"{WIDTH}x{HEIGHT}","-r","30","-i","pipe:0",
             *audio(root,sound),"-filter_complex",filters,"-map","[panel]","-map","3:a","-t",str(frames/RATE),
             *ENCODE,out/("missed.mp4" if failure else "comparison.mp4")]
    glyphs=font()
    with subprocess.Popen(command,stdin=subprocess.PIPE) as proc:
        for n in range(frames):
            when=stamp+n/RATE
            interval=intervals[bisect_right(ends,when)]
            proc.stdin.write(bar(glyphs,interval,when,n,None if failure else trace[n]))
        proc.stdin.close()
        if proc.wait():
            raise ValueError("comparison encode failed")


def check_encode(path, frames, size):
    meta=json.loads(subprocess.check_output(["ffprobe","-v","error","-count_frames",
                    "-show_streams","-of","json",path]))
    v,=[s for s in meta["streams"] if s["codec_type"]=="video"]
    a,=[s for s in meta["streams"] if s["codec_type"]=="audio"]
    if ((v["width"],v["height"])!=size or int(v["nb_read_frames"])!=frames or
            v["avg_frame_rate"]!="30/1" or int(a["sample_rate"])!=44100 or
            abs(float(a["duration"])-frames/RATE)>1/RATE):
        raise ValueError(f"incorrect video frames or audio duration in {path}")


def generate(root, out, report, clocks=None):
    out.mkdir(exist_ok=True,parents=True)
    take=Path("build/take")
    result,trace,proof=validate(root,report)
    print(f"Focused replay · {proof['frames']} winning frames, {proof['missed_frames']} failure frames, "
          f"{len(proof['support_ticks'])} assists, {len(proof['close_hit_ticks'])} contacts",flush=True)
    for failure in (True,False):
        render(root,take,out,report,trace,proof,result,failure,clocks)
    subprocess.run(["ffmpeg","-v","error","-y",*raw(root,"encounter",0),*audio(root,result["audio_start"]/44100),
                    "-vf","crop=480:272:0:0","-t",str(len(trace)/RATE),*ENCODE,out/"psp.mp4"],check=True)
    check_encode(out/"comparison.mp4",len(trace),(WIDTH,HEIGHT+432))
    check_encode(out/"missed.mp4",result["missed_frames"]-proof["failed_start_frame"]+1,(WIDTH,HEIGHT+432))
    check_encode(out/"psp.mp4",len(trace),(480,272))
    subprocess.run(["ffmpeg","-v","error","-y","-ss",str(proof["events"]["struggle"]/RATE),
                    "-i",out/"comparison.mp4","-vf","scale=1100:-2","-frames:v","1",
                    out/"struggle.png"],check=True)
    (out/"verification.json").write_text(json.dumps(proof,indent=2)+"\n")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root",type=Path,default=Path("build/encounter/stick"))
    parser.add_argument("--out",type=Path,default=Path("build/encounter"))
    args=parser.parse_args()
    generate(args.root,args.out,json.loads(Path("build/azahar/encounter.json").read_text()))
