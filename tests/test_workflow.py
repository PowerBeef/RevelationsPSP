"""Synthetic capture and review fixtures. No SDK, card, videos or emulator required."""
import csv
import json
from pathlib import Path
import re
import tempfile
from struct import pack_into
import zlib
import unittest
from unittest.mock import patch

import encounter
import encounter_video
import parity
import replay
import review


class Replay(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.stick = self.root/"memstick"
        self.stick.mkdir()

    def route(self):
        with review.MARKS.open(newline="") as data:
            marks = list(csv.DictReader(data))
        trace = []
        with (self.stick/"events.csv").open("w",newline="") as f:
            writer = csv.DictWriter(f, ["event", *parity.FIELDS])
            writer.writeheader()
            for tick, mark in enumerate(marks):
                row = dict.fromkeys(parity.FIELDS, 0)
                row.update(event=mark["event"], room=mark["room"], seconds=round(tick/30,4))
                writer.writerow(row)
                if mark["event"] == "grate" or trace:
                    trace.append(dict(row, frame=tick+5, tick=len(trace), vblanks=2))
        with (self.stick/"fight.csv").open("w",newline="") as f:
            writer = csv.DictWriter(f, list(trace[0]))
            writer.writeheader()
            writer.writerows(trace)
        (self.stick/"route.txt").write_text(
            f"room 6 frames {len(marks)+4} done 1 saved 1 audio 1 samples 10240 peak_world_triangles 1 "
            "inspection_frames 4 audio_start 1024")
        (self.stick/"audio.s16le").write_bytes(bytes(10240*4))
        for name in parity.EVENTS + replay.EXTRA:
            with (self.stick/(name+".raw")).open("wb") as frame:
                frame.write(b"\x01")
                frame.truncate(512*272*2)

        with (self.stick/"inspection.bgr565").open("wb") as video:
            for name in ("grate","call","reply","dim"):
                video.write((self.stick/(name+".raw")).read_bytes())

    def test_inspection_requires_matching_motion_and_audio(self):
        self.route()
        raw=self.stick/"call.raw"
        original=raw.read_bytes()
        raw.write_bytes(b"z"+original[1:])
        with self.assertRaisesRegex(ValueError,"mismatch at call"):
            replay.check_stick(self.stick)
        raw.write_bytes(original)
        (self.stick/"audio.s16le").write_bytes(bytes(4096))
        with self.assertRaisesRegex(ValueError,"incomplete inspection"):
            replay.check_stick(self.stick)

    def test_stick_profile_and_safe_names(self):
        for name in ("", "legacy", "Legacy", "..", "../take", "x/y", "a b", "x"*65):
            with self.assertRaises(ValueError):
                replay.run_path(name)
        self.assertEqual(replay.run_path("hatch-1_a"),Path("build/runs/hatch-1_a"))
        path = replay.profile(self.stick)
        replay.verify_profile(path)
        with self.assertRaises(FileExistsError):
            replay.profile(self.stick)
        path.write_text(path.read_text().replace("FrameSkip = 0","FrameSkip = 2"))
        with self.assertRaisesRegex(ValueError,"FrameSkip"):
            replay.verify_profile(path)

    def test_accelerated_profile_cannot_replace_parity_profile(self):
        path=replay.profile(self.stick,accelerated=True)
        replay.verify_profile(path,accelerated=True)
        self.assertIn("AnisotropyLevel = 0",path.read_text())
        with self.assertRaisesRegex(ValueError,"SoftwareRenderer"):
            replay.verify_profile(path)
        path=replay.profile(self.root/"software")
        replay.verify_profile(path)
        with self.assertRaisesRegex(ValueError,"SoftwareRenderer"):
            replay.verify_profile(path,accelerated=True)

    def test_existing_run_never_launches(self):
        with (patch.object(replay,"run_path",return_value=self.root),
              patch.object(replay,"build_id",return_value={}),
              patch.object(replay.shutil,"which",return_value="test-emulator"),
              patch.object(replay.subprocess,"run") as launch):
            with self.assertRaisesRegex(ValueError,"preserving"):
                replay.capture("old","test-emulator",False)
            launch.assert_not_called()

    def test_embedded_pack_and_variant_identity(self):
        pack = self.root/"Episode1/episode.bin"
        pack.parent.mkdir()
        data=bytearray(192)
        data[:4]=b"EP16"
        pack_into("<I",data,52,len(data))
        pack_into("<4I",data,64,128,64,1,96)
        pack_into("<6I",data,96,128,64,0,zlib.crc32(data[128:]),1,2)
        pack.write_bytes(data)
        def pbp(label):
            header=bytearray(40)
            header[:4]=b"\0PBP"
            pack_into("<I",header,36,40+len(label)+128)
            return header+label+data
        interactive = self.root/"Episode1/EBOOT.PBP"
        interactive.write_bytes(pbp(b"test"))
        smoke = self.root/"episode-smoke/EBOOT.PBP"
        smoke.parent.mkdir()
        with patch.object(replay,"BUILD",self.root), patch.object(replay,"PACK",pack):
            smoke.write_bytes(b"\0PBP-stale")
            with self.assertRaisesRegex(ValueError,"does not embed"):
                replay.build_id(False)
            smoke.write_bytes(interactive.read_bytes())
            with self.assertRaisesRegex(ValueError,"distinct"):
                replay.build_id(False)
            smoke.write_bytes(pbp(b"smoke")[:-1])
            with self.assertRaisesRegex(ValueError,"does not embed"):
                replay.build_id(False)
            smoke.write_bytes(pbp(b"smoke"))
            self.assertEqual(replay.build_id(False)["files"][str(smoke)],replay.digest(smoke))

    def test_focused_capture_requires_real_retry_and_frame_counts(self):
        result = dict(room=6,done=1,audio=1,saved=1,frames=1,video_frames=1,
                      missed_frames=4,missed_written=4,samples=7350,audio_start=5880)
        for name, frames in (("encounter",1),("miss",4)):
            with (self.stick/(name+".bgr565")).open("wb") as f:
                f.truncate(frames*encounter_video.SIZE)
        (self.stick/"audio.s16le").write_bytes(bytes(7350*4))
        miss = self.stick/"miss.csv"
        data = ("event,frame,taps,hp,ammo\nprompt,1,0,100,6\ntimeout,2,1,0,6\n"
                "loss,3,1,0,6\nretry,4,0,100,6\n")
        miss.write_text(data)
        self.assertEqual(len(encounter_video.check_recording(self.stick,result)),4)
        miss.write_text(data.replace("retry,4,0,100,6","retry,4,0,100,3"))
        with self.assertRaisesRegex(ValueError,"inventory"):
            encounter_video.check_recording(self.stick,result)
        miss.write_text(data.replace("retry,4","retry,3"))
        with self.assertRaisesRegex(ValueError,"timing"):
            encounter_video.check_recording(self.stick,result)

    def test_ignore_stride_padding_when_testing_for_blank_frames(self):
        raw = self.stick/"test.raw"
        raw.write_bytes((bytes(960)+bytes([127])*64)*272)
        with self.assertRaisesRegex(ValueError,"uniform"):
            replay.check_frame(raw)
        raw.write_bytes(b"short")
        with self.assertRaisesRegex(ValueError,"truncated"):
            replay.check_frame(raw)

    def test_capture_requires_good_save_and_consistent_trace(self):
        self.route()
        summary = replay.check_stick(self.stick)
        self.assertEqual(summary["events"],len(parity.EVENTS))
        status = self.stick/"route.txt"
        valid = status.read_text()
        for change in ("saved 1", "room 6", "done 1", "audio 1", "samples 1024"):
            status.write_text(valid.replace(change,change.split()[0]+" 0"))
            with self.assertRaisesRegex(ValueError,"unsuccessful"):
                replay.check_stick(self.stick)
        status.write_text(valid)
        path = self.stick/"fight.csv"
        rows = path.read_text().splitlines()
        path.write_text("\n".join([rows[0],rows[2],rows[1],*rows[3:]]))
        with self.assertRaisesRegex(ValueError,"discontinuous"):
            replay.check_stick(self.stick)
        path.write_text("\n".join(rows[:-1]))
        with self.assertRaisesRegex(ValueError,"incomplete combat"):
            replay.check_stick(self.stick)

    def test_recheck_distinguishes_build_drift_and_changed_capture(self):
        self.route()
        with (patch.object(replay,"run_path",return_value=self.root),
              patch.object(replay,"build_id",return_value={"source":"changed"})):
            with self.assertRaisesRegex(ValueError,"incomplete"):
                replay.load("control")
            record = dict(name="control", build={"source":"original"}, focused=False,
                          evidence=replay.evidence(self.root, False))
            (self.root/"capture.json").write_text(json.dumps(record))
            self.assertEqual(replay.load("control")[1],record)
            with self.assertRaisesRegex(ValueError,"runtime, pack or EBOOT"):
                replay.load("control",require_build=True)
            with (self.stick/"lock.raw").open("r+b") as f:
                f.write(b"\x02")
            with self.assertRaisesRegex(ValueError,"changed after recording"):
                replay.load("control")


class Review(unittest.TestCase):
    def test_generated_notes_keep_manual_evidence_open(self):
        with tempfile.TemporaryDirectory() as folder:
            dest = Path(folder)
            evidence = dict(summary=dict(route=dict(combat_vblanks={"2":9, "4":1})))
            summary = dict(run="test", capture=dict(build=None,focused=False,evidence=evidence), pairs=1,
                           max_hud_delta_ms=50, baseline=None, workload=dict(frames=4))
            span = dict(name="Test interval",reference_s=.2,psp_s=.15,delta_s=-.05,
                        clock=dict(speed_pct=[98,100],game_fps=[29,30]))
            review.write_notes(dest,summary,[span])
            notes = (dest/"review.md").read_text()
            self.assertIn("Legacy capture",notes)
            self.assertIn("| -50.0 | 98–100% | 29–30 |",notes)
            self.assertIn("| 10 | 9 | 1 | 4 |",notes)
            self.assertIn("[ ] Record physical",notes)
            self.assertNotIn("comparison.mp4",notes)

    def test_input_fixture_drift_is_actionable(self):
        with tempfile.TemporaryDirectory() as folder:
            p = Path(folder)
            (p/review.FIXTURES[0]).write_text("changed")
            with self.assertRaisesRegex(ValueError,"input drift"):
                review.check_fixtures(p)

    def test_partial_baseline_and_replaced_report(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            with self.assertRaisesRegex(ValueError,"BASELINE"):
                review.check_baseline(root)
            (root/"parity").mkdir()
            report = root/"parity/report.json"
            report.write_text("{}")
            self.assertIsNone(review.check_baseline(root))
            previous = dict(report_sha256=replay.digest(report))
            (root/"review.json").write_text(json.dumps(previous))
            self.assertEqual(review.check_baseline(root),previous)
            report.write_text("replaced")
            with self.assertRaisesRegex(ValueError,"changed after review"):
                review.check_baseline(root)

    def test_visual_coverage_cannot_substitute_for_hud_or_clips(self):
        n = len(parity.EVENTS)
        report = dict(views=n,total=n,baseline_views=0,events=[dict(event=k) for k in parity.EVENTS],
                      encounter=None)
        with self.assertRaisesRegex(ValueError,"HUD"):
            review.check_report(report,False,None)
        spans = [dict(name=name,start=a,end=b,method="HUD",within_tolerance=True)
                 for name,a,b in encounter.SPANS]
        report["encounter"] = dict(spans=spans,estimated_press_ticks=[1],estimated_action_ticks=[2])
        review.check_report(report,False,None)
        with self.assertRaisesRegex(ValueError,"focused"):
            review.check_report(report,True,None)
        with self.assertRaisesRegex(ValueError,"identical"):
            review.check_report(report,False,Path("control"))
        spans[0]["within_tolerance"] = False
        with self.assertRaisesRegex(ValueError,"HUD"):
            review.check_report(report,False,None)
        report["views"] -= 1
        with self.assertRaisesRegex(ValueError,"coverage"):
            review.check_report(report,False,None)

    def test_probe_comparison_is_required(self):
        valid = dict(landmarks=len(parity.EVENTS), differing_state=[],same_frames=True,same_world_peak=True)
        for change in ({"landmarks":0},{"differing_state":["lock"]},{"same_frames":False},
                       {"same_world_peak":False}):
            probe = dict(ppsspp_crosscheck=valid | change)
            with self.assertRaisesRegex(ValueError,"host/PPSSPP"):
                review.workload(dict(probe=probe))


class Instructions(unittest.TestCase):
    def test_landmarks_and_clock_domains(self):
        with review.MARKS.open(newline="") as stream:
            rows = list(csv.DictReader(stream))
        self.assertEqual([m["event"] for m in rows],parity.EVENTS)
        self.assertEqual({int(m["room"]) for m in rows},set(range(7)))
        self.assertTrue(all(float(m["video_seconds"])>=0 for m in rows))
        self.assertEqual(replay.FIGHT[0],"fire")
        self.assertEqual(replay.FIGHT[-1],"victory")

    def test_documented_targets_and_local_sources_exist(self):
        root = Path.cwd()
        groups = re.findall(r"^([\w-]+(?: +[\w-]+)*):", (root/"Makefile").read_text(), re.M)
        targets = {target for group in groups for target in group.split()}
        for path in [root/"AGENTS.md",root/"README.md",*(root/"docs").glob("*.md")]:
            text = path.read_text()
            for target in re.findall(r"(?:^|\x60)make ([a-z][a-z0-9-]+)",text,re.M):
                self.assertIn(target, targets, f"{path} refers to missing make target")
            for url in re.findall(r"\]\(([^)]+)\)",text):
                if url.startswith(("https://","http://")):
                    continue
                name, _, anchor = url.partition("#")
                local = (path.parent/name).resolve() if name else path
                if local.is_relative_to(root/"build"):
                    continue
                self.assertTrue(local.exists(),f"{path} links to missing {url}")
                if anchor and local.suffix == ".md":
                    headings = re.findall(r"^#{1,6} (.*)$",local.read_text(),re.M)
                    slugs = {re.sub(r"[^\w\s-]","",h.lower()).strip().replace(" ","-")
                             for h in headings}
                    self.assertIn(anchor,slugs,f"{path} links to missing heading in {url}")
