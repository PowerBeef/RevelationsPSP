"""Rehearse archive failures in disposable PPSSPP copies of the smoke build."""
import argparse
import json
from pathlib import Path
import shutil
from struct import unpack_from
import subprocess
import sys

import pages
import replay

CASES={
    "short":"ROOM ARCHIVE IS MISSING OR INCOMPLETE",
    "deck":"ROOM READ OR CHECKSUM FAILED",
    "neighbor":"CROSSING CANCELLED room=0 ready=1 fade=0 ammo=9 save=0",
}


def damaged_copy(case,pbp,pack):
    split=pages.validate(pack)
    archive=unpack_from("<I",pbp,36)[0]
    if not 40<=archive<len(pbp) or pbp[archive:]!=pack[split:]:
        raise ValueError("unexpected archive")
    if case=="short":
        return pbp[:-1]
    if case not in ("deck","neighbor"):
        raise ValueError("unknown test case")
    count,table=unpack_from("<II",pack,72)
    for i in range(count):
        offset,n,_,_,mask,_=unpack_from("<6I",pack,table+pages.PAGE_SIZE*i)
        if (mask&1 if case=="deck" else mask&2 and not mask&1):
            data=bytearray(pbp)
            data[archive+offset-split+n//2]^=1
            return bytes(data)
    raise ValueError("no suitable test page")


def check(name,emulator):
    command=shutil.which(emulator)
    if not command:
        raise ValueError("set PPSSPP to its SDL executable")
    root=Path("build/recovery")/replay.run_path(name).name
    root.mkdir(parents=True)
    source=Path("build/episode-smoke/EBOOT.PBP")
    pack=replay.PACK.read_bytes()
    original=replay.verify_pbp(source,pack,pages.validate(pack))
    pbp=source.read_bytes()
    evidence={}
    for case,expected in CASES.items():
        test=root/case
        stick=test/"stick"
        ini=replay.profile(stick)
        # The original build and the user's saves are never opened for writing.
        path=test/"EBOOT.PBP"
        path.write_bytes(damaged_copy(case,pbp,pack))
        with (test/"ppsspp.log").open("xb") as log:
            subprocess.run([command,"--windowed","--pause-menu-exit","--memstick",
                            stick.absolute(),path.absolute()],stdout=log,stderr=subprocess.STDOUT,
                           check=True,timeout=90)
        replay.verify_profile(ini)
        frame=stick/"io-error.raw"
        replay.check_frame(frame)
        observed=(stick/"io-error.txt").read_text().strip()
        if observed!=expected or list((stick/"PSP/SAVEDATA").glob("REVE02*/*.BIN")):
            raise ValueError(f"{case} failure was not contained, got {observed!r}")
        subprocess.run(["ffmpeg","-v","error","-f","rawvideo","-s","512x272","-pix_fmt","bgr565le",
                        "-i",frame,"-vf","crop=480:272:0:0","-frames:v","1",test/"result.png"],check=True)
        evidence[case]=dict(message=observed,frame=replay.digest(frame),copy=replay.digest(path))
        print(case,observed,flush=True)
    if replay.digest(source)!=original:
        raise ValueError("base build changed")
    (root/"results.json").write_text(json.dumps(dict(eboot=original,cases=evidence),indent=2)+"\n")


if __name__=="__main__":
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--run",default="")
    cli.add_argument("--emulator",default=replay.EMU)
    args=cli.parse_args()
    try:
        check(args.run or replay.timestamp(),args.emulator)
    except (OSError,ValueError,subprocess.SubprocessError) as error:
        sys.exit(f"Recovery check failed. {error}")
