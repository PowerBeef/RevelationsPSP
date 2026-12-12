"""Read REVTRACE files from a PSP or run the isolated PPSSPP scripted benchmark."""
import argparse
from collections import Counter
import csv
import hashlib
import json
from math import ceil,isfinite
from pathlib import Path
import shutil
from struct import Struct, pack, unpack
import subprocess
import sys

import replay
import stamp

HEADER, HEADER4, TRAILER = Struct("<12I"), Struct("<12I16s4I"), Struct("<7I")
FIELDS = """frame begin_us swap_us vblanks ticks game_tick room stage flags
sequence command step_us pose_us world_us actors_us hud_us fence_us
list_bytes draws world_draws world_tri prop_draws binds skin gloss
wb_bytes clip_vertices errors free_mem largest stack_free audio_stack
samples mix_late save_request saved io_us io_bytes resident debt input_age
hp ammo taps timer assists x_bits z_bits yaw_bits pose_ids state
cpu bus vcount hot_bytes tex_hits cache_flush flags2""".split()
LEGACY=FIELDS.copy()
FIELDS+="clip_tests replaced fallbacks clip_us".split()
V1=Struct(f"<{len(LEGACY)}I")
V2=Struct(f"<{len(FIELDS)}I")
FIELDS+="transforms reused rigid ui_vertices writebacks skin_limit gloss_limit ui_limit".split()
V3=Struct(f"<{len(FIELDS)}I")
V4_FIELDS="""loader_stack save_stack trace_stack queue_pages trace_pages trace_us
actor_draws actor_indices prop_indices effect_draws effect_vertices actors_culled shade_reuse
idle_us ready_wall_us pad_stamp sample_to_swap_us edges load_room load_serial load_start_us
load_us page_bits0 page_bits1 page_bits2 checkpoint_us""".split()
FIELDS+=V4_FIELDS
ROW=Struct(f"<{len(FIELDS)}I")
PHASES = "step_us pose_us world_us actors_us hud_us fence_us".split()


def checksum(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b)*16777619) & 0xffffffff
    return h


def decode(data):
    if len(data) < HEADER.size+TRAILER.size+V1.size:
        raise ValueError("short profile or missing finalization")
    magic, version, stride, mode, size, tag, sdk, cpu, bus, avail, block, capacity = HEADER.unpack_from(data)
    fmt={1:V1,2:V2,3:V3,4:ROW}.get(version)
    if magic!=0x31545652 or not fmt or stride!=fmt.size or mode not in (0,1):
        raise ValueError("unknown REVTRACE layout")
    end, count, digest, done, audio, requested, saved = TRAILER.unpack_from(data,len(data)-TRAILER.size)
    extra={}
    if version==4:
        signature,startup,read_time,read_bytes,arena=HEADER4.unpack_from(data)[-5:]
        extra.update(build_tag=signature.hex(),startup_us=startup,initial_io_us=read_time,
                     initial_io_bytes=read_bytes,arena_bytes=arena)
    raw=memoryview(data)[(HEADER4 if version==4 else HEADER).size:-TRAILER.size]
    covered=raw
    if version==4:
        # REVTRACE 4 protects the provenance and summary too, with the
        # trailer's checksum word treated as zero during accumulation.
        covered=data[:-20]+bytes(4)+data[-16:]
    if end!=0x21444e45 or not count or len(raw)!=count*fmt.size or checksum(covered)!=digest:
        raise ValueError("incomplete or damaged telemetry")
    rows = []
    for i, values in enumerate(fmt.iter_unpack(raw),1):
        values+=(0,)*(len(FIELDS)-len(values))
        row = dict(zip(FIELDS,values,strict=True))
        if row["frame"]!=i or row["room"]>6 or not row["vblanks"]:
            raise ValueError(f"missing or invalid sample at {i}")
        if rows and (row["vcount"]-rows[-1]["vcount"]) & 0xffffffff != row["vblanks"]:
            raise ValueError(f"non-contiguous display counter at {i}")
        row["ready_us"]=sum(row[k] for k in PHASES)
        if version==4:
            if (row["load_room"]>7 or row["trace_pages"]>(i-1)//128 or row["queue_pages"]>3 or
                row["resident"]>extra["arena_bytes"] or row["ready_wall_us"]<row["idle_us"]):
                raise ValueError(f"inconsistent queue, pool or timing at {i}")
            row["ready_us"]=row["ready_wall_us"]-row["idle_us"]
        for axis in ("x","z","yaw"):
            row[axis]=unpack("<f",pack("<I",row.pop(axis+"_bits")))[0]
            if not isfinite(row[axis]):
                raise ValueError(f"invalid {axis} at {i}")
        rows.append(row)
    return dict(version=version,mode="scripted" if mode else "interactive", pack=pack("<I",tag).decode(),
                pack_bytes=size,firmware=hex(sdk),cpu_mhz=cpu,bus_mhz=bus,
                start_free=avail,start_largest=block,list_capacity=capacity,
                complete=bool(done),audio=bool(audio),requests=requested,confirmed=saved,**extra), rows


