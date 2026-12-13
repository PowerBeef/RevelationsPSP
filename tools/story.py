"""Build private, audio-clocked movie streams from the supplied card."""
import argparse
from bisect import bisect_right
from hashlib import sha256
import json
from pathlib import Path
from struct import Struct, unpack_from
import subprocess
import sys
from tempfile import TemporaryDirectory
import unicodedata
import zlib

import card
import madp

# Stem, card ID, event language and delay of the selected eye in 30 Hz ticks.
# Only the galley and its aftermath have aligned Azahar audio and video.
ROUTE=(("INTRO","11_010_0","ENG",0),("GALLEY","11_088_0","ENG",2),
       ("ENDING","11_090_0","ENG",2))
STUDY=(("LONG","32_090_0","ENG",0),("COMMON","72_090_0","COMMON",0),
       ("RECAP","c1_010_0","ENG",0))
HEADER=Struct("<4s8s13I")
CAPTION=Struct("<II120s")
PACKET=Struct("<4I")
RATE=44100
FPS=30
SAMPLES=RATE//FPS
MAX_JPEG=65536
MAX_TICKS=18000
MAX_CAPTIONS=64
MAX_SIZE=1<<30
WIDTH=400
HEIGHT=240
BUILD=Path("build/Episode1")
MOVIES=Path("docs/movies.json")


def messages(data):
    """Read name/ordinal associations. Pointers in the card are not file offsets."""
    if len(data)<41 or data[:8]!=b"GMD\0\x01\x02\x01\0":
        raise ValueError("unexpected subtitle bank")
    names,entries,nbytes,tbytes,length=unpack_from("<5I",data,20)
    start=41+length
    if (not 0<names<=entries or not nbytes or not tbytes or
            start+8*names+nbytes+tbytes!=len(data) or data[start-1] or
            data[-tbytes-1] or data[-1]):
        raise ValueError("bad GMD table extent")
    keys=data[start+8*names:-tbytes-1].split(b"\0")
    words=data[-tbytes:-1].split(b"\0")
    if len(keys)!=names or len(words)!=entries:
        raise ValueError("bad GMD count")
    result={}
    for i,k in enumerate(keys):
        n,=unpack_from("<I",data,start+8*i)
        key=k.decode("ascii")
        if n>=entries or not key or key in result:
            raise ValueError("bad GMD key")
        result[key]=words[n].decode("utf-8")
    return result


def schedule(data,read_bank):
    """Resolve English and language-independent SDL tracks by parent object."""
    if len(data)<24 or data[:6]!=b"SDL\0\x15\0":
        raise ValueError("unexpected subtitle schedule")
    count,_,end,_,strings=unpack_from("<H4I",data,6)
    table=24+24*count
    if not 0<count<=256 or not table<=strings<len(data) or not end:
        raise ValueError("bad SDL directory")
    def word(offset):
        pos=strings+offset
        stop=data.find(b"\0",pos)
        if stop<=pos:
            raise ValueError("bad SDL string")
        return data[pos:stop].decode("ascii")
    rows=[unpack_from("<HH5I",data,24+i*24) for i in range(count)]
    fields=[word(r[3]) for r in rows]
    def values(parent,key,kind,size=4):
        matches=[r for r,k in zip(rows,fields) if r[2]==parent and k==key]
        if len(matches)!=1 or matches[0][0]!=kind:
            raise ValueError(f"missing or ambiguous {key}")
        _,n,_,_,_,t,v=matches[0]
        if not n or t<table or v<table or t+4*n>strings or v+size*n>strings:
            raise ValueError(f"bad {key} track extent")
        ticks=[tick&0xffffff for tick in unpack_from(f"<{n}I",data,t)]
        if any(a>=b for a,b in zip(ticks,ticks[1:])):
            raise ValueError(f"unordered {key} track")
        return ticks,unpack_from(f"<{n}{'I' if size==4 else 'B'}",data,v)
    events=[]
    for group,field in enumerate(fields):
        if field!="Subtitles":
            continue
        _,language=values(group,"Language",0x606)
        if len(language)!=1:
            raise ValueError("unexpected language track")
        if not language[0]&2:
            continue
        _,bank=values(rows[group][2],"MessageResourcePath",0xe0c)
        if len(bank)!=1:
            raise ValueError("unexpected resource track")
        path=word(bank[0]).replace("\\","/")
        if not path.startswith("msg/") or not path.endswith(("_eng","_jpn")):
            raise ValueError("unknown subtitle resource")
        texts=messages(read_bank(path[:-4]+"_eng.gmd"))
        changes,names=values(group,"IndexName",0xe0c)
        times,states=values(group,"Visible",0x309,1)
        if states[-1] or any(v>1 for v in states):
            raise ValueError("unclosed subtitle track")
        for i,start in enumerate(times):
            if not states[i]:
                continue
            j=bisect_right(changes,start)-1
            if j<0 or states[i+1]:
                raise ValueError("ambiguous subtitle start")
            if start>=end:
                # The recap includes inherited keys beyond its own SDL end.
                continue
            key=word(names[j])
            if key not in texts:
                raise ValueError("missing subtitle key")
            events.append((start,min(end,times[i+1]),texts[key]))
    if not events:
        raise ValueError("no English subtitle tracks")
    return sorted(events)


