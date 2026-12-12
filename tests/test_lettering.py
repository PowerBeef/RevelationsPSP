"""Source-free checks for the English interface conversion."""
from struct import pack,pack_into,unpack_from as read
import unittest

import lettering as font


def directory():
    encoded=font.FONT.replace("/","\\").encode()
    gfd=bytearray(56)
    gfd[:8]=b"GFD\0\5\10\1\0"
    pack_into("<II",gfd,24,1,95)
    pack_into("<I",gfd,52,len(encoded))
    gfd+=encoded+b"\0"
    for i in range(95):
        row=bytearray(16)
        pack_into("<I",row,0,32+i)
        row[5:8]=((i%32)*8+((i//32)*24<<12)).to_bytes(3,"little")
        row[8]=i%2
        row[9:12]=(8+(24<<12)).to_bytes(3,"little")
        row[12]=7
        gfd+=row
    return gfd


def images():
    alpha=bytearray(pack("<4s4I",b"TEX\0",165,256<<19|256<<6|1,14<<8,0))+bytearray(32768)
    alpha[20]=0xe3
    alpha[20+32*32]=0x85  # first texels on row 8
    digits=bytearray(pack("<4s4I",b"TEX\0",165,256<<19|512<<6|1,3<<8,0))+bytearray(524288)
    for i in range(10):
        k=20+4*font.morton(i*12,0,512)
        digits[k:k+8]=bytes([0xab,220,210,203,0xff,255,255,90])
    return {font.ALPHA:alpha,font.HUD:digits,font.GLYPHS:directory(),
            font.GOAL:font.FONT.replace("/","\\").encode()+b"\0",
            font.COCKPIT:font.HUD[:-4].replace("/","\\").encode()+b"\0"}


class Lettering(unittest.TestCase):
    def test_t4_indices_metrics_and_swizzle(self):
        sheet=font.sheet(images())
        self.assertEqual(len(sheet),16832)
        self.assertEqual(sheet[:8],bytes([0,0,8,7,8,0,8,135]))
        self.assertEqual(read("<I",sheet,384)[0],0x00ffffff)
        self.assertEqual(read("<I",sheet,384+15*4)[0],0xffffffff)
        self.assertEqual(sheet[448],0xe3)
        self.assertEqual(sheet[448+8*128],0x85)
        self.assertEqual(sheet[448+96*128],10)
        self.assertEqual(sheet[448+96*128+3*128+6],10)
        self.assertEqual(font.morton(7,7,256),63)
        self.assertEqual(font.morton(0,8,256),2048)
        self.assertEqual(font.morton(8,0,256),64)

    def test_directory_and_extents(self):
        for slot,value in ((4,1),(5,255),(8,2),(9,17),(12,0),(16,32)):
            gfd=directory()
            gfd[-95*16+slot]=value
            with self.subTest(slot=slot),self.assertRaises(ValueError):
                font.glyphs(gfd)
        for gfd in (b"",directory()[:-1],directory()+bytes(16)):
            with self.assertRaises(ValueError):
                font.glyphs(gfd)

    def test_masks_bindings_and_digits(self):
        for key in (font.ALPHA,font.HUD,font.COCKPIT,font.GOAL):
            inputs=images()
            inputs[key]=inputs[key][:-1]
            with self.assertRaises(ValueError):
                font.sheet(inputs)
        inputs=images()
        inputs[font.HUD][20]=0
        with self.assertRaisesRegex(ValueError,"missing cockpit"):
            font.sheet(inputs)
        with self.assertRaisesRegex(ValueError,"4-bit"):
            font.swizzle(bytes([16])+bytes(font.W*font.H-1))
        with self.assertRaisesRegex(ValueError,"dimensions"):
            font.swizzle(b"")
