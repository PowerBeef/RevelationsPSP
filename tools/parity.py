"""Compare paired Azahar upper screens, PSP framebuffers and annotated game events."""
import argparse
import csv
import hashlib
from html import escape
import json
from math import log10, isfinite
import os
from pathlib import Path
import re
import subprocess
from urllib.parse import quote
import encounter

W,H=400,240
EVENTS="intro rail stairs crates lock landing passage store lower dining galley inspect grate call reply dim ooze fire fire2 fire3 prompt1 release1 swipe attack damage struggle escape kick prompt3 late release3 support defeat down victory".split()
FIELDS="seconds room hp enemy_hp shots hits assists damage_taken ammo reserve grabs escapes taps".split()


def read_events(folder,annotations=None):
    path=folder/"events.csv"
    events={}
    if not path.is_file():
        return events
    with path.open(newline="") as f:
        for row in csv.DictReader(f):
            name=row["event"]
            if name in events or not re.fullmatch("[a-z][a-z0-9_]*",name):
                raise ValueError(f"invalid or repeated event in {path}: {name}")
            events[name]={k:float(row[k]) for k in FIELDS if row.get(k)}
            if any(not isfinite(v) for v in events[name].values()):
                raise ValueError(f"invalid measurement for {name}")
            if annotations is not None and row.get("video_seconds"):
                t=float(row["video_seconds"])
                if not isfinite(t) or t<0:
                    raise ValueError(f"invalid recording time for {name}")
                annotations[name]=dict(offset=t,notes=row.get("notes",""),
                    source="Native PNG" if row.get("native") else "Video frame",
                    status=row.get("status","unknown"),speed=row.get("speed_pct",""),
                    fps=row.get("game_fps",""))
    return events


def frame(source):
    if not source.is_file():
        return None
    if source.suffix==".raw":
        if source.stat().st_size!=512*272*2:
            raise ValueError(f"truncated PSP frame {source}")
        opts=["-f","rawvideo","-pixel_format","bgr565le","-video_size","512x272"]
        vf="crop=454:272:13:0,scale=400:240:flags=lanczos"
    else:
        dims=subprocess.check_output(["ffprobe","-v","error","-select_streams","v:0",
            "-show_entries","stream=width,height","-of","csv=p=0",source],text=True).strip()
        if dims not in ("400,480","400,240"):
            raise ValueError(f"expected native 3DS screenshot, got {dims}")
        opts=[]
        vf="crop=400:240:0:0"
    pixels=subprocess.check_output(["ffmpeg","-v","error",*opts,"-i",source,"-vf",vf,
                                    "-frames:v","1","-pix_fmt","rgb24","-f","rawvideo","-"])
    if len(pixels)!=W*H*3:
        raise ValueError(f"bad image {source}")
    return pixels


def png(path,pixels):
    subprocess.run(["ffmpeg","-v","error","-y","-f","rawvideo","-s","400x240","-pix_fmt",
                    "rgb24","-i","-","-frames:v","1",path],input=pixels,check=True)