def stats(values):
    series=sorted(values)
    return {k:series[ceil(len(series)*p/100)-1] for k,p in
            (("p50",50),("p95",95),("p99",99),("max",100))}


def summarize(rows):
    n=len(rows)
    longest=streak=0
    previous=0
    for r in rows:
        if r["frame"]!=previous+1:
            streak=0
        previous=r["frame"]
        streak=streak+1 if r["vblanks"]>2 else 0
        longest=max(streak,longest)
    counters = PHASES + ("ready_us swap_us ticks list_bytes draws world_tri world_draws prop_draws "
                         "binds skin gloss wb_bytes clip_vertices io_us io_bytes resident debt "
                         "input_age hot_bytes tex_hits cache_flush clip_tests replaced fallbacks clip_us "
                         "transforms reused rigid ui_vertices writebacks skin_limit gloss_limit ui_limit").split()
    counters+="queue_pages trace_pages trace_us actor_draws actor_indices prop_indices effect_draws effect_vertices actors_culled shade_reuse idle_us ready_wall_us sample_to_swap_us load_us checkpoint_us".split()
    return dict(frames=n, elapsed_s=sum(r["swap_us"] for r in rows)/1e6,
                simulation_steps=sum(r["ticks"] for r in rows),
                repeated_presents=sum(r["ticks"]==0 for r in rows),
                catchup_presents=sum(r["ticks"]>1 for r in rows),
                world_pressure=dict(triangles_over_25000=sum(r["world_tri"]>25000 for r in rows),
                                    draws_over_100=sum(r["world_draws"]>100 for r in rows)),
                vblanks=dict(sorted(Counter(r["vblanks"] for r in rows).items())),
                on_time_pct=round(100*sum(r["vblanks"]<=2 for r in rows)/n,3),
                longest_miss_streak=longest,
                minima={k:min(r[k] for r in rows) for k in ("free_mem","largest","stack_free","audio_stack","loader_stack","save_stack","trace_stack")},
                **{k:stats(r[k] for r in rows) for k in counters})


def periods(rows,match):
    """Preserve individual waits and attempted transitions, including reversals."""
    spans=[]
    start=None
    for i,r in enumerate(rows):
        if match(r):
            if start is None:
                start=i
        elif start is not None:
            spans.append(rows[start:i])
            start=None
    if start is not None:
        spans.append(rows[start:])
    return [dict(first=span[0]["frame"],last=span[-1]["frame"],room=span[0]["room"],
                 elapsed_us=sum(r["swap_us"] for r in span),
                 zero_ticks=sum(r["ticks"]==0 for r in span),
                 vblanks=sum(r["vblanks"] for r in span)) for span in spans]


def pacing(rows,source):
    # Keep pauses, map, normal fades, saves, prefetch and trace storage in
    # the distribution. Only explicitly signalled loads or resume can be cut.
    play=[r for r in rows if not r["flags2"]&(7|256)]
    stats_play=summarize(play) if play else None
    planned={name:periods(rows,lambda r: r["flags2"]&mask)
             for name,mask in (("hatch_load",1),("resume",2),("menu_load",4),("route_reset",256))}
    holds=planned["hatch_load"]
    long_frames=[r["frame"] for r in play if r["swap_us"]>100000]
    # Include warm crossings (no hold) when measuring the wait distribution.
    doors=periods(rows,lambda r: r["flags"]&32 or r["flags2"]&1)
    for door in doors:
        door["wait_us"]=sum(h["elapsed_us"] for h in holds
                            if door["first"]<=h["first"]<=door["last"])
    gates=dict(device_evidence=source=="console",
               ten_minutes=bool(play and stats_play["elapsed_s"]>=600),
               refresh_budget=bool(play and 100*sum(r["vblanks"]<=2 for r in play)>=99*len(play)),
               gap_budget=bool(play and not long_frames),
               ready_budget=bool(play and stats_play["ready_us"]["p95"]<30000),
               free_memory=min(r["free_mem"] for r in rows)>=3*1024**2,
               door_wait=(stats(d["wait_us"] for d in doors)["p95"]<2000000 if doors else None))
    return dict(gameplay=stats_play,explicit_waits=planned,doors=doors,
                door_wait_us=stats(d["wait_us"] for d in doors) if doors else None,
                excluded_presents=len(rows)-len(play),unplanned_gaps_over_100ms=long_frames,
                failed_transitions=[r["frame"] for r in rows if r["flags2"]&8],
                budget_checks=gates)


