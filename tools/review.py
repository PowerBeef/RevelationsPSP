"""Rebuild the Episode 1 evidence in a new directory. Never rewrite a take or a replay."""
import argparse
import csv
import json
from pathlib import Path
import shutil
import subprocess
import sys

import encounter
import encounter_video
import graphics_audit
import parity
import reference
import replay
import timing


TAKE = Path("build/take")
MARKS = Path("docs/take.csv")
FIXTURES = ("grab_inputs.inc", "action_inputs.inc")


def reference_id():
    files = ["episode1.ctm", "reference.mp4", "video_pts.txt", "native.txt",
             "changes.txt", "readings.txt"]
    with MARKS.open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    if [row["event"] for row in rows] != parity.EVENTS:
        raise ValueError("review the reference event order in docs/take.csv")
    for row in rows:
        if row["native"]:
            files.append(f"native/{int(row['native']):03}.png")
    hashes = {f: replay.digest(TAKE / f) for f in files}
    if (hashes["episode1.ctm"] != reference.CTM_SHA256
            or hashes["reference.mp4"] != reference.VIDEO_SHA256):
        raise ValueError("the CTM and video must match the reviewed Azahar take")
    return dict(files=hashes, annotations=replay.digest(MARKS))


def check_fixtures(ref):
    for file in FIXTURES:
        if (ref / file).read_bytes() != (Path("runtime/episode") / file).read_bytes():
            raise ValueError(f"projected input drift in {file}. Investigate before updating fixtures")


def check_report(report, focused, baseline):
    if (report["views"] != len(parity.EVENTS) or report["views"] != report["total"]
            or [row["event"] for row in report["events"]] != parity.EVENTS):
        raise ValueError("incomplete or unexpected visual coverage")
    if not encounter.passed(report["encounter"]):
        raise ValueError("missing, excluded or divergent HUD interval")
    if focused and not report["encounter"].get("focused_run"):
        raise ValueError("inconsistent focused and full-route evidence")
    if baseline and not report["baseline_views"]:
        raise ValueError("no identical Azahar reference images in the selected baseline")


def workload(audit, *, landmarks=None):
    if landmarks is None:
        landmarks=len(parity.EVENTS)
    probe = audit["probe"]
    cross = probe.get("ppsspp_crosscheck")
    if (not cross or cross["landmarks"] != landmarks or cross["differing_state"]
            or not cross["same_frames"] or not cross["same_world_peak"]):
        raise ValueError(f"host/PPSSPP replay mismatch. Inspect the traces. {cross}")
    frame = probe["all"]
    values = dict(pack_bytes=audit["pack"]["bytes"], frames=frame["frames"],
                world_triangles_p95=frame["world_triangles"]["p95"],
                world_triangles_peak=frame["world_triangles"]["peak"],
                world_draws_p95=frame["world_draws"]["p95"],
                skin_slots_peak=frame["skin_slots"]["peak"],
                gloss_slots_peak=frame["gloss_slots"]["peak"],
                lock_draws=probe["first_prompt"]["draws"] if probe["first_prompt"] else None)
    if probe["first_prompt"] and "prop_draws" in probe["first_prompt"]:
        values["prop_draws"]=probe["first_prompt"]["prop_draws"]
    # Preserve older review summaries byte for byte. Only the newer probe
    # reports the capacity alongside the high-water mark.
    if "skin_limit" in frame:
        pack=audit["pack"]
        values.update(resident_bytes=pack["resident_bytes"],stream_arena_bytes=pack["stream_arena"],
                      actor_edram_bytes=pack["actor_hot_bytes"],world_draws_peak=frame["world_draws"]["peak"],
                      skin_capacity=frame["skin_limit"]["peak"],gloss_capacity=frame["gloss_limit"]["peak"],
                      clip_vertices_peak=frame["clip_vertices"]["peak"],clip_capacity=frame["clip_limit"]["peak"],
                      list_restarts_peak=frame["fallbacks"]["peak"])
    return values


def inspection_preview(stick, output, status):
    """Keep emulated PCM on its recorded clock. Never stretch a slow presentation."""
    count=status["inspection_frames"]
    if count!=174:
        raise ValueError("unexpected drain timeline")
    events=parity.read_events(stick)
    onset=events["grate"]["seconds"]
    for name,tick in (("call",23),("reply",102),("dim",145),("ooze",174)):
        if round((events[name]["seconds"]-onset)*30)!=tick:
            raise ValueError(f"incorrect drain phase for {name}")
    subprocess.run(["ffmpeg","-nostdin","-v","error","-f","rawvideo",
                    "-pixel_format","bgr565le","-video_size","512x272","-framerate","30",
                    "-i",stick/"inspection.bgr565","-f","s16le","-ar","44100","-ac","2",
                    "-ss",f'{status["audio_start"]/44100:.8f}',"-t",f"{count/30:.8f}",
                    "-i",stick/"audio.s16le","-vf","crop=480:272:0:0",
                    "-c:v","libx264","-crf","14","-pix_fmt","yuv420p","-c:a","aac",
                    "-movflags","+faststart",output],check=True)


