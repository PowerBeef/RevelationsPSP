"""Exact display comparisons and world texture attribution, with generated samples."""
import contextlib
import io
import json
from pathlib import Path
from struct import pack,pack_into
import tempfile
import unittest
from unittest.mock import patch

import gallery
import texture_study as study


class Gallery(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root=Path(tmp.name)
        for attr,value in (("ROOT",self.root),("VIEWS",["test"])):
            substitute=patch.object(gallery,attr,value)
            substitute.start()
            self.addCleanup(substitute.stop)

    def make(self,name,mode,exe,padding=0,pixel=33,profile="native"):
        root=self.root/name
        stick=root/"stick"
        stick.mkdir(parents=True)
        identity=[mode,exe*64,"3"*64,"4"*64,"software","5"*64]
        (root/"identity.txt").write_text(" ".join(identity))
        (root/"settings.json").write_text(json.dumps({"profile":profile}))
        row=pack("<512H",pixel,*([42]*479),*([padding]*32))
        (stick/"test.raw").write_bytes(row*272)
        (root/"gallery.json").write_text(json.dumps(gallery.evidence(root)))
        return root

    def test_display_and_padding_are_distinct(self):
        first=self.make("a","gallery","1")
        self.make("b","gallery-full","2",padding=65535)
        self.assertEqual(len(gallery.colors(first/"stick/test.raw")),480*272)
        with contextlib.redirect_stdout(io.StringIO()):
            gallery.compare("a","b")
        self.make("c","gallery-full","2",pixel=32)
        with self.assertRaisesRegex(ValueError,"272 of .* steps .1, 0, 0"):
            gallery.compare("a","c")
        self.make("d","gallery-full","2",profile="other")
        with self.assertRaisesRegex(ValueError,"matching"):
            gallery.compare("a","d")
        self.make("e","gallery-full","1")
        with self.assertRaisesRegex(ValueError,"matching"):
            gallery.compare("a","e")
        with (first/"stick/test.raw").open("r+b") as f:
            f.write(b"\x55")
        with self.assertRaisesRegex(ValueError,"changed after"):
            gallery.compare("a","b")
        (first/"gallery.json").unlink()
        with self.assertRaisesRegex(ValueError,"incomplete"):
            gallery.compare("a","b")

    def test_suit_compares_visible_pixels_after_distinct_starts(self):
        deck=self.make("deck","gallery","1",pixel=33)/"stick"
        dining=self.make("dining","gallery","1",pixel=34)/"stick"
        for stick,pad in ((deck,0),(dining,65535)):
            (stick/"test.raw").rename(stick/"entry.raw")
            for i,pose in enumerate(("stand","walking","settled")):
                row=pack("<512H",35+i,*([42]*479),*([pad]*32))
                (stick/f"{pose}.raw").write_bytes(row*272)
        self.assertEqual(gallery.suit_delta(deck,dining),dict(stand=0,walking=0,settled=0))
        with (dining/"walking.raw").open("r+b") as f:
            f.seek((185*512+140)*2)
            f.write(pack("<H",144))
        self.assertEqual(gallery.suit_delta(deck,dining),dict(stand=0,walking=1,settled=0))
        (dining/"settled.raw").write_bytes(bytes(512*272*2))
        with self.assertRaisesRegex(ValueError,"uniform"):
            gallery.suit_delta(deck,dining)
        (dining/"entry.raw").write_bytes((deck/"entry.raw").read_bytes())
        with self.assertRaisesRegex(ValueError,"different starting rooms"):
            gallery.suit_delta(deck,dining)

    def test_earlier_manifest_is_distinct_from_incomplete_runs(self):
        names=[f"v{i}" for i in range(147)]
        with patch.object(gallery,"VIEWS",names):
            manifest=self.root/"gallery.json"
            for n in (136,137,138,147):
                manifest.write_text(json.dumps({"frames":dict.fromkeys(names[:n],"test")}))
                self.assertEqual(gallery.captured_views(self.root),names[:137] if n==137 else names)
            manifest.write_text(json.dumps({"frames":dict.fromkeys(names[:137],"test")}))
            (self.root/"settings.json").write_text("{}")
            self.assertEqual(gallery.captured_views(self.root),names)

    def test_aim_catches_missing_notes_and_back_wall_swaps(self):
        from array import array
        frame=array("H",[25])*(480*272)
        for y in range(94,119):
            start=y*480+81
            frame[start:start+12]=array("H",[16])*12
        frames=[frame]*51
        with patch.object(gallery,"colors",side_effect=frames):
            self.assertEqual(gallery.check_aim(self.root)["note_pixels"],[300,300])
        obscured=array("H",[25])*(480*272)
        self.assertEqual(gallery.aim_stability([obscured]+frames[1:])["note_pixels"],[0,300])
        frames[14]=obscured
        with patch.object(gallery,"colors",side_effect=frames):
            with self.assertRaisesRegex(ValueError,"note coverage"):
                gallery.check_aim(self.root)
        frames[14]=frame[:]
        frames[14][100*480+300:100*480+380]=array("H",[21])*80
        with patch.object(gallery,"colors",side_effect=frames):
            with self.assertRaisesRegex(ValueError,"aim flicker"):
                gallery.check_aim(self.root)
        with self.assertRaisesRegex(ValueError,"incomplete"):
            gallery.aim_stability(frames[:2])

    def test_complete_reference_does_not_drop_or_double_count_triangles(self):
        a,b=self.root/"visible",self.root/"full"
        views=["a","b"]
        a.write_text("a 15 10 2 4\nb 6 6 1 1\n")
        b.write_text("b 6 6 1 1\na 15 17 2 4\n")
        self.assertEqual(gallery.match_triangles(a,b,views),(14,21))
        with self.assertRaisesRegex(ValueError,"no visibility rejection"):
            gallery.triangle_counts(b,views,False)
        for test in ("a 15 10 2 4","a 15 18 2 4","a 15 17 4 2",
                     "a 15 17 1 3","a 14 16 2 4","a 15 17 2 4\na 15 17 2 4","c 15 17 2 4"):
            b.write_text("b 6 6 1 1\n"+test+"\n")
            with self.assertRaises(ValueError):
                gallery.match_triangles(a,b,views)

    def test_loop_and_coverage_ignore_title(self):
        def save(tick,left,right):
            data=bytearray(512*272*2)
            data[:24]=bytes([tick])*24
            for x,value in ((120,left),(275,right)):
                for y in range(92,122):
                    pos=(512*y+x)*2
                    data[pos:pos+40]=bytes([value])*40
            (self.root/f"fan{tick:03}.raw").write_bytes(data)
        for tick in (0,3,13,240):
            save(tick,0,0)
        gallery.check_fans(self.root,True)
        with self.assertRaisesRegex(ValueError,"shaft 0"):
            gallery.check_fans(self.root,False)
        save(3,3,0)
        with self.assertRaisesRegex(ValueError,"shaft 1"):
            gallery.check_fans(self.root,False)
        save(3,3,3)
        save(13,13,13)
        gallery.check_fans(self.root,False)
        with self.assertRaisesRegex(ValueError,"motion"):
            gallery.check_fans(self.root,True)
        save(240,1,0)
        with self.assertRaisesRegex(ValueError,"discontinuity"):
            gallery.check_fans(self.root,False)

    def test_surface_id_protocol(self):
        root=self.make("a","gallery","1")
        path=root/"identity.txt"
        path.write_text(path.read_text().replace("gallery ","gallery-ids "))
        labels=root/"stick/surfaces.txt"
        labels.write_text("33 100\n")
        with self.assertRaisesRegex(ValueError,"incomplete world surface"):
            gallery.evidence(root)
        labels.write_text("".join(f"{i} {100+i}\n" for i in range(1,8)))
        with self.assertRaisesRegex(ValueError,"surface id"):
            gallery.evidence(root)
        raw=root/"stick/test.raw"
        raw.write_bytes(pack("<512H",*range(1,8),*([0]*473),*([99]*32))*272)
        self.assertIn("surfaces",gallery.evidence(root))
        raw.write_bytes(b"short")
        with self.assertRaisesRegex(ValueError,"truncated"):
            gallery.evidence(root)

    def test_join_material_to_ranges_and_label(self):
        data=bytearray(256)
        pack_into("<I",data,4,96)
        pack_into("<I",data,96,2)
        for k in range(2):
            pack_into("<8I",data,128+44*k,1,2,3,4,6,512,256,3)
        group=dict(indices=12,width=512,height=256,mips=4,base="model/a_BM")
        meta=dict(stages=[dict(room=0,groups=[group])])
        maps,labels=study.sources(data,meta,"123 2\n")
        self.assertEqual(labels,{123:"model/a_BM"})
        self.assertEqual(maps[labels[123]]["bytes"],262144)
        self.assertEqual(study.changed([5,7,9],[5,8,10],[42,123,123]),{123:2})
        with self.assertRaisesRegex(ValueError,"surface table"):
            study.sources(data,meta,"123 1\n")
        group["indices"]=6
        with self.assertRaisesRegex(ValueError,"manifest"):
            study.sources(data,meta,"123 2\n")
