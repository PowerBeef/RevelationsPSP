"""Small host fixtures for the graphics study. No captures or game data needed."""
import contextlib
import io
import json
import os
from pathlib import Path
import shlex
from struct import pack, pack_into
import subprocess
import tempfile
import unittest
from unittest.mock import patch

import graphics_audit as audit
import graphics_review


class Census(unittest.TestCase):
    def test_palette_is_shared_across_mips(self):
        full = (16,16,pack("<256H",*range(256)))
        repeated = (8,8,bytes(128))
        extra = (8,8,pack("<64H",*([256]*64)))
        trial = audit.clut_trial([full,repeated])
        self.assertTrue(trial["exact"])
        self.assertEqual(trial["index_and_palette_bytes"],512+256+128)
        self.assertEqual(trial["delta_bytes"],-256)
        self.assertFalse(audit.clut_trial([full,extra])["exact"])

    def test_clamped_lightmap_sample_uses_texel_centres(self):
        values = [5,10,50,75]
        self.assertEqual(audit.sample(values,2,2,0,.25),5)
        self.assertEqual(audit.sample(values,2,2,.75,.25),10)
        self.assertEqual(audit.sample(values,2,2,.5,.5),35)
        self.assertEqual(audit.sample(values,2,2,.75,1),75)

    def test_palette_trial_preserves_strips_and_caps_each_draw(self):
        trial = audit.palette_trial([{i} for i in range(9)],[0,1,2,2,3,4,5,6,7,8])
        self.assertEqual(trial["triangles"],6)
        self.assertEqual(trial["referenced"],9)
        self.assertEqual(trial["joints"],9)
        self.assertEqual(trial["palettes"],[8,3])
        self.assertEqual(trial["duplicate_vertices"],2)
        with self.assertRaisesRegex(ValueError,"exceeds"):
            audit.palette_trial([{0,1,2},{3,4,5},{6,7,8}],[0,1,2])

    def test_nearest_rank_and_first_occurrence(self):
        rows = [dict(frame=i,room=0,draws=min(i,19)) for i in range(1,21)]
        result = audit.summarize(rows)
        self.assertEqual(result,dict(frames=20,draws=dict(p50=10,p95=19,peak=19,first_peak_frame=19)))
        with self.assertRaises(ValueError):
            audit.summarize([])

    def test_ledger_requires_known_size_and_format(self):
        for magic, length in ((b"EP03",64),(b"EP04",65)):
            with self.assertRaisesRegex(ValueError,"complete"):
                audit.pack_ledger(pack("<4s14I4x",magic,*([0]*12),length,0))

    def test_alpha_counts_ignore_colour_bytes(self):
        data = bytearray(20)
        pack_into("<I",data,8,1+(8<<6)+(8<<19))
        data[13] = 12
        data += (bytes([0x5f])*8+bytes(8))*4
        info = audit.base_info(data)
        counts = info["alpha_histogram"]
        self.assertEqual((sum(counts),counts[0],counts[5],counts[15]),(64,0,32,32))
        with self.assertRaisesRegex(ValueError,"truncated"):
            audit.base_info(data[:-12])


