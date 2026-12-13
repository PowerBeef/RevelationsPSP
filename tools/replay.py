"""Capture Episode 1 on isolated PPSSPP sticks and validate saved runs offline."""
import argparse
from collections import Counter
import configparser
import csv
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
from struct import unpack_from
import pages

import encounter_video
import parity


BUILD = Path("build")
PACK = BUILD / "Episode1/episode.bin"
EMU = "/Applications/PPSSPPSDL.app/Contents/MacOS/PPSSPPSDL"
# A saved EP15 recording can still be checked against its original hashes.
# New captures always require all four phases of the close-up.
EARLIER_EVENTS=[n for n in parity.EVENTS if n not in ("grate","call","reply","dim")]
FIGHT = parity.EVENTS[parity.EVENTS.index("fire"):]
EXTRA = "chart crossing hatch cargo hall descent north bend return tables end".split()
# Only project settings. Do not import personal saves, controls or account settings.
PROFILE = {
    "General": dict(CheckForNewVersion="False", EnableCheats="False", EnablePlugins="False",
                    AutoLoadSaveState="0", PauseOnLostFocus="False"),
    "Graphics": dict(SoftwareRenderer="True", FrameSkip="0", AutoFrameSkip="False",
                     InternalResolution="1", SkipBufferEffects="False", ReplaceTextures="False"),
    "Sound": dict(Enable="True", GameVolume="0"),
    "SystemParam": dict(PSPModel="0"),
    "Network": dict(EnableWlan="False"),
}


def timestamp():
    return datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S%fZ")


def digest(path):
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            result.update(chunk)
    return result.hexdigest()


def run_path(name):
    if not re.fullmatch(r"[a-zA-Z0-9][a-zA-Z0-9_-]{0,63}", name) or name.lower() == "legacy":
        raise ValueError("use a short RUN name with letters, numbers, hyphens or underscores")
    return BUILD / "runs" / name


def source_id():
    # Include working-tree edits and new headers even before the next Git commit.
    paths = [Path("runtime") / name for name in ("labels.h", "platform.h")]
    paths.extend(p for p in Path("runtime/episode").iterdir()
                 if p.suffix in (".c", ".h", ".inc", ".mk"))
    paths.extend(Path("tools") / name for name in ("card.py", "cook.py", "episode.py", "madp.py", "motion.py",
        "props.py", "pages.py", "surfaces.py", "illumination.py", "lettering.py", "palette.py", "zones.py"))
    contents = {str(p): digest(p) for p in sorted(paths)}
    return hashlib.sha256(json.dumps(contents, sort_keys=True).encode()).hexdigest()


def verify_pbp(path,pack,split):
    pbp=path.read_bytes()
    boundary=unpack_from("<I",pbp,36)[0] if len(pbp)>=40 else 0
    if (not pbp.startswith(b"\0PBP") or not 40<=boundary<=len(pbp) or
            pack[:split] not in pbp[:boundary] or pbp[boundary:]!=pack[split:]):
        raise ValueError(f"{path} does not embed the current EP16 resident pack and room archive. Rebuild before capturing")
    return hashlib.sha256(pbp).hexdigest()


def build_id(focused):
    targets = ["Episode1", "episode-smoke"] + (["encounter-smoke"] if focused else [])
    pack = PACK.read_bytes()
    split=pages.validate(pack)
    files = {str(PACK): hashlib.sha256(pack).hexdigest()}
    for target in targets:
        path = BUILD / target / "EBOOT.PBP"
        files[str(path)] = verify_pbp(path,pack,split)
    if len(set(files.values())) != len(files):
        raise ValueError("expected distinct interactive and replay EBOOTs")
    return dict(source=source_id(), files=files)


def check_frame(path):
    if path.stat().st_size != 512 * 272 * 2:
        raise ValueError(f"truncated or wrong framebuffer format in {path}")
    data = path.read_bytes()
    # The unused 32 pixels of stride padding can contain arbitrary values.
    row = data[:2] * 480
    if all(data[i:i+960] == row for i in range(0, len(data), 1024)):
        raise ValueError(f"uniform visible frame in {path}. Verify software rendering")


