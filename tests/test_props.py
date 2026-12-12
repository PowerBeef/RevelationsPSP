"""Synthetic portal placement and v230 structure checks. No source game data."""
from math import pi
from struct import pack, pack_into
import unittest

import props
import motion
import cook


def tex(width,value):
    return pack("<4s4I",b"TEX\0",165,width<<19|width<<6|1,11<<8,0)+pack("<Q",value<<40)*(width*width//16)


class Materials(unittest.TestCase):
    def test_prop_roots_use_model_order_and_independent_translations(self):
        # Two visible roots with animation IDs in the opposite order.
        bones=[(1,255,(100,0,0),(100,0,0)),(0,255,(0,90,0),(0,90,0))]
        tags={(1,1):([(0,(100,0,0)),(1,(120,0,0))],2),
              (0,1):([(0,(0,90,0)),(1,(0,10,0))],2)}
        matrices,_=motion.frame(bones,tags,1.,False,keep_root=True)
        self.assertEqual(matrices,pack("<24f",1,0,0,.2,0,1,0,0,0,0,1,0,
                                              1,0,0,0,0,1,0,-.8,0,0,1,0))
        with self.assertRaisesRegex(ValueError,"bank"):
            motion.channels(b"LMT\0C\0\x02\0","test",1)

    def test_exact_mip_and_mask(self):
        raw=tex(16,0x777777)
        self.assertEqual(props.painted_surface(raw,None,0,"om1006"),cook.texture(raw,0,256))
        self.assertNotEqual(props.painted_surface(raw,tex(8,0xaaaaaa),0,"om1600"),
                            props.painted_surface(raw,tex(8,0x111111),0,"om1600"))
        for mask in (tex(16,0x777777),tex(8,0xff7722)):
            with self.assertRaisesRegex(ValueError,"mask"):
                props.painted_surface(raw,mask,0,"om1000")


def fake_scene():
    ship=b"uShipDoor01\0"
    chain=b"uOMChainLock\0"
    return dict(set_00_event=ship+b"\1\0\0\0om1000\0"+chain+b"\1\0\0\0om1600\0",
                om01=chain+pack("<I6f",0x80061600,488,30,16849,0,0,0),
                om02=b"".join(ship+pack("<I6f",0x80061000,(x+.65)*100,30,z*100,0,pi,0)
                              for x,z in props.GATES))


def fake_mod():
    mod=bytearray(602)
    pack_into("<4s4H3I",mod,0,b"MOD\0",230,1,1,1,3,3,1)
    pack_into("<4I",mod,48,256,400,512,596)
    pack_into("<3f",mod,96,1,1,1)
    pack_into("<f",mod,216,1)
    pack_into("<H",mod,402,3)
    mod[410]=28
    pack_into("<5I",mod,412,0,0,0xd6784014,0,3)
    for j in range(3):
        pack_into("<3f4b2f4B",mod,512+28*j,int(j==1),int(j==2),0,0,0,127,0,0,.75,0,0,255,0)
    pack_into("<3H",mod,596,0,1,2)
    return mod


class Portals(unittest.TestCase):
    def test_verified_pair_and_alignment(self):
        s=fake_scene()
        self.assertEqual(len(props.instances(s)),7)
        with self.assertRaisesRegex(ValueError,"duplicate"):
            props.instances(dict(s,om02=s["om02"]*2))
        with self.assertRaisesRegex(ValueError,"verified"):
            props.instances(dict(s,set_00_event=b""))
        with self.assertRaisesRegex(ValueError,"align"):
            props.instances(dict(s,om01=s["om01"].replace(pack("<f",488),pack("<f",0))))

    def test_keep_joint_zero_and_flip_v(self):
        key,vertices,indices=next(props.groups(fake_mod()))
        self.assertEqual(indices,[0,1,2])
        self.assertEqual(vertices[0][1],.25)
        self.assertEqual(vertices[0][4],0)
        self.assertEqual(vertices[1][3],(.01,0,0))

    def test_fail_closed_on_layout_weight_index_or_nan(self):
        for p,pattern,value in [(410,"B",32),(536,"B",1),(538,"B",11),(600,"H",7),
                                (512,"f",float("nan")),(564,"B",6)]:
            mod=fake_mod()
            pack_into("<"+pattern,mod,p,value)
            with self.assertRaises(ValueError):
                list(props.groups(mod))