def check_baseline(baseline):
    if baseline is None:
        return None
    report = baseline / "parity/report.json"
    if not report.is_file():
        raise ValueError("BASELINE must contain parity/report.json and memstick/*.raw")
    # Older hand-made snapshots only have a report and images. A generated
    # review must also have completed every check before it can be reused.
    manifest = baseline / "review.json"
    if not manifest.exists():
        if baseline.resolve().parent == Path("build/reviews").resolve():
            raise ValueError(f"incomplete review in {baseline}")
        return None
    previous = json.loads(manifest.read_text())
    if replay.digest(report) != previous["report_sha256"]:
        raise ValueError("baseline report changed after review")
    if "audit_sha256" in previous:
        audit = baseline / "graphics-audit/audit.json"
        if (replay.digest(audit) != previous["audit_sha256"]
                or previous.get("pairs") not in (len(replay.EARLIER_EVENTS),len(parity.EVENTS))
                or workload(json.loads(audit.read_text()),landmarks=previous["pairs"]) != previous["workload"]):
            raise ValueError("baseline workload changed after review")
    return previous


def write_notes(dest, summary, spans):
    """Start a local review sheet. Leave human observations for actual play and hardware."""
    capture = summary["capture"]
    lines = [
        f"# Episode 1 review · {summary['run']}", "",
        "[Frame comparison](parity/index.html) · [Graphics audit](graphics-audit/index.html) · "
        "[Events](memstick/events.csv) · [Measurements](review.json)", "",
        f"Automated checks passed for {summary['pairs']} pairs and {len(spans)} HUD intervals. "
        f"The largest absolute timing difference was {summary['max_hud_delta_ms']:g} ms.",
    ]
    if capture["build"]:
        state = "with local changes" if capture["dirty"] else "clean at capture"
        lines += [f"Git base `{capture['commit'][:12]}`, {state}. "
                  f"Runtime and converter digest `{capture['build']['source'][:12]}`."]
    else:
        lines += ["Legacy capture. Original executable and pack identity are unknown."]
    if capture.get("pack_version")=="EP16":
        lines += ["", "[Grate inspection and dialogue](inspection.mp4) · 30 simulation ticks per second. "
                  "Use the accompanying vblank log to identify any playback slowdown."]
    if capture["focused"]:
        lines += ["", "[Held-input failure and retry](encounter/missed.mp4) · "
                  "[Victory comparison](encounter/comparison.mp4) · [PSP recording](encounter/psp.mp4) · "
                  "[Focus trace results](encounter/verification.json)"]
    lines += ["", "## Local durations", "",
              "Speed and App FPS come from Azahar. PSP durations use simulation ticks. "
              "Differences are PSP minus Azahar within the same action.", "",
              "| Interval | Azahar s | PSP s | Difference ms | Speed | App FPS |",
              "| --- | ---: | ---: | ---: | ---: | ---: |"]
    for span in spans:
        speed, fps = (span["clock"][k] for k in ("speed_pct","game_fps"))
        lines.append(f"| {span['name']} | {span['reference_s']:.4f} | {span['psp_s']:.4f} "
                     f"| {1000*span['delta_s']:+.1f} | {speed[0]}–{speed[1]}% | {fps[0]}–{fps[1]} |")
    lines += ["", "## PPSSPP presentation", "",
              "Each count covers the combat trace only. Two display refreshes per frame is the target. "
              "Investigate longer frames separately from the simulation and from physical PSP timing.", "",
              "| Trace | Frames checked | Two refreshes | Longer | Peak refreshes |",
              "| --- | ---: | ---: | ---: | ---: |"]
    for key, sample in capture["evidence"]["summary"].items():
        label = "[Route combat](memstick/fight.csv)" if key == "route" else "Focused victory"
        counts = sample["combat_vblanks"]
        total, regular = sum(counts.values()), counts.get("2", 0)
        lines.append(f"| {label} | {total:,} | {regular:,} | {total-regular:,} | {max(map(int, counts))} |")
    baseline = "No earlier review was supplied."
    if summary["baseline"]:
        baseline = (f"Control `{Path(summary['baseline']).name}`. "
                    f"{summary['shared_views']} views share the same Azahar image with the control.")
        if not summary["baseline_build_recorded"]:
            baseline += " The control has no recorded executable identity."
    lines += ["", "## Host workload", "", baseline + " Changes are candidate minus control. "
              "A dash means the measurement is unavailable. These counts cannot establish console speed.",
              "", "| Measure | Current | Change |", "| --- | ---: | ---: |"]
    for key, value in summary["workload"].items():
        change = summary.get("workload_change", {}).get(key)
        current = f"{value:,}" if value is not None else "—"
        delta = f"{change:+,}" if change is not None else "—"
        lines.append(f"| {key.replace('_',' ').capitalize()} | {current} | {delta} |")
    lines += ["", "## Manual review still required", "",
              "- [ ] Compare the [hatch](graphics-audit/index.html#lock), "
              "[lower passage](graphics-audit/index.html#lower) and "
              "[grab](graphics-audit/index.html#struggle) in the full PSP view and matched crop.",
              "- [ ] Check the galley note and backsplash during aim. Compare the drain prompt, dialogue and fade separately.",
              "- [ ] Test interactive controls, reverse travel and checkpoint reload.",
              "- [ ] Record physical PSP-1000 pacing, memory, input delay and audio results.",
              "", "Document the decision, remaining differences and next experiment here.", ""]
    (dest / "review.md").write_text("\n".join(lines))


