"""Bind a console trace to its source, pack and actual compiler options."""
import hashlib
import json
import os
from pathlib import Path
from struct import unpack
import sys

import replay


def stamp(options,source,pack):
    payload=json.dumps(dict(options=options,source=source,pack=pack),
                       sort_keys=True,separators=(",",":")).encode()
    return hashlib.sha256(payload).hexdigest()[:32]


def header(tag):
    words=unpack("<4I",bytes.fromhex(tag))
    return "#define TRACE_TAG "+",".join(f"0x{x:08x}u" for x in words)+"\n"


def identity(build,source=None,pack=None):
    return stamp((build/".episode-options").read_text(),source or replay.source_id(),
                 pack or replay.digest(replay.PACK))


def verify_marker(path,tag):
    image=path.read_bytes()
    if len(tag)!=32 or image.count(b"RVT4TAG:"+bytes.fromhex(tag))!=1:
        raise ValueError(f"unexpected or missing trace marker in {path}")


def write(build):
    target=build/"trace-id.h"
    text=header(identity(build))
    if not target.exists() or target.read_text()!=text:
        target.write_text(text)


if __name__=="__main__":
    if len(sys.argv)!=2:
        sys.exit("usage: stamp.py BUILD_DIRECTORY")
    folder=Path(sys.argv[1]).resolve()
    os.chdir(Path(__file__).resolve().parents[1])
    if folder.parent!=Path("build").resolve():
        sys.exit("expected an Episode build directory")
    write(folder)