def graphics(image):
    y=[(54*r+183*g+19*b)>>8 for r,g,b in zip(image[::3],image[1::3],image[2::3])]
    edges=sum(abs(v-y[i-1])+abs(v-y[i-W]) for i,v in enumerate(y) if i>=W and i%W)
    return dict(luma=round(sum(y)/len(y),2),edge=round(edges/((W-1)*(len(y)//W-1)*2),2),
                dark_pct=round(100*sum(v<16 for v in y)/len(y),2))


def compare(a,b,margin):
    start,end=margin*W*3,(H-margin)*W*3
    diff=bytes(abs(l-r) for l,r in zip(a,b))
    data=diff[start:end]
    mse=sum(x*x for x in data)/len(data)
    heat=bytearray(len(diff))
    for i in range(start,end,3):
        v=max(diff[i:i+3])
        heat[i:i+3]=bytes((min(255,3*v),min(255,v),v//3))
    return dict(mae=round(sum(data)/len(data),3),
                psnr_db=round(10*log10(255**2/mse),3) if mse else "exact"),heat


def playback(video,out,clocks=None):
    if not video or not video.is_file():
        return ""
    clocks=clocks or video.parent
    if not (clocks/"timing.csv").is_file():
        return ""
    with (clocks/"timing.csv").open(newline="") as f:
        rows=[[float(r["start_s"]),float(r["end_s"]),r["speed_pct"],r["game_fps"],
               int(r["video_frames"]),r["flags"]] for r in csv.DictReader(f)]
    if not rows:
        return ""
    template=Path(__file__).with_name("playback.html").read_text()
    payload=json.dumps(rows,allow_nan=False,separators=(",",":")).replace("<",r"\u003c")
    bursts=[]
    if (clocks/"qte.csv").is_file():
        with (clocks/"qte.csv").open(newline="") as f:
            for i,r in enumerate(csv.DictReader(f),1):
                start=float(r["approx_start_s"])
                bursts.append(f'<p><a data-event="burst" data-offset="{start}" href="{quote(os.path.relpath(video,out))}#t={start}">Burst {i}</a>'
                              f' · {int(r["y_edges"])} Y presses · {int(r["x_edges"])} X presses'
                              f' · about {float(r["approx_y_per_s"]):.2f} Y presses/s</p>')
    if bursts:
        template=template.replace("</nav>","</nav>"+"".join(bursts)+
            "<p>Counts cover the full input bursts, including time outside the prompts. "
            "X and Y alternated. The minimum Y rate remains unknown.</p>")
    return template.replace("VIDEO_PATH",quote(os.path.relpath(video,out))).replace("TIMING_ROWS",payload)


def timing_table(report):
    if not report:
        return ""
    rows=[]
    for span in report["spans"]:
        result=span["within_tolerance"]
        quality=span["clock"]
        if quality:
            speeds="–".join(map(str,quality["speed_pct"]))
            rates="–".join(map(str,quality["game_fps"]))
            status=f"{speeds}% · {rates} FPS"
        else:
            status="Excluded"
        def seconds(value,signed=False):
            if value is None:
                return "—"
            return f"{value:+.3f}" if signed else f"{value:.3f}"
        label="visual estimate" if span["method"]=="visual" else "HUD"
        tag="check" if result is False else "okay" if result else ""
        rows.append(f'<tr><th>{escape(span["name"])}</th><td>{label}</td>'
                    f'<td>{seconds(span["reference_s"])}</td><td>{seconds(span["psp_s"])}</td>'
                    f'<td class="{tag}">{seconds(span["delta_s"],True)}</td><td>{status}</td></tr>')
    timeout=report["timeout"]["reference_s"]
    failed=(f'<p>Separate failed attempt · visible prompt for {timeout:.3f} s.</p>'
            if timeout else '<p>Failed attempt excluded by the timing checks.</p>')
    return ('<article id="fight"><h2>Winning attempt · local durations</h2>'
            '<p>All times in seconds. The PSP replay uses simulation ticks at 30 Hz. '
            'Each row starts at the same action on both systems. Positive differences mean a longer PSP interval. '
            'The HUD rows use the ammo display or the first and last visible prompt frames. '
            'Teal marks differences within three ticks. Visual estimates provide context only.</p>'
            '<div class="scroll"><table><thead><tr><th>Interval</th><th>Source</th><th>Azahar</th>'
            '<th>PSP</th><th>Δ</th><th>Emulator speed · App FPS</th></tr></thead><tbody>'+
            "".join(rows)+'</tbody></table></div>'+failed+'</article>')


def same_run(proof,report,psp):
    # The short test has its own inventory and time origin. Verify that the
    # measured events still line up with the full route before linking it.
    if proof.get("reference_sha256")!=report.get("reference_sha256"):
        return False
    start=psp.get("fire",{}).get("seconds")
    events=proof.get("events",{})
    if start is None or set(events)!=set(EVENTS[EVENTS.index("fire"):]):
        return False
    for name,tick in events.items():
        stamp=psp.get(name,{}).get("seconds")
        if stamp is None or round((stamp-start)*30)!=tick:
            return False
    return True


def recordings(folder,out,report,psp):
    if not folder or not report or not (folder/"verification.json").is_file():
        return ""
    proof=json.loads((folder/"verification.json").read_text())
    if not same_run(proof,report,psp):
        return '<p>The focused videos use different reference data or event times. Rebuild the focused replay and run <code>make encounter-videos</code>.</p>'
    if any(not (folder/f).is_file() for f in ("comparison.mp4","missed.mp4","psp.mp4")):
        return ""
    report["focused_run"]=proof
    base=quote(os.path.relpath(folder,out))
    timing=report.get("audio",{}).get("pair_gaps_s",[])
    gaps=proof["support_pair_gaps_s"]
    sound=""
    if timing and gaps:
        sound=(f'<p>{len(timing)} pairs of audio matches in the Azahar recording are '
               f'{min(timing):.4f}–{max(timing):.4f} s apart. The PSP replay has {len(gaps)} '
               f'partner pairs at {gaps[0]:.2f} s. A sound match alone cannot establish who fired or how much damage landed.</p>')
    original=report.get("audio",{}).get("swings",{})
    replay=proof["swings"]
    if original.get("median_s") and replay["median_s"]:
        sound+=('<p>Close attacks · '
                f'{original["count"]} candidate swing sounds in Azahar and {replay["count"]} PSP cues. '
                f'Median spacing during bursts was {original["median_s"]:.4f} s and {replay["median_s"]:.4f} s respectively. '
                f'The PSP recorded {len(proof["close_hit_ticks"])} contacts. The original hit count is unknown.</p>')
    slow=len(proof["longer_frames"])
    poster=f' poster="{base}/struggle.png"' if (folder/"struggle.png").is_file() else ""
    return (f'<article id="clips"><h2>First encounter · continuous comparison</h2>'
            f'<video controls playsinline preload="metadata"{poster} src="{base}/comparison.mp4"></video>'
            '<p>Aligned once at the first shot. The audio comes from the PSP mixer. '
            'This focused run starts with six rounds. The full route below has nine at the drain.</p>'
            f'<p><a href="{base}/missed.mp4">Failed grab and retry</a> · '
            f'<a href="{base}/psp.mp4">PSP gameplay</a> · '
            f'<a href="{base}/verification.json">Capture checks</a></p>'
            f'<p>Holding Cross registered one press. The prompt lasted {proof["failed_prompt_s"]:.3f} s on PSP.</p>'
            f'<p>PPSSPP recorded {proof["frames"]} winning frames. Frames over two display refreshes · {slow}. '
            'The clock in the clip advances with the simulation.</p>'+sound+'</article>')


def baseline_view(root,prior,item,images,margin,out):
    """Compare the two PSP builds only when the actual reference frame is identical."""
    # EP15's "inspect" showed the enemy after activation. The PNG in
    # that pair was still the pre-activation prompt. Never score across phases.
    if item["event"]=="inspect" and prior and not prior.get("pre_activation"):
        return ""
    if not prior or not prior.get("visual") or prior["Azahar"]["sha256"]!=item["Azahar"]["sha256"]:
        return ""
    name=item["event"]
    raw=root/"memstick"/(name+".raw")
    if hashlib.sha256(raw.read_bytes()).hexdigest()!=prior["PSP"]["sha256"]:
        raise ValueError(f"baseline PSP frame does not match the saved report for {name}")
    earlier=frame(raw)
    # Recompute against the current mask, even when the older report used a different one.
    old,_=compare(images[0],earlier,margin)
    item["baseline"]=dict(sha256=prior["PSP"]["sha256"],visual=old,
                          mae_change=round(item["visual"]["mae"]-old["mae"],3))
    sheet=f"{name}-progress.png"
    subprocess.run(["ffmpeg","-v","error","-y","-f","rawvideo","-s","400x240","-pix_fmt",
                    "rgb24","-i","-","-vf","tile=3x1","-frames:v","1",out/sheet],
                   input=earlier+images[1]+images[0],check=True)
    return (f'<figure class="progress"><a href="{sheet}"><img src="{sheet}" '
            f'alt="{escape(name)} in the earlier PSP build, current PSP build and Azahar"></a>'
            '<figcaption><span>Earlier PSP</span><span>Current PSP</span><span>Azahar</span></figcaption>'
            f'<p>Mean absolute RGB error against the same 3DS frame · {old["mae"]:.3f} → '
            f'{item["visual"]["mae"]:.3f}</p></figure>')


def generate(psp,ref,out,margin=32,video=None,clips=None,baseline=None,clocks=None):
    if not 0<=margin<H//2-1:
        raise ValueError("invalid HUD margin")
    prior={}
    if baseline:
        path=baseline/"parity"/"report.json"
        if path.resolve()==(out/"report.json").resolve():
            raise ValueError("keep the baseline separate from the output")
        prior={row["event"]:row for row in json.loads(path.read_text())["events"]}
    out.mkdir(exist_ok=True,parents=True)
    annotations={}
    logs=[read_events(ref,annotations),read_events(psp)]
    entries=[]
    cards=[]
    highlight=""
    for name in dict.fromkeys([*EVENTS,*logs[0],*logs[1]]):
        item={"event":name,"visual":None,"gameplay_delta":{}}
        if name=="inspect" and "grate" in logs[1]:
            item["pre_activation"]=True
        context=""
        if name in annotations:
            a=annotations[name]
            item["reference"]=a
            t=a["offset"]
            clock=f"{int(t//60):02d}:{t%60:05.2f}"
            if video and video.is_file():
                url=quote(os.path.relpath(video,out))
                clock=f'<a data-event="{name}" data-offset="{t}" href="{url}#t={t:.2f}">{clock}</a>'
            status=(f'{a["speed"]}% · {a["fps"]} game FPS' if a["status"]=="review" else
                    'Timing excluded · '+a["status"].replace("|"," · "))
            context=(f'<p>{a["source"]} · Video {clock} · {escape(status)}</p>'
                     f'<p>{escape(a["notes"])}</p>')
        pictures=[]
        images=[]
        for folder,kind,ext,log in zip((ref,psp),("Azahar","PSP"),(".png",".raw"),logs):
            src=folder/(name+ext)
            img=frame(src) if name in log else None
            images.append(img)
            item[kind]={"gameplay":log.get(name)}
            if img:
                item[kind].update(sha256=hashlib.sha256(src.read_bytes()).hexdigest(),
                    graphics=graphics(img[margin*W*3:(H-margin)*W*3]))
                file=f"{name}-{kind}.png"
                png(out/file,img)
                pictures.append(f'<figure><img src="{file}"><figcaption>{kind}</figcaption></figure>')
            else:
                pictures.append(f'<figure>{kind} · unmeasured</figure>')
        if all(images):
            item["visual"],heat=compare(*images,margin)
            png(out/f"{name}-diff.png",heat)
            pictures.append(f'<figure><img src="{name}-diff.png"><figcaption>Absolute difference ×3 in red</figcaption></figure>')
            progress=baseline_view(baseline,prior.get(name),item,images,margin,out)
            if progress:
                if name=="struggle":
                    highlight='<article id="struggle"><h2>Grab animation · before and after</h2>'+progress+'</article>'
                else:
                    context+='<details><summary>Compare PSP builds</summary>'+progress+'</details>'
        for k in FIELDS:
            if all(k in log.get(name,{}) for log in logs):
                item["gameplay_delta"][k]=round(logs[1][name][k]-logs[0][name][k],4)
        entries.append(item)
        def fmt(d):
            return " · ".join(f"{escape(k)} {v}" for k,v in d.items()) if d else "unmeasured"
        g=item["PSP"]["gameplay"] or {}
        metrics=""
        for k in ("Azahar","PSP"):
            metrics+=f'<p>{k} graphics &nbsp; {fmt(item[k].get("graphics"))}</p>'
        cards.append(f'<section><h2>{name.title()} <small>{g.get("seconds","—")} s</small></h2>'
            +context+'<div>'+"".join(pictures)+'</div>'+metrics+
            f'<p>Pixel error &nbsp; {fmt(item["visual"])}</p><p>Gameplay Δ &nbsp; {fmt(item["gameplay_delta"])}</p>'
            +f'<details><summary>Event values</summary><p>Azahar · {fmt(item["Azahar"]["gameplay"])}</p>'
            +f'<p>PSP · {fmt(g)}</p></details></section>')
    matched=sum(bool(e["visual"]) for e in entries)
    summary=f"{matched} of {len(entries)} views paired"
    windows=encounter.compare(ref,logs[1])
    media=recordings(clips,out,windows,logs[1])
    shared=sum("baseline" in e for e in entries)
    if shared:
        highlight=(f'<p>{shared} views share identical Azahar source frames with the earlier report. '
                   'The PSP runs can use different inputs. Pixel differences include lighting, pose and camera changes.</p>'
                   +highlight)
    data=dict(views=matched,total=len(entries),margin=margin,events=entries,encounter=windows,baseline_views=shared)
    (out/"report.json").write_text(json.dumps(data,indent=2)+"\n")
    (out/"index.html").write_text("""<!doctype html><html lang=en><meta charset=utf-8>
<meta name=viewport content="width=device-width,initial-scale=1"><title>Episode 1 | Comparison</title>
<style>body{background:#0b141c;color:#c7d9dc;margin:4vw auto;width:92%;max-width:1260px;font:16px/1.45 system-ui}
h1,h2{color:white}a,small,summary,strong{color:#87e4da}small{font-weight:400;margin-left:1em}
section{border-top:1px solid #36515c;margin-top:2em}div{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(300px,100%),1fr));gap:12px}
figure{margin:0;background:#10202c;text-align:center;padding-bottom:6px}img{width:100%}
.progress{margin:.7em 0}.progress figcaption{display:grid;grid-template-columns:repeat(3,1fr);font-weight:600;color:white}
#clips video{width:100%;background:#081218}p{margin:.5em 0}summary{cursor:pointer}.scroll{display:block;overflow-x:auto}
table{width:100%;border-collapse:collapse;font-variant-numeric:tabular-nums;white-space:nowrap}
td,th{border-bottom:1px solid #294553;text-align:right;padding:.43rem .55rem}
th:first-child{text-align:left}thead,tbody tr:nth-child(even){background:#10202c}
.okay{color:#87e4da}.check{color:#ffb360;font-weight:bold}</style><h1>Episode 1 &nbsp; / &nbsp; Azahar and PSP</h1>
""" +f"<strong>{summary}</strong> · Compare landmarks by eye. Views are approximate and can differ in pose and angle."
    +f"<p>400 × 240 upper screen · PSP center crop · {margin} rows masked at each edge for metrics. "
    +"Luma and edge strength use 8-bit values. Gameplay deltas subtract Azahar from PSP. "
    +"Headings use PSP simulation time. Video offsets include retries and pauses. Only aligned game clocks contribute to time deltas. An absent measurement carries no score.</p>"+highlight+media+timing_table(windows)+playback(video,out,clocks)+"".join(cards)+"</html>")
    print(summary,out/"index.html")
    return data


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--psp",type=Path,default=Path("build/memstick"))
    parser.add_argument("--ref",type=Path,default=Path("build/azahar"))
    parser.add_argument("--out",type=Path,default=Path("build/parity"))
    parser.add_argument("--video",type=Path)
    parser.add_argument("--clips",type=Path)
    parser.add_argument("--baseline",type=Path,help="snapshot containing parity/report.json and memstick/*.raw")
    parser.add_argument("--margin",type=int,default=32)
    parser.add_argument("--require-views",action="store_true")
    parser.add_argument("--require-clips",action="store_true")
    parser.add_argument("--require-complete",action="store_true")
    parser.add_argument("--require-encounter",action="store_true",
                        help="require every measured HUD interval within three PSP ticks")
    args=parser.parse_args()
    data=generate(args.psp,args.ref,args.out,args.margin,args.video,args.clips,args.baseline)
    if args.require_encounter and not encounter.passed(data["encounter"]):
        raise SystemExit("missing, excluded or divergent encounter timing")
    if args.require_clips and not (data["encounter"] or {}).get("focused_run"):
        raise SystemExit("focused capture missing or inconsistent with full route")
    if args.require_views and data["views"]!=data["total"]:
        raise SystemExit("incomplete visual coverage")
    if args.require_complete and any(not e["visual"] or "seconds" not in e["gameplay_delta"]
                                     for e in data["events"]):
        raise SystemExit("incomplete reference coverage")
