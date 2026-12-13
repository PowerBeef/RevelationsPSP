"""Synthetic fixtures for the galley event and audio data. No game text or samples."""
from math import pi
from struct import pack, pack_into
import unittest

import episode
import madp
import props


def mono():
    clip=bytearray(100)
    pack_into("<4sIHHII",clip,0,b"MADP",4,1,256,14,16000)
    pack_into("<II",clip,28,92,8)
    # Predictor zero repeats the previous sample. Predictor two is silent.
    pack_into("<h",clip,44,2048)
    clip[93]=0x12
    return clip


def scene():
    tag=b"uOMDrainCover\0"
    return dict(om01=tag+pack("<I6f",0x80061405,-195,-600,13777.045,0,pi,0),
                set_00_event=tag+pack("<I",1)+b"om1405\0")


def message_bank(text):
    return pack("<4s9I",b"GMD\0",0x10201,1,0,0,2,2,0,len(text),6)+b"ep01_1\0"+text


class Inspection(unittest.TestCase):
    def test_madp_coefficients_start_after_fixed_header(self):
        self.assertEqual(episode.mono_pcm(mono()),(16000,[1]+[3]*13))
        for i,value in [(28,0),(8,2),(32,9),(92,128),(12,15)]:
            clip=mono()
            clip[i]=value
            with self.assertRaises(ValueError):
                episode.mono_pcm(clip)
        with self.assertRaises(ValueError):
            episode.mono_pcm(b"MADP")

    def test_stereo_blocks_keep_separate_predictor_histories(self):
        clip=bytearray(140+1024)
        pack_into("<4sIHHII",clip,0,b"MADP",4,2,256,450,32728)
        pack_into("<II",clip,28,140,1024)
        pack_into("<h",clip,44,2048)
        pack_into("<h",clip,92,2048)
        clip[141],clip[397]=0x20,0xe0
        clip[653],clip[909]=0x1f,0x11
        rate,pcm=madp.decode(clip,2)
        self.assertEqual(rate,32728)
        self.assertEqual(pcm.tolist(),[2,-2]*448+[3,-1,2,0])
        for i,value in [(8,1),(28,92),(32,1),(396,128),(652,240)]:
            wrong=bytearray(clip)
            wrong[i]=value
            with self.assertRaises(ValueError):
                madp.decode(wrong,2)
        with self.assertRaises(ValueError):
            madp.decode(clip[:-1],2)

    def test_cover_requires_a_single_verified_placement(self):
        data=scene()
        item=props.drain_instance(data)
        self.assertEqual(item["name"],"om1405")
        for x,y in zip(item["placement"],(-1.95,-6,137.77045,pi)):
            self.assertAlmostEqual(x,y,places=4)
        for key in data:
            for value in (b"",data[key]*2,data[key][:-2]):
                with self.assertRaises(ValueError):
                    props.drain_instance(dict(data,**{key:value}))
        for offset,value in [(0,0),(4,float("nan")),(8,-100.),(20,0.)]:
            bad=bytearray(data["om01"])
            pack_into("<f",bad,len(bad)-28+offset,value)
            with self.assertRaises(ValueError):
                props.drain_instance(dict(data,om01=bad))

    def test_bind_dialogue_by_voice_tag_and_speaker(self):
        left=b"<TKST><FROM JILL><TO PARKER><VOIC 111131 VE>Hello\0"
        right=b"<TKED><FROM PARKER><TO JILL><VOIC 111360 VE>World\0"
        self.assertEqual(props.drain_lines(message_bank(right+left)),
                         pack("<48s48s",b"Hello",b"World"))
        for text in (right+right,left+right[:-1],left.replace(b"JILL",b"OTHER")+right,
                     left.replace(b"Hello",b"V"*48)+right,left+right.replace(b"World",b"")):
            with self.assertRaises(ValueError):
                props.drain_lines(message_bank(text))
