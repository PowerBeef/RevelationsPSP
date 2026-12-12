from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
import parity


class Comparison(unittest.TestCase):
    @unittest.skipUnless(shutil.which("ffmpeg") and shutil.which("ffprobe"),"requires FFmpeg")
    def test_identical_reference_across_builds(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            prior=root/"old"
            old,psp,ref,out=prior/"memstick",root/"psp",root/"ref",root/"out"
            for folder in (old,psp,ref):
                folder.mkdir(parents=True)
                (folder/"events.csv").write_text("event,room\nstruggle,6\n")
            (old/"struggle.raw").write_bytes(bytes(512*272*2))
            (psp/"struggle.raw").write_bytes(b"\xff\xff"*(512*272))
            reference=bytes([225])*(400*240*3)
            parity.png(ref/"struggle.png",reference)
            parity.generate(old,ref,prior/"parity",margin=0)
            report=parity.generate(psp,ref,out,baseline=prior)
            self.assertEqual(report["baseline_views"],1)
            event=next(e for e in report["events"] if e["event"]=="struggle")
            self.assertEqual(event["baseline"]["visual"]["mae"],225)
            self.assertLess(event["baseline"]["mae_change"],0)
            sheet=subprocess.check_output(["ffmpeg","-v","error","-i",out/"struggle-progress.png",
                                           "-pix_fmt","rgb24","-f","rawvideo","-"])
            self.assertEqual(len(sheet),1200*240*3)
            self.assertEqual(sheet[:3600],bytes(1200)+parity.frame(psp/"struggle.raw")[:1200]+reference[:1200])
            with self.assertRaisesRegex(ValueError,"separate"):
                parity.generate(psp,ref,prior/"parity",baseline=prior)
            (old/"struggle.raw").write_bytes(b"stale")
            with self.assertRaisesRegex(ValueError,"does not match"):
                parity.generate(psp,ref,out,baseline=prior)
            parity.png(ref/"struggle.png",bytes(len(reference)))
            self.assertEqual(parity.generate(psp,ref,out,baseline=prior)["baseline_views"],0)
            self.assertNotIn("struggle-progress.png",(out/"index.html").read_text())

    def test_mask_and_error(self):
        a=bytes(400*240*3)
        b=bytes([100])*1200+a[1200:]
        exact,heat=parity.compare(a,b,32)
        self.assertEqual(exact,dict(mae=0,psnr_db="exact"))
        self.assertFalse(any(heat))
        changed,heat=parity.compare(a,b,0)
        self.assertGreater(changed["mae"],0)
        self.assertTrue(any(heat))
        self.assertEqual(parity.graphics(a)["dark_pct"],100)

    def test_reference_clock_separate_from_game(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            psp,ref,out=root/"psp",root/"ref",root/"out"
            psp.mkdir()
            ref.mkdir()
            (psp/"events.csv").write_text("event,seconds,ammo\nescape,94.6,9\n")
            (ref/"events.csv").write_text("event,video_seconds,ammo,notes\nescape,1162.50,3,<example>\n")
            (ref/"timing.csv").write_text("start_s,end_s,speed_pct,game_fps,video_frames,flags\n1162,1163,100,30,57,review\n")
            video=ref/"movie name.mp4"
            video.touch()
            result=parity.generate(psp,ref,out,video=video)
            item=next(x for x in result["events"] if x["event"]=="escape")
            self.assertEqual(item["gameplay_delta"],dict(ammo=6))
            self.assertEqual(item["reference"]["offset"],1162.5)
            html=(out/"index.html").read_text()
            self.assertIn("&lt;example&gt;",html)
            self.assertIn("movie%20name.mp4#t=1162.50",html)
            self.assertNotIn("TIMING_ROWS",html)

    def test_partial_run(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            psp,ref,out=root/"psp",root/"ref",root/"out"
            psp.mkdir()
            ref.mkdir()
            (psp/"events.csv").write_text("event,seconds,hp\nintro,2,75\n")
            (ref/"events.csv").write_text("event,seconds,hp\nintro,1.4,100\n")
            result=parity.generate(psp,ref,out)
            self.assertEqual(result["views"],0)
            self.assertEqual(result["events"][0]["gameplay_delta"],dict(seconds=.6,hp=-25))
            self.assertIsNone(result["events"][0]["visual"])
            self.assertFalse(result["events"][1]["gameplay_delta"])
            (ref/"events.csv").write_text("event,seconds\nintro,0\nintro,1\n")
            with self.assertRaises(ValueError):
                parity.read_events(ref)