def transfers(rows):
    events=[]
    for r in rows:
        if not r["load_room"]:
            continue
        bits=sum(r["page_bits"+str(i)]<<(32*i) for i in range(3))
        events.append(dict(frame=r["frame"],target=r["load_room"]-1,serial=r["load_serial"],
                           started_us=r["load_start_us"],duration_us=r["load_us"],
                           pages=[i for i in range(96) if (bits>>i)&1],
                           status="superseded" if r["flags2"]&16 else
                                  "read failed" if r["flags2"]&32 else "confirmed"))
    return events


SIM_FIELDS=("sequence","game_tick","room","stage","command","pose_ids","state",
            "hp","ammo","assists","taps","timer","flags","x","z","yaw")
SIM_SAMPLE=Struct("<13I3f")


def routes(rows,expected=None):
    """Compare independent simulation and command streams across complete runs."""
    starts=[0]+[i for i,r in enumerate(rows) if r["flags2"]&256]+[len(rows)]
    if expected is not None and len(starts)-1!=expected:
        raise ValueError(f"expected {expected} complete routes")
    passes=[]
    for i,(a,b) in enumerate(zip(starts,starts[1:]),1):
        part=rows[a:b]
        if (not part or {r["room"] for r in part}!=set(range(7)) or
                part[0]["room"] or part[-1]["room"]!=6 or not part[-1]["flags"]&64 or
                any(r["sequence"]!=n for n,r in enumerate(part,1))):
            raise ValueError(f"incomplete scripted route {i}")
        stream=hashlib.sha256()
        for r in part:
            stream.update(SIM_SAMPLE.pack(*(r[k] for k in SIM_FIELDS)))
        if passes and passes[0]["fingerprint"]!=stream.hexdigest():
            for tick,(x,y) in enumerate(zip(rows,part),1):
                if any(x[k]!=y[k] for k in SIM_FIELDS):
                    raise ValueError(f"simulation drift in route {i} at sample {tick}")
            raise ValueError(f"scripted route {i} duration changed")
        segment=part[1:] if i>1 else part
        passes.append(dict(first=part[0]["frame"],last=part[-1]["frame"],
                           fingerprint=stream.hexdigest(),save_requests=part[-1]["save_request"],
                           peak_bytes=max(r["resident"] for r in part),
                           free_bytes=min(r["free_mem"] for r in part),
                           ready_us=stats(r["ready_us"] for r in segment)))
    return passes


