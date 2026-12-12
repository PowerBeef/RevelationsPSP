"""Validate room lifetimes and aliasing independently of the card reader."""
import random
import unittest

import pages


class RoomPlan(unittest.TestCase):
    def test_use_peak_pair_first(self):
        segments=[dict(mask=m,bytes=n) for m,n in ((8,192),(4,192),(4,320),(8,192),(2,256))]
        self.assertEqual(pages.allocate(segments),896)
        self.assertEqual(segments[0]["slot"],segments[-1]["slot"])
        self.assertEqual(pages.layout(segments,[2,4,0,1,3])[0],960)

    def test_one_map_shared_across_non_adjacent_rooms(self):
        # A deck and galley page can alias the central passage if necessary.
        segments=[dict(mask=0b1000001,bytes=512),dict(mask=0b0001000,bytes=640)]
        self.assertEqual(pages.allocate(segments),640)
        self.assertEqual([s["mask"] for s in segments],[65,8])
        for items in ([],[dict(mask=0,bytes=64)],[dict(mask=1,bytes=0)],
                      [dict(mask=128,bytes=64)],[dict(mask=8,bytes=63)]):
            with self.assertRaises(ValueError):
                pages.allocate(items)

    def test_random_lifetimes_never_overlap_within_an_open_portal(self):
        rng=random.Random(21)
        for count in (1,4,12,45,96):
            for _ in range(30):
                records=[dict(mask=rng.randrange(1,128),bytes=rng.randrange(1,100)*64)
                         for i in range(count)]
                other=[r.copy() for r in records]
                size=pages.allocate(records)
                self.assertEqual(size,pages.allocate(other))
                self.assertEqual(records,other)
                greedy=sorted(range(count),key=lambda i:-other[i]["bytes"])
                self.assertLessEqual(size,pages.layout(records,greedy)[0])
                self.assertEqual(size,max(r["slot"]+r["bytes"] for r in records))
                self.assertFalse(any(r["slot"]%64 for r in records))
                for i in range(6):
                    active=sorted((r["slot"],r["bytes"]) for r in records if r["mask"]&(3<<i))
                    for (start,n),(end,_) in zip(active,active[1:]):
                        self.assertLessEqual(start+n,end)