def lettering(pack):
    with pack.open("rb") as f:
        head=f.read(96)
        if len(head)!=96 or head[:4]!=b"EP16":
            raise ValueError("expected EP16 typeface")
        f.seek(unpack_from("<I",head,80)[0])
        advances=[n&127 for n in f.read(95*4)[3::4]]
        if len(advances)!=95 or not all(0<n<=16 for n in advances):
            raise ValueError("bad font metrics")
        return advances


def caption_text(text,advances):
    # The live T4 sheet covers printable ASCII. Reflow with its actual
    # advances and retain authored line breaks when they fit.
    text="".join(c for c in unicodedata.normalize("NFD",text) if not unicodedata.combining(c))
    def width(s):
        return sum(advances[ord(c)-32] for c in s)
    lines=[]
    for line in text.splitlines():
        row=""
        for word in line.split():
            if not all(32<=ord(c)<=126 for c in word) or width(word)>420:
                raise ValueError("unsupported subtitle glyph or word")
            trial=(row+" "+word).strip()
            if width(trial)>420:
                lines.append(row)
                row=word
            else:
                row=trial
        if row:
            lines.append(row)
    result="\n".join(lines).encode("ascii")
    if not result or len(lines)>3 or len(result)>119 or b"<" in result:
        raise ValueError("subtitle does not fit PSP display")
    return result


def subtitles(events,advance,lead,frames):
    if len(events)>MAX_CAPTIONS:
        raise ValueError("too many subtitles")
    table=bytearray()
    last=0
    for start,end,text in events:
        if not last<=start<end<=frames:
            raise ValueError("overlap or subtitle outside movie")
        table.extend(CAPTION.pack(start+lead,end+lead,caption_text(text,advance)))
        last=end
    return table


def images(stream):
    buf=bytearray()
    while chunk:=stream.read(65536):
        buf.extend(chunk)
        while (pos:=buf.find(b"\xff\xd9"))!=-1:
            frame=bytes(buf[:pos+2])
            del buf[:pos+2]
            if (len(frame)>MAX_JPEG or not frame.startswith(b"\xff\xd8") or
                    b"\xff\xc0\0\x11\x08\0\xf0\x01\x90\x03\x01\x22" not in frame):
                raise ValueError("expected baseline 400 by 240 4:2:0 JPEG")
            yield frame
        if len(buf)>MAX_JPEG:
            raise ValueError("unbounded JPEG")
    if buf:
        raise ValueError("incomplete JPEG")


def encode(source):
    # MOFLEX is alternating stereo. The odd eye matched the reviewed take.
    args=["ffmpeg","-nostdin","-xerror","-v","error","-f","moflex","-i",source,
          "-vf","select=mod(n\\,2),setpts=N/(30*TB)","-an","-fps_mode","passthrough",
          "-pix_fmt","yuvj420p","-c:v","mjpeg","-q:v","3","-threads:v","1",
          "-huffman","default","-f","image2pipe","-"]
    with subprocess.Popen(args,stdout=subprocess.PIPE) as process:
        try:
            yield from images(process.stdout)
        finally:
            process.stdout.close()
            if process.poll() is None:
                process.wait()
        if process.returncode:
            raise ValueError("FFmpeg movie conversion failed")