def review(name, image, baseline=None):
    root, capture = replay.load(name, require_build=True)
    previous = check_baseline(baseline)
    identity = reference_id()
    dest = Path("build/reviews") / f"{name}-{replay.timestamp()}"
    print("Writing local review to", dest, flush=True)
    dest.mkdir(parents=True)
    stick, clocks, ref = dest/"memstick", dest/"take", dest/"azahar"
    stick.mkdir()
    clocks.mkdir()
    # Snapshot only comparison frames and logs, never the emulator profile or saves.
    for file in capture["evidence"]["files"]:
        if file.startswith("memstick/"):
            shutil.copyfile(root/file, dest/file)
            if replay.digest(dest/file) != capture["evidence"]["files"][file]:
                raise ValueError(f"capture changed while copying {file}")
    timing.analyze(TAKE, clocks)
    reference.extract(TAKE, ref, MARKS, audio=True, clocks=clocks)
    check_fixtures(ref)
    if capture.get("pack_version")=="EP16":
        inspection_preview(stick,dest/"inspection.mp4",capture["evidence"]["summary"]["route"]["status"])
    clips = None
    if capture["focused"]:
        clips = dest / "encounter"
        encounter_video.generate(root/"encounter/stick", clips,
                                 json.loads((ref/"encounter.json").read_text()), clocks)
    report = parity.generate(stick, ref, dest/"parity", video=TAKE/"reference.mp4",
                             clips=clips, baseline=baseline, clocks=clocks)
    check_report(report, capture["focused"], baseline)
    graphics = dest / "graphics-audit"
    audit = graphics_audit.audit(image, stick, graphics)
    metrics = workload(audit)
    for event in parity.EVENTS:
        if not (graphics / (event + "-480.png")).is_file():
            raise ValueError(f"missing verified full-width image for {event}")
    if capture["build"] and capture["build"] != replay.build_id(capture["focused"]):
        raise ValueError("build changed during review")
    spans = [s for s in report["encounter"]["spans"] if s["method"] == "HUD"]
    summary = dict(run=name, capture=capture, reference=identity,
                   report_sha256=replay.digest(dest/"parity/report.json"),
                   audit_sha256=replay.digest(graphics/"audit.json"),
                   pairs=report["views"], hud_intervals=len(spans),
                   max_hud_delta_ms=round(1000 * max(abs(s["delta_s"]) for s in spans), 1),
                   workload=metrics, baseline=str(baseline) if baseline else None,
                   baseline_build_recorded=bool(previous and previous.get("capture", {}).get("build")),
                   shared_views=report["baseline_views"],
                   review_required=["visual fidelity", "manual controls", "physical PSP performance"])
    if previous:
        summary["workload_change"] = {
            key: value - previous["workload"][key] for key, value in metrics.items()
            if value is not None and previous["workload"].get(key) is not None
        }
    if not capture["build"]:
        print("Legacy capture. The original EBOOT and pack identity are unknown.")
    print(f"{summary['pairs']} pairs, {len(spans)} HUD spans, "
          f"maximum absolute difference {summary['max_hud_delta_ms']} ms, "
          f"{report['baseline_views']} shared baseline views.")
    if previous:
        print("Host workload changes", summary["workload_change"])
    write_notes(dest, summary, spans)
    print("Open", dest/"review.md", "for visual, manual and physical PSP review.")
    # Publish the completion marker last, leaving any partial output for diagnosis.
    marker = dest / "review.json"
    pending = marker.with_suffix(".tmp")
    pending.write_text(json.dumps(summary,indent=2,allow_nan=False)+"\n")
    pending.replace(marker)
    print("Verified review", marker)
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", required=True)
    parser.add_argument("--image", required=True, type=Path)
    parser.add_argument("--baseline", type=Path)
    args = parser.parse_args()
    try:
        review(args.run, args.image, args.baseline)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as exc:
        sys.exit(f"Review failed. {exc}")