def check_inspection(stick, status, frames):
    size=encounter_video.SIZE
    movie=stick/"inspection.bgr565"
    audio=stick/"audio.s16le"
    start=frames["grate"]
    count=frames["ooze"]-start
    if (status.get("inspection_frames")!=count or movie.stat().st_size!=count*size or
            status.get("audio_start",-1)<0 or status["audio_start"]+count*1470>status["samples"] or
            audio.stat().st_size%4 or audio.stat().st_size<4*status["samples"]):
        raise ValueError("incomplete inspection recording")
    with movie.open("rb") as video:
        for name in ("grate","call","reply","dim"):
            video.seek((frames[name]-start)*size)
            if video.read(size)!=(stick/(name+".raw")).read_bytes():
                raise ValueError(f"inspection frame mismatch at {name}")


def check_stick(stick, focused=False, *, earlier=False):
    words = (stick / "route.txt").read_text().split()
    status = dict(zip(words[::2], map(int, words[1::2]), strict=True))
    if (len(status)*2 != len(words) or status["room"] != 6 or status["samples"] <= 0
            or any(status[k] != 1 for k in ("done", "saved", "audio"))
            or ("video_frames" in status) != focused):
        raise ValueError(f"wrong replay type or unsuccessful completion in {stick}/route.txt")
    log = parity.read_events(stick)
    names = FIGHT if focused else EARLIER_EVENTS if earlier else parity.EVENTS
    if list(log) != names:
        raise ValueError(f"missing, extra or out-of-order events in {stick}/events.csv")
    frames = {}
    for name, state in log.items():
        tick = state["seconds"] * 30
        if abs(tick - round(tick)) > .002 or set(state) != set(parity.FIELDS):
            raise ValueError(f"incomplete or off-tick event {name}")
        frames[name] = round(tick) + (1 if focused else 5)
    if (list(frames.values()) != sorted(set(frames.values()))
            or frames[names[0]] != (1 if focused else 5) or frames["victory"] > status["frames"]):
        raise ValueError("incorrect event time origin, order or range")
    if not focused:
        with Path("docs/take.csv").open(newline="") as f:
            rooms = {row["event"]: int(row["room"]) for row in csv.DictReader(f)}
        if earlier:
            rooms={k:v for k,v in rooms.items() if k in EARLIER_EVENTS}
        if list(rooms) != names or any(log[k]["room"] != rooms[k] for k in names):
            raise ValueError("route and reference landmarks or rooms disagree")
    for name in names + (["end"] if focused else EXTRA):
        check_frame(stick / (name + ".raw"))
    with (stick / "fight.csv").open(newline="") as f:
        trace = list(csv.DictReader(f))
    start = 1 if focused else frames["inspect" if earlier else "grate"]
    if len(trace) != status["frames"] - start + 1:
        raise ValueError("incomplete combat trace")
    for i, row in enumerate(trace, start):
        if (int(row["frame"]) != i or int(row["vblanks"]) < 2 or
                int(row["tick"]) != int(trace[0]["tick"]) + min(i, frames["victory"]) - start):
            raise ValueError(f"discontinuous simulation or presentation at frame {i}")
    for name, frame in frames.items():
        if frame >= start:
            row = trace[frame-start]
            for field in ("hp", "ammo", "enemy_hp", "shots", "assists", "grabs", "escapes", "taps"):
                if int(row[field]) != log[name][field]:
                    raise ValueError(f"{name} {field} disagrees with the combat trace")
    if focused:
        encounter_video.check_recording(stick, status)
    elif not earlier:
        check_inspection(stick,status,frames)
    return dict(status=status, events=len(names), combat_vblanks=dict(Counter(r["vblanks"] for r in trace)))


def evidence(root, focused, *, earlier=False):
    files = {}
    summary = {}
    sticks = [("route", root / "memstick")]
    if focused:
        sticks.append(("fight", root / "encounter/stick"))
    for key, stick in sticks:
        summary[key] = check_stick(stick, key == "fight", earlier=earlier)
        paths = [stick / item for item in ("events.csv", "route.txt", "fight.csv")]
        names = FIGHT + ["end"] if key == "fight" else (EARLIER_EVENTS if earlier else parity.EVENTS) + EXTRA
        paths.extend(stick / (name + ".raw") for name in names)
        if key == "fight":
            paths.extend(stick / item for item in ("miss.csv", "audio.s16le", "miss.bgr565", "encounter.bgr565"))
        elif not earlier:
            paths.extend(stick / item for item in ("inspection.bgr565","audio.s16le"))
        for path in paths:
            files[str(path.relative_to(root))] = digest(path)
    return dict(summary=summary, files=files)


