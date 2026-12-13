"""Assemble private local PSP builds and bind copied traces to the matching executable."""
import argparse
import json
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

import card
import pages
import profile_report
import replay
import stamp
import story


ROOT=Path("build/device")
RESULTS=Path("build/device-results")
APPS={
    "Episode1":("RevEpisode1","play"),
    "profile":("RevBench","scripted"),
    "profile-live":("RevTrace","interactive"),
    "profile-compact":("RevLite","scripted"),
    "profile-ram":("RevRAM","scripted"),
    "profile-soak":("RevSoak","scripted"),
    "profile-matte":("RevMatte","scripted"),
}
NOTICE="""Private local test kit. Contains converted game content.
Keep all files, footage and recordings local. Never publish or upload this folder.

Use a homebrew-capable PSP and a separate test stick. Preserve any existing
game directories and savedata. Copy only the desired subfolders of PSP/GAME.
Keep the file EBOOT.PBP intact. The room archive is inside it.

RevEpisode1 is live play. It reads and writes REVE02.
If .RVM files are present, copy them alongside its EBOOT. Press Start to
pause or resume playback and Cross to skip. The trace builds omit movies.
RevTrace is live play with a log. Press Start, then Select, to close the log and exit.
RevBench runs the full scripted route. It checks the final checkpoint and exits.
RevLite runs the same script with the compact player mesh.
RevRAM runs the same script with the hot texture copies disabled.
RevMatte disables the additional suit reflection pass on the same route.
RevSoak repeats the scripted run five times without restarting the program.
Allow about 12 minutes and at least 10 MiB of free space for its log.
Every recording build uses REVE02TEST. Back it up on the test stick first.
Return to the system menu before reading storage. Keep PSP/REVTRACE/T*.BIN files.
The trace header selects the matching build when imported.

Record the console model, firmware, storage, power, cold or warm start, run order,
any observed hitch, missing cue, transition or save issue. Use the full device
protocol in docs/IMPLEMENTATION.md. A complete automated trace is one piece
of evidence. Check controls, sound and the LCD separately.
"""


def base(name):
    return ROOT/replay.run_path(name).name


def toolchain():
    compiler=shlex.split((Path("build/profile/.episode-options")).read_text())[0]
    version=subprocess.check_output([compiler,"--version"],text=True).splitlines()[0]
    sdk=Path(subprocess.check_output(["psp-config","--pspsdk-path"],text=True).strip())
    paths={"build.mak":sdk/"lib/build.mak","libpspgu.a":sdk/"lib/libpspgu.a",
           "libpspjpeg.a":sdk/"lib/libpspjpeg.a",
           "psp-gcc":Path(shutil.which("psp-gcc") or "psp-gcc")}
    return dict(compiler=version,sha256={k:replay.digest(v) for k,v in paths.items()})


def application(root,build):
    return root/"PSP/GAME"/APPS[build][0]/"EBOOT.PBP"


def inspect_build(build,pack,split,source,digest):
    folder=Path("build")/build
    path=folder/"EBOOT.PBP"
    sha=replay.verify_pbp(path,pack,split)
    directory,mode=APPS[build]
    flags=shlex.split((folder/".episode-options").read_text())
    expected={"-DVECTOR_SKIN"}
    expected.add("-DEPISODE_FILMS" if mode=="play" else "-DPROFILE")
    if mode=="scripted":
        expected.update(("-DBENCH","-DCAPTURE"))
    if build=="profile-compact":
        expected.add("-DSIMPLE_LEAD")
    if build=="profile-ram":
        expected.add("-DDIRECT_MAPS")
    if build=="profile-matte":
        expected.add("-DNO_SUIT")
    if build=="profile-soak":
        expected.add("-DSOAK")
    active={f for f in flags if f.startswith("-D") and not f.startswith("-D_PSP_FW_VERSION=")}
    if expected!=active:
        raise ValueError(f"unexpected options for {build}. Rebuild with its default settings")
    tag=None
    if mode!="play":
        tag=stamp.identity(folder,source,digest)
        stamp.verify_marker(path,tag)
    return dict(directory=directory,mode=mode,flags=sorted(active),sha256=sha,bytes=path.stat().st_size,
                build_tag=tag,savedata="REVE02" if mode=="play" else "REVE02TEST")


def kit(name,include_story=False):
    root=base(name)
    if root.exists():
        raise FileExistsError(f"preserving existing kit {root}")
    pack=replay.PACK.read_bytes()
    split=pages.validate(pack)
    source=replay.source_id()
    digest=replay.digest(replay.PACK)
    builds={key:inspect_build(key,pack,split,source,digest) for key in APPS}
    meta=dict(version=3,private=True,created_utc=replay.timestamp(),source=source,card=card.SHA256,
              pack=dict(version=pack[:4].decode(),sha256=digest,bytes=len(pack),resident=split),
              tools=toolchain(),builds=builds)
    if include_story:
        details=json.loads((story.BUILD/"story.json").read_text())
        meta.update(version=4,movies={})
        for stem,clip,_,_ in story.ROUTE:
            item=details[stem]
            if item["id"]!=clip or item["sha256"]!=replay.digest(story.BUILD/(stem+".RVM")):
                raise ValueError("changed source movie")
            meta["movies"][stem]={k:item[k] for k in ("id","bytes","sha256")}
    root.mkdir(parents=True)
    for key in builds:
        target=application(root,key)
        target.parent.mkdir(parents=True)
        shutil.copyfile(Path("build")/key/"EBOOT.PBP",target)
        if replay.digest(target)!=builds[key]["sha256"]:
            raise ValueError(f"incomplete copy of {key}")
    for stem in meta.get("movies",{}):
        target=application(root,"Episode1").with_name(stem+".RVM")
        shutil.copyfile(story.BUILD/target.name,target)
    (root/"READ-ME.txt").write_text(NOTICE)
    with (root/"identity.json").open("x") as out:
        json.dump(meta,out,indent=2)
        out.write("\n")
    return verify(name)