def stereo(data):
    rate,samples=madp.decode(data,2)
    if sys.byteorder!="little":
        samples.byteswap()
    pcm=subprocess.check_output(["ffmpeg","-v","error","-f","s16le","-ar",str(rate),
        "-ac","2","-i","-","-ar",str(RATE),"-ac","2","-f","s16le","-"],input=samples.tobytes())
    if not pcm or len(pcm)%4 or abs(len(pcm)//4-len(samples)*RATE/(2*rate))>1:
        raise ValueError("event audio duration changed")
    return pcm


def mux(out,clip,frames,lead,table,pcm,pictures):
    count=len(pcm)//4
    ticks=max(lead+frames,(count+SAMPLES-1)//SAMPLES)
    if (len(clip)!=8 or not 0<frames<=ticks<=MAX_TICKS or not 0<=lead<=FPS or not count
            or len(pcm)%4 or len(table)%CAPTION.size or len(table)>CAPTION.size*MAX_CAPTIONS):
        raise ValueError("bad movie inputs")
    out.write(bytes(HEADER.size))
    out.write(table)
    peak=0
    for i in range(ticks):
        jpeg=next(pictures,None) if lead<=i<lead+frames else b""
        if jpeg is None or len(jpeg)>MAX_JPEG or (lead<=i<lead+frames and not jpeg):
            raise ValueError("invalid frame count or extent")
        valid=min(SAMPLES,max(0,count-i*SAMPLES))
        block=pcm[4*i*SAMPLES:4*(i+1)*SAMPLES].ljust(4*SAMPLES,b"\0")
        crc=zlib.crc32(jpeg,zlib.crc32(block))
        out.write(PACKET.pack(i,len(jpeg),valid,crc))
        out.write(block)
        out.write(jpeg)
        peak=max(peak,len(jpeg))
    if next(pictures,None) is not None or out.tell()>=MAX_SIZE:
        raise ValueError("excess frames or stream too large")
    total=out.tell()
    head=HEADER.pack(b"RVM1",clip.encode("ascii"),WIDTH,HEIGHT,FPS,RATE,frames,count,ticks,
                     len(table)//CAPTION.size,lead,total,peak,zlib.crc32(table),0)
    out.seek(0)
    out.write(head[:-4]+zlib.crc32(head[:-4]).to_bytes(4,"little"))
    return dict(bytes=total,frames=frames,samples=count,ticks=ticks,lead=lead,
                subtitles=len(table)//CAPTION.size,max_jpeg=peak)


def convert(fp,assets,clip,track,lead,frames,advances,folder,stem):
    sources={}
    def load(path):
        data=assets[path].read(fp)
        sources[path]=sha256(data).hexdigest()
        return data
    folder.mkdir(parents=True,exist_ok=True)
    with TemporaryDirectory(dir=folder) as work:
        # Use a seekable input. A pipe can silently truncate the long study.
        source=Path(work)/"source.moflex"
        source.write_bytes(load(f"demo/d3/{clip}/{clip}.moflex"))
        pcm=stereo(load(f"sound/stream/event/{track}/{clip}_{track}.mca"))
        events=[] if track=="COMMON" else schedule(load(f"demo/d5/{clip}_id.sdl"),load)
        table=subtitles(events,advances,lead,frames)
        movie=Path(work)/(stem+".RVM")
        with movie.open("wb") as f:
            result=mux(f,clip,frames,lead,table,pcm,encode(source))
        result.update(id=clip,track=track,sources=sources,eye="odd",
                      sha256=digest(movie))
        movie.replace(folder/movie.name)
        return result


def digest(path):
    value=sha256()
    with path.open("rb") as f:
        for data in iter(lambda:f.read(1<<20),b""):
            value.update(data)
    return value.hexdigest()


def signature(advances):
    inputs=[card.SHA256,bytes(advances).hex(),digest(MOVIES),
            subprocess.check_output(["ffmpeg","-version"],text=True).splitlines()[0]]
    inputs.extend(digest(Path(p)) for p in (__file__,card.__file__,madp.__file__))
    return sha256(json.dumps(inputs).encode()).hexdigest()


def reusable(row,target,clip,stamp):
    return (isinstance(row,dict) and row.get("id")==clip and row.get("conversion")==stamp
            and target.is_file() and not target.is_symlink()
            and row.get("bytes")==target.stat().st_size and row.get("sha256")==digest(target))


def build(image,study=False,reuse=False):
    clips=STUDY if study else ROUTE
    folder=Path("build/movie-study") if study else BUILD
    census={v["id"]:v for v in json.loads(MOVIES.read_text())["clips"]}
    advances=lettering(BUILD/"episode.bin")
    stamp=signature(advances)
    index=folder/"story.json"
    existing={}
    if reuse and index.is_file():
        try:
            existing=json.loads(index.read_text())
        except (UnicodeError,json.JSONDecodeError):
            existing={}
    with image.open("rb") as fp:
        card.check_image(fp)
        assets={entry.name:entry for entry in card.files(fp)}
        manifest={}
        for stem,clip,track,lead in clips:
            count=census[clip]["frames"]
            if count%2 or not count or track not in census[clip]["mca_sec"]:
                raise ValueError("movie census mismatch")
            row=existing.get(stem) if isinstance(existing,dict) else None
            if not reusable(row,folder/(stem+".RVM"),clip,stamp):
                row=convert(fp,assets,clip,track,lead,count//2,advances,folder,stem)
                row["conversion"]=stamp
            manifest[stem]=row
            print(stem,clip,row["frames"],"frames,",row["samples"],"samples,",
                  row["subtitles"],"captions,",row["bytes"],"bytes",flush=True)
    if manifest!=existing:
        with TemporaryDirectory(dir=folder) as tmp:
            pending=Path(tmp)/index.name
            pending.write_text(json.dumps(manifest,indent=2)+"\n")
            pending.replace(index)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image",type=Path)
    parser.add_argument("--study",action="store_true")
    parser.add_argument("--reuse",action="store_true")
    args=parser.parse_args()
    try:
        build(args.image,args.study,args.reuse)
    except (KeyError,OSError,ValueError,subprocess.CalledProcessError) as e:
        sys.exit(f"Movie conversion failed. {e}")