def load(name, require_build=False):
    if not name:
        raise ValueError("select RUN=<name> or explicitly use RUN=legacy for build/memstick")
    if name == "legacy":
        return BUILD, dict(name=name, build=None, focused=False, evidence=evidence(BUILD, False, earlier=True))
    root = run_path(name)
    path = root / "capture.json"
    if not path.is_file():
        raise ValueError(f"missing or incomplete capture {path}. Start a fresh replay with a new RUN")
    record = json.loads(path.read_text())
    earlier=("pack_version" not in record and
             record["evidence"]["summary"]["route"]["events"]==len(EARLIER_EVENTS))
    if record["name"] != name or record["evidence"] != evidence(root, record["focused"],earlier=earlier):
        raise ValueError(f"capture changed after recording in {root}")
    if require_build and record["build"] != build_id(record["focused"]):
        raise ValueError("runtime, pack or EBOOT changed. Use this run as a baseline and capture a new RUN")
    return root, record


def settings(accelerated=False):
    if not accelerated:
        return PROFILE
    # Keep the PSP's own sampler. Extra anisotropic taps can depend on the
    # host GPU's fragment groups and change rounding across draw boundaries.
    return {**PROFILE,"Graphics":{**PROFILE["Graphics"],"SoftwareRenderer":"False",
                                  "AnisotropyLevel":"0"}}


def profile(stick,*,accelerated=False):
    path = stick / "PSP/SYSTEM/ppsspp.ini"
    path.parent.mkdir(parents=True, exist_ok=False)
    config = configparser.ConfigParser()
    config.optionxform = str
    config.read_dict(settings(accelerated))
    with path.open("x") as stream:
        config.write(stream)
    return path


def verify_profile(path,*,accelerated=False):
    config = configparser.ConfigParser(strict=False, interpolation=None, delimiters=("=",))
    with path.open(encoding="utf-8-sig") as stream:
        config.read_file(stream)
    for section, expected in settings(accelerated).items():
        for key, value in expected.items():
            if config.get(section, key, fallback="").lower() != value.lower():
                raise ValueError(f"unexpected {key} setting in {path}")


def capture(name, emulator, focused):
    command = shutil.which(emulator)
    if not command:
        raise ValueError("set PPSSPP to the PPSSPPSDL executable")
    root = run_path(name)
    identity = build_id(focused)
    if root.exists():
        raise ValueError(f"preserving {root}. Choose a fresh RUN")
    if shutil.disk_usage(BUILD).free < (980 if focused else 235) * 1024**2:
        raise ValueError("insufficient disk space for new replay")
    root.mkdir(parents=True)
    record = dict(name=name, created=timestamp(), focused=focused, build=identity,pack_version="EP16",
                  commit=subprocess.check_output(["git","rev-parse","HEAD"], text=True).strip(),
                  dirty=bool(subprocess.check_output(["git","status","--porcelain"])),
                  emulator_sha256=digest(Path(command)), profile=PROFILE)
    print(f"Capturing RUN={name} in {root}", flush=True)
    jobs = [("episode-smoke", root / "memstick")]
    if focused:
        jobs.append(("encounter-smoke", root / "encounter/stick"))
    for target, stick in jobs:
        ini = profile(stick)
        print(f"Starting {target} on {stick}", flush=True)
        with (root / (target + ".log")).open("xb") as log:
            subprocess.run([command, "--windowed", "--pause-menu-exit", "--memstick",
                            stick.absolute(), (BUILD / target / "EBOOT.PBP").absolute()],
                           stdout=log, stderr=subprocess.STDOUT, check=True)
        verify_profile(ini)
        check_stick(stick, target == "encounter-smoke")
    if identity != build_id(focused):
        raise ValueError("build changed during playback. Run again with a new name")
    record["evidence"] = evidence(root, focused)
    pending = root / "capture.tmp"
    pending.write_text(json.dumps(record, indent=2) + "\n")
    pending.replace(root / "capture.json")
    print(f"Capture complete. Run make review RUN={name}")
    return record


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=("capture", "check"))
    parser.add_argument("--run", default="")
    parser.add_argument("--emulator", default=EMU)
    parser.add_argument("--focused", action="store_true")
    args = parser.parse_args()
    try:
        if args.command == "capture":
            result = capture(args.run or timestamp(), args.emulator, args.focused)
        else:
            _, result = load(args.run)
        print(json.dumps(result["evidence"]["summary"], indent=2))
    except (ValueError, OSError, KeyError, configparser.Error, subprocess.CalledProcessError) as exc:
        sys.exit(f"Replay check failed. {exc}")