def analyze(path,out,source,model="",context="",expected_tag=None,expected_routes=None):
    meta,rows=decode(path.read_bytes())
    if expected_tag and meta.get("build_tag")!=expected_tag:
        raise ValueError("recording belongs to a different build")
    if source=="console" and not (model.strip() and context.strip()):
        raise ValueError("record --model and --context with storage, power and run conditions")
    groups = {str(room):summarize([r for r in rows if r["room"]==room])
              for room in sorted(set(r["room"] for r in rows))}
    problems = []
    if not meta["audio"] or not rows[-1]["samples"]:
        problems.append("audio output failed")
    if meta["requests"]!=meta["confirmed"]:
        problems.append("checkpoint readback failed")
    if meta["mode"]=="scripted" and (not meta["complete"] or len(groups)!=7 or
            rows[-1]["room"]!=6 or not rows[-1]["flags"]&64 or not meta["confirmed"]):
        problems.append("route or checkpoint reload incomplete")
    if any(r["errors"] or r["list_bytes"]>=meta["list_capacity"] for r in rows):
        problems.append("runtime or buffer error")
    if meta["version"]>=3 and any(
            r["skin"]>r["skin_limit"] or r["gloss"]>r["gloss_limit"] or
            r["ui_vertices"]>r["ui_limit"] or r["transforms"]+r["reused"]+r["rigid"]>r["skin"]
            for r in rows):
        problems.append("dynamic stream exceeded declared capacity")
    if any(not r["list_bytes"] or not r["draws"] for r in rows):
        problems.append("missing display-list data")
    repeated=[]
    if meta["mode"]=="scripted" and meta["version"]>=4:
        try:
            repeated=routes(rows,expected_routes)
        except ValueError as error:
            problems.append(str(error))
    report = dict(source=source,model=model,context=context,sha256=replay.digest(path),
                  header=meta,all=summarize(rows),rooms=groups,errors=problems,
                  clock_pairs=sorted(set((r["cpu"],r["bus"]) for r in rows)),
                  audio_gaps_over_35ms=rows[-1]["mix_late"],
                  long_frames=[r["frame"] for r in rows if r["swap_us"]>100000],
                  transfers=transfers(rows),
                  routes=repeated,
                  **pacing(rows,source),
                  note=("Fence wait is residual. Audio gaps are scheduling warnings. "
                        "Budget checks alone cannot certify hardware. Scripted runs advance "
                        "one step per presentation. Only live play measures catch-up."))
    out.mkdir(exist_ok=True,parents=True)
    with (out/"frames.csv").open("x",newline="") as f:
        writer=csv.DictWriter(f,fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    with (out/"metrics.json").open("x") as f:
        f.write(json.dumps(report,indent=2,allow_nan=False)+"\n")
    print(source,meta["mode"],len(rows),"presents",report["all"]["vblanks"],
          "list peak",report["all"]["list_bytes"]["max"],"bytes",out/"metrics.json")
    if problems:
        raise ValueError(", ".join(problems))
    return report


def run(name,emulator,build='profile',identity=None):
    command=shutil.which(emulator)
    if not command:
        raise ValueError("set PPSSPP to the PPSSPPSDL executable")
    root=Path("build/profiles")/replay.run_path(name).name
    root.mkdir(parents=True)
    ini=replay.profile(root/"stick")
    app=Path("build")/build/"EBOOT.PBP"
    identity=identity or dict(pack=replay.digest(replay.PACK),source=replay.source_id())
    tag=stamp.identity(app.parent,identity["source"],identity["pack"])
    pack=replay.PACK.read_bytes()
    eboot=replay.verify_pbp(app,pack,replay.pages.validate(pack))
    stamp.verify_marker(app,tag)
    identity=dict(identity,eboot=eboot,build=build,ppsspp=replay.digest(Path(command)),build_tag=tag)
    (root/"identity.json").write_text(json.dumps(identity,indent=2)+"\n")
    print("Starting scripted benchmark in",root,flush=True)
    with (root/"ppsspp.log").open("xb") as log:
        subprocess.run([command,"--windowed","--pause-menu-exit","--memstick",
                        (root/"stick").absolute(),app.absolute()],check=True,stdout=log,stderr=subprocess.STDOUT)
    replay.verify_profile(ini)
    files=list((root/"stick/PSP/REVTRACE").glob("T*.BIN"))
    if len(files)!=1 or identity["eboot"]!=replay.digest(app):
        raise ValueError("missing trace or build changed during run")
    analyze(files[0],root,"PPSSPP",expected_tag=tag,expected_routes=5 if build=="profile-soak" else 1)
    return root


def study(name,emulator,materials=False):
    """Capture isolated, sequential measurements. Never compete for one emulator window."""
    builds=(("profile-matte","profile") if materials else
            ("profile-scalar","profile-shared","profile-vector","profile-rigid"))
    identity=dict(pack=replay.digest(replay.PACK),source=replay.source_id())
    expected={b:replay.digest(Path("build")/b/"EBOOT.PBP") for b in builds}
    fingerprint=None
    for build in builds:
        label="suit" if build=="profile" else build.removeprefix("profile-")
        if replay.digest(Path("build")/build/"EBOOT.PBP")!=expected[build]:
            raise ValueError("experiment binary changed")
        root=run(name+"-"+label,emulator,build,identity)
        report=json.loads((root/"metrics.json").read_text())
        route,=report["routes"]
        if fingerprint is not None and route["fingerprint"]!=fingerprint:
            raise ValueError(f"{label} changed commands, pose or simulation state")
        fingerprint=route["fingerprint"]
        metrics=report["all"]
        print(label,{k:metrics[k]["p95"] for k in ("actors_us","ready_us","list_bytes","fence_us")},flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    sub=parser.add_subparsers(dest="cmd",required=True)
    run_args=sub.add_parser("run")
    variant=run_args.add_mutually_exclusive_group()
    variant.add_argument("--study",action="store_true")
    variant.add_argument("--materials",action="store_true")
    variant.add_argument("--soak",action="store_true")
    run_args.add_argument("--run",default="")
    run_args.add_argument("--emulator",default=replay.EMU)
    read_args=sub.add_parser("read")
    read_args.add_argument("trace",type=Path)
    read_args.add_argument("--out",required=True,type=Path)
    read_args.add_argument("--source",required=True,choices=("PPSSPP","console"))
    read_args.add_argument("--model",default="")
    read_args.add_argument("--context",default="")
    args=parser.parse_args()
    try:
        if args.cmd=="run":
            name=args.run or replay.timestamp()
            if args.study or args.materials:
                study(name,args.emulator,args.materials)
            else:
                run(name,args.emulator,"profile-soak" if args.soak else "profile")
        else:
            analyze(args.trace,args.out,args.source,args.model,args.context)
    except (ValueError,OSError,subprocess.CalledProcessError) as exc:
        sys.exit(f"Profile failed. {exc}")
