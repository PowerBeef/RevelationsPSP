from io import BytesIO
from pathlib import Path
from struct import pack, unpack_from
import math
import unittest
import zlib
from card import Asset, members, check_image
from cook import etc_block, texture


class InputTests(unittest.TestCase):
    def test_reject_wrong_card(self):
        with self.assertRaises(ValueError):
            check_image(BytesIO(b"bad"))

    def test_bad_extent(self):
        with self.assertRaises(ValueError):
            Asset("archive", 120, 10).part("child", 5, 6)

    def test_zlib(self):
        data = b"test" * 50
        compressed = zlib.compress(data)
        header = pack("<4sHHI64s4I", b"ARC\0", 16, 1, 0, b"entry", 5,
                      len(compressed), len(data) | 0x40000000, 92)
        a = Asset("arc", 0, len(header)+len(compressed))
        self.assertEqual(next(members(a, BytesIO(header+compressed)))[2], data)

    def test_etc_modes(self):
        self.assertEqual(list(etc_block(0)), [(2,2,2)]*16)
        self.assertEqual(next(etc_block(1 << 16)), (0,0,0))
        self.assertEqual(next(etc_block(0xf8 << 56 | 1 << 33)), (255,2,2))
        with self.assertRaises(ValueError):
            list(etc_block(4 << 56 | 1 << 33))

    def test_cutout(self):
        header = pack("<4s4I", b"TEX\0", 165, 8 << 19 | 8 << 6 | 1, 12 << 8, 0)
        # PICA packs the A4 values column-first within each quadrant.
        block = pack("<QQ", 15 << 4, 0)
        _, _, data = texture(header + block*4, cutout=True)
        self.assertEqual(unpack_from("<H", data, 16)[0], 32768)
        self.assertEqual(unpack_from("<H", data, 2)[0], 0)

    def test_swizzle(self):
        # Four uniform quadrants in one ETC1A4 tile, alpha all zero.
        header = pack("<4s4I", b"TEX\0", 165, 8 << 19 | 8 << 6 | 1, 12 << 8, 0)
        blocks = b"".join(pack("<QQ", 0, v << 40) for v in (0xff0000,0xff00,0xff,0))
        w, h, data = texture(header + blocks)
        self.assertEqual((w,h,len(data)), (8,8,128))
        self.assertEqual([unpack_from("<H", data, i)[0] for i in (0,8,64,72)],
                         [31,2016,63488,0])


class SceneTests(unittest.TestCase):
    def test_deck(self):
        scene = Path("build/deck.bin").read_bytes()
        self.assertEqual(unpack_from("<4s3I", scene), (b"RPS2", 16, len(scene), 7639))
        maps = {}
        verts = faces = 0
        for i in range(16):
            vo, io, tex, nv, ni, w, h, _ = unpack_from("<8I", scene, 16+i*32)
            for off in (vo, io, tex):
                self.assertGreaterEqual(off, 528)
                self.assertEqual(off % 16, 0)
            verts += nv
            indices = unpack_from(f"<{ni}H", scene, io)
            self.assertLess(max(indices), nv)
            faces += sum(len(set(t)) == 3 for t in zip(indices, indices[1:], indices[2:]))
            for j in range(nv):
                floats = unpack_from("<2f4x3f", scene, vo+24*j)
                self.assertTrue(all(map(math.isfinite, floats)))
            self.assertIn(w, (64,128))
            self.assertIn(h, (64,128))
            maps[tex] = 2*w*h*21//16
            self.assertLessEqual(tex+maps[tex], len(scene))
        self.assertEqual((verts,faces,len(maps),sum(maps.values())), (10105,7639,13,494592))
        self.assertLess(len(scene), 1024*1024)
