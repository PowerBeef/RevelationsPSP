"""Export only the interactive demo and optional route movies for private playtests."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
from struct import unpack_from
import sys
from zipfile import BadZipFile, ZIP_DEFLATED, ZipFile

import pages
import replay
import story

ROOT=Path("build/demos")
PROGRAM=Path("build/episode-demo/EBOOT.PBP")
GAME=Path("PSP/GAME/REVDEMO")
CORE=(GAME/"EBOOT.PBP",)
FULL=CORE+tuple(GAME/(stem+".RVM") for stem,_,_,_ in story.ROUTE)
ARCHIVES={"Revelations-EP16-Demo.zip":FULL,"Revelations-EP16-Core.zip":CORE}

GUIDE="""REVELATIONS   /   EPISODE 1 DEMO   /   EP16
Private playtest. Keep this build and its game data on your own devices.

INSTALL
Choose one ZIP and extract it. Both contain the same seven-room game.
Demo includes the opening, galley and ending movies. Core contains only
EBOOT.PBP. No card image, BIOS or extra room files go on the test device.

PPSSPP     Open the extracted PSP/GAME/REVDEMO/EBOOT.PBP.
PSP        Use a homebrew-capable system. Copy the REVDEMO folder into
           PSP/GAME on the Memory Stick. Launch the demo from Game.
MOVIES     Keep INTRO.RVM, GALLEY.RVM and ENDING.RVM beside EBOOT.PBP.
           Start pauses or resumes. Cross skips.

Start the EBOOT directly, with no old emulator state. Use a fresh folder
for a Core test so leftover movies cannot play. Both versions autosave to
PSP/SAVEDATA/REVE02DEMO and resume the newest demo checkpoint on boot.
The regular game and automated test saves are separate. Preserve existing
folders before transferring. Allow writes to finish before quitting.

PLAY
Nub or D-pad   Move and turn       L + steer   Strafe
R              Run                 Circle      Quick turn
Select         Map                 Start       Pause or resume
Cross          Interact, attack up close, tap repeatedly to escape
Triangle       Hold to focus       Square      Break lock or fire

Follow the lifebuoy to the stairs. At the chained hatch, press Square,
then Cross. Follow gold markers on the map. Check the drain in the galley.
Tap and release Cross during a grab. Release and press again to retry.

WHILE PAUSED
D-pad Up jumps to the galley. Triangle restarts at the deck.
Square reloads the latest checkpoint.

