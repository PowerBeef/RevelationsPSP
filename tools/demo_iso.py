"""Build a private PSP game ISO from the disc executable, room archive and route movies."""
import argparse
import hashlib
from pathlib import Path
from struct import unpack_from
import subprocess
import sys
import tempfile

import demo
import pages
import replay

ROOT=Path("build/isos")
PROGRAM=Path("build/episode-disc")
NAME="Revelations-EP16-Demo.iso"
DATA="UMD_DATA.BIN"
ID=b"RVEP-00001|0000000000000000|0001|G"
SFO="PSP_GAME/PARAM.SFO"
BOOT="PSP_GAME/SYSDIR/EBOOT.BIN"
USER="PSP_GAME/USRDIR/"
ROOMS=USER+"ROOMS.BIN"
DISC_ARCHIVE=("disc0:/"+ROOMS).encode()
FILES=(DATA,SFO,BOOT,ROOMS)+tuple(USER+p.name for p in demo.FULL[1:])


def folder(run):
    return ROOT/replay.run_path(run).name


def stage(root):
    pack=replay.PACK.read_bytes()
    split=pages.validate(pack)
    sources={SFO:PROGRAM/"PARAM.SFO",BOOT:PROGRAM/"episode.prx",ROOMS:replay.PACK.with_name("rooms.bin")}
    movies=demo.route_movies()
    sources.update({USER+p.name:p for p in movies})
    expected={DATA:hashlib.sha256(ID).hexdigest()}
    (root/DATA).write_bytes(ID)
    for key,src in sources.items():
        if src.is_symlink() or not src.is_file():
            raise ValueError(f"invalid input {src}")
        data=src.read_bytes()
        if key==BOOT:
            demo.check_program((root/SFO).read_bytes(),data,disc_archive=DISC_ARCHIVE)
            if pack[:split] not in data:
                raise ValueError("disc executable has a different resident pack")
        if key==ROOMS and data!=pack[split:]:
            raise ValueError("wrong room archive")
        expected[key]=hashlib.sha256(data).hexdigest()
        if src in movies and expected[key]!=movies[src]:
            raise ValueError(f"movie changed since conversion: {src.name}")
        dest=root/key
        dest.parent.mkdir(parents=True,exist_ok=True)
        dest.write_bytes(data)
    return expected


def build_image(root,image,files):
    # Name every file individually. Omit host filesystem metadata and ;1 suffixes.
    opts="iso9660:volume-id=RVEP00001,iso9660:!joliet,iso9660:!rockridge,iso9660:!pad,iso9660:!allow-vernum"
    subprocess.run(["bsdtar","-cf",image,"--format","iso9660","--options",opts,
                    "-C",root,*files],check=True)


def inspect(image):
    if image.is_symlink() or not image.is_file():
        raise ValueError("missing or linked ISO")
    with image.open("rb") as f:
        f.seek(16*2048)
        pvd=f.read(2048)
    if (len(pvd)!=2048 or pvd[:7]!=b"\x01CD001\x01" or pvd[40:72].rstrip()!=b"RVEP00001"
            or unpack_from("<H",pvd,128)[0]!=2048
            or unpack_from("<I",pvd,80)[0]*2048!=image.stat().st_size):
        raise ValueError("wrong or truncated ISO volume")
    entries=subprocess.check_output(["bsdtar","-tf",image],text=True).splitlines()
    names=[s.rstrip("/") for s in entries]
    if sorted(names)!=sorted((*FILES,".","PSP_GAME","PSP_GAME/SYSDIR","PSP_GAME/USRDIR")):
        raise ValueError("unexpected disc contents")
    hashes={}
    for name in FILES:
        data=subprocess.check_output(["bsdtar","-xOf",image,name])
        if not data or (name==DATA and data!=ID):
            raise ValueError(f"invalid disc entry {name}")
        if name==SFO:
            sfo=data
        if name==BOOT:
            demo.check_program(sfo,data,disc_archive=DISC_ARCHIVE)
        hashes[name]=hashlib.sha256(data).hexdigest()
    return hashes


def checksum(image):
    return f"{replay.digest(image)}  {image.name}\n"


def export(run):
    out=folder(run)
    if out.exists():
        raise FileExistsError(f"preserving {out}, choose a fresh RUN")
    out.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=out.parent) as temp:
        root=Path(temp)/"game"
        root.mkdir()
        expected=stage(root)
        image=Path(temp)/NAME
        build_image(root,image,FILES)
        if inspect(image)!=expected:
            raise ValueError("disc payload changed during packaging")
        signature=checksum(image)
        out.mkdir()
        image.rename(out/NAME)
        (out/"SHA256SUMS").write_text(signature,encoding="ascii")


def recheck(run):
    root=folder(run)
    image=root/NAME
    if (root/"SHA256SUMS").read_text(encoding="ascii")!=checksum(image):
        raise ValueError("ISO changed since export")
    inspect(image)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run",required=True)
    parser.add_argument("--verify",action="store_true")
    opts=parser.parse_args()
    try:
        (recheck if opts.verify else export)(opts.run)
        print("Verified private game ISO and all three movies in",folder(opts.run)/NAME)
    except (OSError,ValueError,KeyError,TypeError,subprocess.SubprocessError) as e:
        sys.exit(f"ISO packaging failed. {e}")
