"""Add the hardware study to the existing local Azahar / PSP image review."""
from hashlib import sha256
from html import escape
import json
import os
from pathlib import Path
from urllib.parse import quote
import re
import shutil
import subprocess


def paired_views(out, stick):
    """Only pair current, identified source files from the same parity report."""
    parity = out.parent/"parity"
    path = parity/"report.json"
    if stick is None or not path.is_file():
        return [], []
    events, stale = [], []
    ffmpeg = shutil.which("ffmpeg")
    for event in json.loads(path.read_text())["events"]:
        name = event["event"]
        if not re.fullmatch("[a-z][a-z0-9_]*",name):
            raise ValueError("unexpected parity view name")
        raw = stick/(name+".raw")
        source = out.parent/"azahar"/(name+".png")
        if not event.get("visual"):
            continue
        if (not raw.is_file() or raw.stat().st_size!=512*272*2 or
                sha256(raw.read_bytes()).hexdigest()!=event["PSP"].get("sha256") or
                not source.is_file() or
                sha256(source.read_bytes()).hexdigest()!=event["Azahar"].get("sha256") or
                not all((parity/f"{name}-{kind}.png").is_file() for kind in ("Azahar","PSP"))):
            stale.append(name)
            continue
        item = dict(event=name,reference=event.get("reference",{}),
                    psp=event["PSP"]["gameplay"] or {},native=None)
        if ffmpeg:
            # Inspect the full framebuffer. The existing parity crop omits
            # thirteen displayed pixels per side. Drop only the stride padding.
            image = out/f"{name}-480.png"
            subprocess.run([ffmpeg,"-v","error","-y","-f","rawvideo","-pixel_format","bgr565le",
                            "-video_size","512x272","-i",raw,"-vf","crop=480:272:0:0",
                            "-frames:v","1",image],check=True)
            item["native"] = image.name
        events.append(item)
    return events, stale


def generate(out, stick, audit):
    events, stale = paired_views(out, stick)
    data = dict(audit=audit,events=events,stale=stale,
                parity=stick is not None and (out.parent/"parity/index.html").is_file())
    template = Path(__file__).with_suffix(".html").read_text()
    docs = Path(__file__).resolve().parents[1]/"docs"
    template = template.replace("../../docs/", quote(os.path.relpath(docs,out))+"/")
    # Populate the first valid pair while the document parses. Missing assets
    # leave no image elements to request, including on a capture-free checkout.
    initial = next((r for r in events if r["event"]=="lock"),events[0] if events else None)
    for key,kind in (("source","Azahar"),("port","PSP")):
        file = "../parity/"+initial["event"]+"-"+kind+".png" if initial else None
        tag = (f'<img id="{key}" src="{file}" alt="{kind} · {initial["event"]}">'
               if file else "")
        template = template.replace("__"+key.upper()+"_VIEW__",tag)
    for key,path,alt in (("door","om1000/om1000_000_BM","Orange hatch with stencilled markings"),
                         ("chain","om1600/om1600_BM","Red padlock and metal link atlas")):
        file = audit["source"]["previews"].get("model/chara/om/"+path)
        tag = f'<img src="{escape(file)}" alt="{alt}">' if file else ""
        template = template.replace("__"+key.upper()+"_TEXTURE__",tag)
    serialized = json.dumps(data,allow_nan=False,separators=(",",":")).replace("<","\\u003c")
    (out/"index.html").write_text(template.replace("__REVIEW_DATA__",serialized))
    print(out/"index.html",len(events),"paired views,",len(stale),"stale or missing")