def verify(name):
    root=base(name)
    manifest=json.loads((root/"identity.json").read_text())
    keys=set(APPS)
    if manifest.get("version")==1:
        keys.remove("profile-soak")
    if manifest.get("version") in (1,2):
        keys.remove("profile-matte")
    if (manifest.get("version") not in (1,2,3,4) or manifest.get("private") is not True or
            manifest.get("card")!=card.SHA256 or set(manifest["builds"])!=keys):
        raise ValueError("unexpected device kit")
    expected={application(root,key) for key in keys}
    if manifest.get("version")==4:
        movies=manifest.get("movies",{})
        if set(movies)!={s for s,_,_,_ in story.ROUTE}:
            raise ValueError("incomplete movie set")
        for stem,clip,_,_ in story.ROUTE:
            path=application(root,"Episode1").with_name(stem+".RVM")
            info=movies[stem]
            if (path.is_symlink() or not path.is_file() or info["id"]!=clip or
                    path.stat().st_size!=info["bytes"] or replay.digest(path)!=info["sha256"]):
                raise ValueError(f"changed or missing movie {stem}")
            expected.add(path)
    if {path for path in (root/"PSP").rglob("*") if path.is_file()}!=expected:
        raise ValueError("incomplete kit or extra files in PSP directory")
    seen=set()
    for key in keys:
        folder,mode=APPS[key]
        entry=manifest["builds"][key]
        path=application(root,key)
        if (entry["directory"]!=folder or entry["mode"]!=mode or path.is_symlink() or
                path.stat().st_size!=entry["bytes"] or replay.digest(path)!=entry["sha256"] or
                entry["sha256"] in seen):
            raise ValueError(f"changed or duplicated executable {folder}")
        seen.add(entry["sha256"])
        if mode!="play":
            stamp.verify_marker(path,entry["build_tag"])
    print("Verified",len(seen),"private local builds in",root)
    return manifest


def identify(meta,manifest):
    matches=[key for key,entry in manifest["builds"].items()
             if entry["build_tag"] and entry["build_tag"]==meta.get("build_tag")]
    if len(matches)!=1:
        raise ValueError("trace does not identify exactly one recording build in this kit")
    key=matches[0]
    if (meta["pack"]!=manifest["pack"]["version"] or meta["pack_bytes"]!=manifest["pack"]["bytes"]
            or meta["mode"]!=manifest["builds"][key]["mode"]):
        raise ValueError("inconsistent program, trace mode or pack")
    return key


def ingest(name,run,trace,source,model,storage,power,context):
    manifest=verify(name)
    if not all(str(t).strip() for t in (model,storage,power,context)):
        raise ValueError("record model, storage, power and test conditions")
    data=trace.read_bytes()
    meta,_=profile_report.decode(data)
    key=identify(meta,manifest)
    out=RESULTS/replay.run_path(name).name/replay.run_path(run).name
    out.mkdir(parents=True)
    original=out/"trace.bin"
    with original.open("xb") as f:
        f.write(data)
    info=dict(kit=name,run=run,source=source,model=model,power=power,storage=storage,context=context,
              manifest=replay.digest(base(name)/"identity.json"),build=key,
              eboot=manifest["builds"][key]["sha256"],trace=replay.digest(original))
    (out/"conditions.json").write_text(json.dumps(info,indent=2)+"\n")
    report=profile_report.analyze(original,out,source,model,
                                  f"{storage} | {power} | {context}",manifest["builds"][key]["build_tag"],
                                  expected_routes=5 if key=="profile-soak" else 1)
    print(key,"budget observations",report["budget_checks"])
    return out


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    actions=p.add_subparsers(dest="cmd",required=True)
    for command in ("kit","verify","ingest"):
        task=actions.add_parser(command)
        task.add_argument("--kit",required=True)
        if command=="kit":
            task.add_argument("--story",action="store_true")
    task.add_argument("trace",type=Path)
    task.add_argument("--run",required=True)
    task.add_argument("--source",required=True,choices=["console","PPSSPP"])
    for arg in ("model","storage","power","context"):
        task.add_argument("--"+arg,required=True)
    args=p.parse_args()
    try:
        if args.cmd=="ingest":
            ingest(args.kit,args.run,args.trace,args.source,args.model,args.storage,args.power,args.context)
        elif args.cmd=="kit":
            kit(args.kit,args.story)
        else:
            verify(args.kit)
    except (ValueError,OSError,KeyError,TypeError,subprocess.CalledProcessError) as e:
        sys.exit(f"Device workflow failed. {e}")
