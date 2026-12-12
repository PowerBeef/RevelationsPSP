from io import BytesIO, StringIO
from unittest import TestCase
from timing import intervals, parse, strips


class Timing(TestCase):
    def test_clocks_and_missing_evidence(self):
        pts = [i/60 for i in range(420)]
        readings = [(100,100,30),(160,100,30),(190,50,15),(250,100,18),
                    (370,100,30),None]
        rows = list(intervals(pts,[0,1,2,3,5,6],readings))
        self.assertEqual(sum(row[5] for row in rows),len(pts))
        self.assertEqual(rows[0][4:6],(30,60))
        self.assertEqual(rows[0][-1],"review")
        self.assertEqual(rows[1][-1],"slow|game_cadence")
        self.assertEqual(rows[2][-1],"game_cadence")
        self.assertEqual(rows[3][-1],"stale|counter_gap")
        self.assertEqual(rows[-2][-1],"unknown")
        self.assertEqual(rows[-1][-1],"unknown")

    def test_gap_and_parse(self):
        self.assertIsNone(parse("Speed: 100% / 100%"))
        a = parse("Recording 66606 Speed: 100% / 100% App: 30 FPS Frame: 3.88 ms")
        self.assertEqual(a,(66606,100,30))
        rows = list(intervals([0,.02,.5,1],[0,1],[a,(66666,100,30)]))
        self.assertIn("capture_gap",rows[0][-1])
        with self.assertRaises(ValueError):
            list(intervals([0,1,.5],[0],[a]))

    def test_strips(self):
        dark = bytes(950*64)
        light = bytes([255])*len(dark)
        times, out = StringIO(), BytesIO()
        strips(BytesIO(dark*3+light),out,times)
        self.assertEqual(out.getvalue(),dark+light)
        self.assertEqual(times.getvalue(),"0.0\n0.75\n")