class Guard(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        folder = tempfile.TemporaryDirectory()
        cls.addClassCleanup(folder.cleanup)
        cls.exe = Path(folder.name)/"guard"
        compiler = shlex.split(os.environ.get("CC","cc"))
        source = Path(audit.__file__).with_name("graphics_guard.c")
        subprocess.run([*compiler,"-std=c11",source,"-lm","-o",cls.exe],check=True)

    def project(self, *triangles):
        cam = pack("=15f",0,0,0, 0,0,1, 1,0,0, 0,1,0, 1,.1,50)
        data = pack("=II",1,len(triangles))+cam+b"".join(pack("=9f",*t) for t in triangles)
        line = subprocess.check_output([self.exe],input=data)
        return tuple(map(float,line.split()))

    def test_visible_crossing_and_trivial_rejection(self):
        # First triangle reaches well outside the guard and covers the left
        # and right screen edges. The remaining triangles cannot lose pixels.
        hits, count, area, peak, candidates = self.project(
            (-20,-.5,1, 20,-.5,1, 0,.5,1),
            (-20,0,-1, 20,0,-1, 0,1,-1),
            (20,0,1, 21,1,1, 22,0,1),
            (-1,0,1, 1,0,1, 0,.5,1))
        self.assertEqual((hits,count,peak,candidates),(1,1,0,1))
        self.assertAlmostEqual(area,480*136-240**2/20)

    def test_clip_before_range_and_area(self):
        # The point with z=0.01 projects too far but is removed by near clip.
        self.assertEqual(self.project((1,0,.01, -.2,.5,1, -.2,-.5,1)),(0,0,0,0,0))
        self.assertEqual(self.project((20,0,1, 0,0,1, -1,0,1)),(0,0,0,0,1))
        self.assertEqual(self.project((0,0,1, .4,0,1, 2,0,.01))[0],0)


class Review(unittest.TestCase):
    def test_report_without_recordings(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder)/"review"
            out.mkdir()
            evidence = dict(source=dict(previews={}),note="unavailable </script>")
            with contextlib.redirect_stdout(io.StringIO()):
                graphics_review.generate(out,out.parent/"stick",evidence)
            page = (out/"index.html").read_text()
            data = json.loads(page.split('id="evidence">')[1].split("</script>")[0])
            self.assertEqual(data,dict(audit=evidence,events=[],stale=[],parity=False))
            self.assertNotIn("<img ",page)
            for stub in ("__SOURCE_VIEW__","__PORT_VIEW__","__CHAIN_TEXTURE__","__DOOR_TEXTURE__"):
                self.assertNotIn(stub,page)

    def test_crosscheck_drops_stale_frames(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            ref,psp,parity,out = [root/name for name in ("azahar","memstick","parity","review")]
            for directory in (ref,psp,parity,out):
                directory.mkdir()
            self.assertEqual(graphics_review.paired_views(out,psp),([],[]))
            raw = bytes(512*272*2)
            (psp/"lock.raw").write_bytes(raw)
            (ref/"lock.png").write_bytes(b"control")
            for name in ("lock-PSP.png","lock-Azahar.png"):
                (parity/name).write_bytes(b"fixture")
            event = dict(event="lock",visual={"mae":0},Azahar=dict(sha256=audit.digest(b"control")),
                         PSP=dict(sha256=audit.digest(raw),gameplay={"hp":100}))
            (parity/"report.json").write_text(json.dumps({"events":[event]}))
            (parity/"index.html").write_text("previous capture")
            self.assertEqual(graphics_review.paired_views(out,None),([],[]))
            with contextlib.redirect_stdout(io.StringIO()):
                graphics_review.generate(out,None,dict(source=dict(previews={})))
            html=(out/"index.html").read_text()
            self.assertNotIn("<img ",html)
            self.assertFalse(json.loads(html.split('id="evidence">')[1].split("</script>")[0])["parity"])
            with patch("graphics_review.shutil.which",return_value=None):
                events, stale = graphics_review.paired_views(out,psp)
                self.assertEqual((events[0]["event"],events[0]["native"],stale),("lock",None,[]))
                with contextlib.redirect_stdout(io.StringIO()):
                    graphics_review.generate(out,psp,dict(source=dict(previews={})))
                html = (out/"index.html").read_text()
                self.assertIn('src="../parity/lock-PSP.png"',html)
                self.assertIn('src="../parity/lock-Azahar.png"',html)
                (ref/"lock.png").write_bytes(b"other take")
                self.assertEqual(graphics_review.paired_views(out,psp),([],["lock"]))
                (ref/"lock.png").write_bytes(b"control")
                (psp/"lock.raw").write_bytes(bytes([1])+raw[1:])
                self.assertEqual(graphics_review.paired_views(out,psp),([],["lock"]))