COMPARE DEVICES
Record the device, firmware or PPSSPP version, renderer and resolution.
Check the chain, both directions through a hatch, the lower passage and
the refrigerator note when aiming in the galley. Try a grab, a retry and
a cold reload. Record emulation speed separately from game FPS.
"""

def folder(run):
    return ROOT/replay.run_path(run).name


def check_demo(path):
    # Reject a replay, live build or renamed diagnostic even if it uses
    # exactly the same asset pack. Inspect the embedded executable itself.
    data=path.read_bytes()
    if len(data)<40 or data[:4]!=b"\0PBP":
        raise ValueError("invalid PSP executable")
    offsets=unpack_from("<8I",data,8)
    if (not 40==offsets[0]<offsets[1]<=offsets[6]<offsets[7]<len(data)
            or tuple(sorted(offsets))!=offsets):
        raise ValueError("invalid demo sections")
    check_program(data[offsets[0]:offsets[1]],data[offsets[6]:offsets[7]])


def check_metadata(sfo,category):
    # The loader follows the key and value offsets in PARAM.SFO. Strings
    # elsewhere in the file do not establish a title, ID or launch mode.
    if len(sfo)<20 or not sfo.startswith(b"\0PSF"):
        raise ValueError("invalid demo metadata")
    keys,values,count=unpack_from("<III",sfo,8)
    if not 20+16*count<=keys<values<=len(sfo):
        raise ValueError("invalid demo metadata tables")
    fields={}
    for i in range(count):
        key,fmt,n,capacity,offset=unpack_from("<HHIII",sfo,20+16*i)
        end=sfo.find(b"\0",keys+key,values)
        name=sfo[keys+key:end]
        if (end<=keys+key or name in fields or n>capacity or values+offset+capacity>len(sfo)):
            raise ValueError("invalid demo metadata field")
        fields[name]=(fmt,sfo[values+offset:values+offset+n])
    for key,value in ((b"DISC_ID",b"RVEP00001"),(b"TITLE",b"Revelations - Episode 1 Demo"),
                      (b"CATEGORY",category)):
        if fields.get(key)!=(0x204,value+b"\0"):
            raise ValueError(f"unexpected demo {key.decode()}")
    if (fields.get(b"BOOTABLE")!=(0x404,b"\1\0\0\0")
            or (b"MEMSIZE" in fields and fields[b"MEMSIZE"]!=(0x404,bytes(4)))):
        raise ValueError("expected a bootable PSP-1000 demo")


def check_program(sfo,program,*,disc_archive=None):
    check_metadata(sfo,b"UG" if disc_archive else b"MG")
    # Both variants have the same title, checkpoints and resident pack.
    # A disc-only loader inside an EBOOT cannot find its room pages.
    archive=disc_archive or b"EBOOT.PBP"
    if (len(program)<52 or not program.startswith(b"\x7fELF\x01\x01\x01")
            or unpack_from("<HH",program,16)!=(0xffa0,8)
            or archive+b"\0" not in program
            or any(p.name.encode()+b"\0" not in program for p in FULL[1:])):
        raise ValueError("expected a PSP program with matching room and movie support")
    saves=b"ms0:/PSP/SAVEDATA/REVE02"
    if (any(saves+b"DEMO/"+s+b".BIN\0" not in program for s in (b"A",b"B"))
            or saves+b"/" in program or saves+b"TEST/" in program):
        raise ValueError("wrong demo checkpoint slots")


def route_movies():
    index=json.loads((story.BUILD/"story.json").read_text())
    movies={}
    for stem,clip,_,_ in story.ROUTE:
        item=index[stem]
        path=story.BUILD/(stem+".RVM")
        if (path.is_symlink() or not path.is_file() or item["id"]!=clip
                or item["bytes"]!=path.stat().st_size):
            raise ValueError(f"wrong route movie {stem}")
        movies[path]=item["sha256"]
    return movies


def verify(root):
    files=(*FULL,*map(Path,ARCHIVES),Path("PLAYTEST.txt"))
    hashes={}
    for path in files:
        if (root/path).is_symlink() or not (root/path).is_file():
            raise ValueError(f"missing or linked demo file {path}")
        hashes[path]=replay.digest(root/path)
    if {p.relative_to(root) for p in (root/"PSP").rglob("*") if p.is_file()}!=set(FULL):
        raise ValueError("unexpected files in the demo installation")
    check_demo(root/CORE[0])
    for name,items in ARCHIVES.items():
        with ZipFile(root/name) as z:
            if z.namelist()!=[p.as_posix() for p in items]:
                raise ValueError(f"unexpected contents in {name}")
            for p in items:
                with z.open(p.as_posix()) as f:
                    h=hashlib.sha256()
                    for chunk in iter(lambda:f.read(1024*1024),b""):
                        h.update(chunk)
                if h.hexdigest()!=hashes[p]:
                    raise ValueError(f"mismatched {p.name} in {name}")
    return "".join(f"{digest}  {p.as_posix()}\n" for p,digest in hashes.items())


def export(run):
    root=folder(run)
    if root.exists():
        raise FileExistsError(f"preserving {root}, choose a fresh RUN")
    pack=replay.PACK.read_bytes()
    check_demo(PROGRAM)
    expected={CORE[0]:replay.verify_pbp(PROGRAM,pack,pages.validate(pack))}
    expected.update({GAME/p.name:h for p,h in route_movies().items()})
    (root/GAME).mkdir(parents=True)
    for path,digest in expected.items():
        src=PROGRAM if path==CORE[0] else story.BUILD/path.name
        if src.is_symlink() or not src.is_file():
            raise ValueError(f"invalid input {src}")
        shutil.copyfile(src,root/path)
        if replay.digest(root/path)!=digest:
            raise ValueError(f"changed or incomplete copy of {path.name}")
    (root/"PLAYTEST.txt").write_text(GUIDE,encoding="ascii")
    # Deliberately enumerate files. A local test stick can contain saves,
    # captured video, profile settings and previous releases.
    for name,items in ARCHIVES.items():
        with ZipFile(root/name,"x",compression=ZIP_DEFLATED,compresslevel=6) as z:
            for p in items:
                z.write(root/p,p.as_posix())
    hashes=verify(root)
    with (root/"SHA256SUMS").open("x",encoding="ascii") as f:
        f.write(hashes)


def recheck(run):
    root=folder(run)
    if (root/"SHA256SUMS").read_text(encoding="ascii")!=verify(root):
        raise ValueError("demo changed since export")


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--run",required=True)
    cli.add_argument("--verify",action="store_true")
    opts=cli.parse_args()
    try:
        (recheck if opts.verify else export)(opts.run)
        print("Verified private demo, full and core ZIPs in",folder(opts.run))
    except (OSError,ValueError,KeyError,TypeError,BadZipFile) as e:
        sys.exit(f"Demo packaging failed. {e}")
