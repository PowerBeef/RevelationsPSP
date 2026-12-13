from pathlib import Path
import csv
import json
import os
import random
import shlex
import struct
import subprocess
import tempfile
import unittest
import encounter
import encounter_video
import parity
from episode import relief, texel
from motion import MOTIONS, PAIRED, sample


def span(t):
    return dict(start_s=t,end_s=t+1,speed_pct=100,game_fps=30,
                max_video_gap_ms=18.3,flags="review")


class Capture(unittest.TestCase):
    def test_every_interval_is_checked(self):
        rows=[span(i) for i in range(3)]
        rows[1]["speed_pct"]=98
        result=encounter.clock(rows,.6,2.8)
        self.assertEqual(result["speed_pct"],[98,100])
        for field,value in (("speed_pct",97),("game_fps",19),("max_video_gap_ms",101),
                            ("flags","stale"),("flags","unknown"),("flags","counter_gap")):
            self.assertIsNone(encounter.clock([rows[0],dict(rows[1],**{field:value}),rows[2]],.6,2.8))
        self.assertIsNone(encounter.clock([rows[0],rows[2]],.6,2.8))
        self.assertIsNone(encounter.clock([rows[0],span(.9),rows[2]],.6,2.8))
        self.assertIsNone(encounter.clock(rows,.6,3.2))
        self.assertIsNone(encounter.clock(rows[1:],.6,2.2))
        with self.assertRaises(ValueError):
            encounter.clock(rows,2,1)

    def test_visible_icon_edges(self):
        template=encounter.normalize(bytes((50,240,22,120)))
        self.assertAlmostEqual(encounter.similarity(template,bytes((55,245,27,125))),1)
        self.assertEqual(encounter.similarity(template,bytes(4)),0)
        times=[i/10 for i in range(90)]
        scores=[.8 if .3<=t<=1.5 or 1.9<=t<3 or 4<=t<=6 or t==8 else 0 for t in times]
        self.assertEqual(encounter.groups(times,scores),[(.3,2.9),(4,6)])
        self.assertEqual(encounter.groups(times,[.4]*len(times)),[])
        with self.assertRaises(ValueError):
            encounter.groups(times,[])

    def test_poll_alignment_is_relative(self):
        anchors=dict(prompt1=1,release1=2,damage=3,escape=4,prompt3=6,release3=8)
        pairs=[(100,0),(300,2),(500,4)]
        ticks=encounter.project_edges([100,200,250,300,449,700,851],pairs,anchors)
        self.assertEqual(ticks,[[1,15],[15],[1,45]])
        with self.assertRaises(ValueError):
            encounter.project_edges([210,211],pairs,anchors)
        with self.assertRaises(ValueError):
            encounter.project_edges([250],pairs[::-1],anchors)
        anchors["fire"]=0
        self.assertEqual(encounter.project_actions([120,210,300,427,500,750,967],pairs,anchors,8),
                         [6,60,120])
        with self.assertRaises(ValueError):
            encounter.project_actions([208,213],pairs,anchors,8)

    def test_cue_timing_does_not_jump_to_a_louder_echo(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe=Path(tmp)/"matcher"
            compiler=shlex.split(os.environ.get("CC","cc"))
            subprocess.run([*compiler,"-std=c11","-O3","tools/match_cue.c","-lm","-o",exe],
                           check=True)
            # Two copies 170 ms apart form one event. The first matches
            # less strongly than the echo. A distinct later event still counts.
            rate=13000
            rng=random.Random(73)
            pulse=[rng.randrange(-4000,4001) for _ in range(rate//10+1)]
            recording=bytearray(2*rate*56)
            first,echo,second=3900,6110,13000
            for tick in (first,echo,second):
                signal=[x+rng.randrange(-3000,3001) for x in pulse] if tick==first else pulse
                struct.pack_into(f"<{len(signal)}h",recording,2*tick,*signal)
            pcm=struct.pack(f"<{len(pulse)}h",*pulse)+recording
            hits=subprocess.check_output([exe],input=pcm).splitlines()
            self.assertEqual([int(row.split()[0]) for row in hits],[first,second])
            self.assertLess(float(hits[0].split()[1]),float(hits[1].split()[1]))

    def test_sound_intervals_exclude_gaps_and_breaks(self):
        times=[0,.57,1.18,1.74,3.5,4.1]
        rows=[span(i) for i in range(5)]
        result=encounter.cadence(times,rows)
        self.assertEqual(result,dict(count=6,intervals=4,median_s=.585))
        rows[1]["flags"]="stale"
        self.assertEqual(encounter.cadence(times,rows)["intervals"],2)
        self.assertIsNone(encounter.cadence([.4,1.8])["median_s"])

    def test_stale_recording_rejected(self):
        events=parity.EVENTS[parity.EVENTS.index("fire"):]
        sha=encounter.fingerprint({"time":1})
        report={"reference_sha256":sha}
        proof=dict(reference_sha256=sha,events={name:i*20 for i,name in enumerate(events)})
        psp={name:dict(seconds=140+t/30) for name,t in proof["events"].items()}
        self.assertTrue(parity.same_run(proof,report,psp))
        self.assertFalse(parity.same_run(dict(proof,reference_sha256="old"),report,psp))
        self.assertFalse(parity.same_run(dict(proof,events={}),report,psp))
        psp["escape"]["seconds"]+=.1
        self.assertFalse(parity.same_run(proof,report,psp))

    def test_relief_respects_swizzled_map_dimensions(self):
        neutral=bytes.fromhex("10fc")*128
        large=(16,8,neutral)
        small=(8,8,b"".join((x+1).to_bytes(2,"little") for x in range(64)))
        w,h,lit=relief(small,large,0)
        self.assertEqual((w,h,len(lit)),(16,8,256))
        for y in range(8):
            for x in range(16):
                pos=texel(x,y,w)
                self.assertEqual(int.from_bytes(lit[pos:pos+2],"little"),y*8+x//2+1)
        with self.assertRaises(ValueError):
            relief(large,small,.5)

    def test_no_cross_clock_or_excluded_comparison(self):
        with tempfile.TemporaryDirectory() as tmp:
            folder=Path(tmp)
            path=folder/"encounter.json"
            observation=dict(name="prompt",start="damage",end="escape",clock={"game_fps":[29,30]},
                             method="HUD",reference_s=3.28)
            def compare(a,b,**changes):
                path.write_text(json.dumps(dict(spans=[dict(observation,**changes)])))
                return encounter.compare(folder,dict(damage=a,escape=b))["spans"][0]
            a,b=dict(seconds=550),dict(seconds=553.3)
            self.assertEqual(compare(a,b)["delta_s"],.02)
            self.assertTrue(compare(a,b)["within_tolerance"])
            self.assertFalse(compare(a,dict(seconds=554))["within_tolerance"])
            self.assertIsNone(compare(a,b,method="visual")["within_tolerance"])
            self.assertIsNone(compare(a,b,clock=None)["delta_s"])
            self.assertIsNone(compare(a,dict(video_seconds=553.3))["delta_s"])
            self.assertIsNone(compare(b,a)["delta_s"])
            self.assertFalse(encounter.passed(None))
            self.assertFalse(encounter.passed(dict(spans=[],estimated_press_ticks=[])))

    def test_event_names_and_fixtures(self):
        with Path("docs/take.csv").open() as f:
            annotations=list(csv.DictReader(f))
        self.assertEqual([r["event"] for r in annotations],parity.EVENTS)
        self.assertEqual(len(set(parity.EVENTS)),len(annotations))
        for _,start,end in encounter.SPANS:
            self.assertLess(parity.EVENTS.index(start),parity.EVENTS.index(end))
        recorded=Path("runtime/episode/grab_inputs.inc").read_text().splitlines()[1:]
        self.assertEqual(len(recorded),3)
        for line in recorded:
            ticks=[int(n) for n in line.strip(" {},").split(",")]
            self.assertEqual(ticks[-1],0)
            self.assertLessEqual(len(ticks),40)
            self.assertTrue(all(b-a>=2 for a,b in zip(ticks,ticks[1:-1])))
        panel=encounter_video.bar(encounter_video.font(),span(0),10,30,dict(stage=5,taps=15))
        self.assertEqual(len(panel),encounter_video.WIDTH*encounter_video.HEIGHT*3)

    def test_shared_pair_recipes_and_rotation(self):
        for key in PAIRED:
            self.assertEqual(MOTIONS[key]["pl1010"],MOTIONS[key]["em1000"])
            self.assertFalse(MOTIONS[key]["pl1020"])
        q=(.6,0,0,.8)
        self.assertEqual(sample([(0,q),(4,tuple(-x for x in q))],2,True),q)
        self.assertEqual(sample([(0,(0,0,0)),(4,(4,8,12))],3,False),(3,6,9))
