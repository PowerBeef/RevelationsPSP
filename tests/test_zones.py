"""Synthetic XFS records and zone math. No local card required."""
import unittest
from struct import pack, pack_into, unpack_from as read

import zones


class Zones(unittest.TestCase):
    def test_named_fields_and_nested_records(self):
        table=bytearray(104)
        table.extend(b"children\0color\0")
        pack_into("<4I",table,0,8,56,40,1)
        pack_into("<IHH",table,16,104,0xa002,4)
        pack_into("<IIIHH",table,56,41,1,113,20,16)
        classes=zones.fields(bytes(table),2)

        def obj(index,serial,body):
            return pack("<II",serial<<16|index*2+1,len(body)+4)+body
        child=obj(1,1,pack("<I4f",1,.5,.25,1,0))
        graph=obj(0,0,pack("<I",1)+child)
        root,tail=zones.objects(graph+b"tail",classes,2)
        self.assertEqual(root,dict(children=[dict(color=(.5,.25,1.,0.))]))
        self.assertEqual(tail,b"tail")
        for bad in (graph[:-1],graph[:12]+obj(1,2,child[8:]),obj(0,0,pack("<I",33)),
                    graph[:20]+pack("<I4f",1,1,float("nan"),0,0)):
            with self.assertRaises(ValueError):
                zones.objects(bad,classes,2)
        with self.assertRaisesRegex(ValueError,"instance count"):
            zones.objects(graph,classes,3)
        with self.assertRaisesRegex(ValueError,"name"):
            zones.fields(bytes(table)[:-1],2)
        table[20]=255
        with self.assertRaisesRegex(ValueError,"unsupported"):
            zones.fields(bytes(table),2)

    def test_zone_packed_units_and_region(self):
        lamp=dict(mStart=100.,mEnd=600.,mColor=(1.,.5,.25,0),mbApply=1,
                  mCone=60.,mSpread=15.)
        corrected=[dict(mEnable=True,mType=kind,mFactor=(.025,.025,.025,0))
                   for kind in (2,4,7,10)]
        f=dict(Use=1,DistanceType=1,ColorFogApply=1,Density=.5,Start=50.,End=800.,
               Color=(.2,.3,.4,0),mpScheduler=["null",""],ColorCorrectApply=1,
               Gamma=(1,1,1,0),BloomColor=(.6,.6,.6,0),Threthold=.3,
               mColorCorrectCorrector=corrected)
        a=dict(groups=[[f],[dict(f,Density=.25)]],box=((-1,-2,-3),(1,2,3)))
        lights=dict(mpScheduler=["rScheduler",r"game\stage\s100\epxx_00_light06"],Use=1,
                    mFlashPoint=lamp,mFlashSpot=lamp,
                    mInfiniteList=[dict(mGroup=4,mDir=(0,1,0,0),**lamp)],
                    mHemiSphereList=[dict(mGroup=64,mbApply=1)])
        b=dict(groups=[[lights,dict(Use=1,mDir=(1,0,0,0))]])
        with self.assertRaisesRegex(ValueError,"shadow"):
            zones.environment(a,b,6)
        b["groups"][0][1]["mDir"]=(0,1,0,0)
        raw=zones.pack_environment(zones.environment(a,b,6))
        self.assertEqual(len(raw),160)
        self.assertEqual(read("<3f",raw),(.5,8.,.5))
        self.assertEqual(read("<f",raw,40),(.25,))
        self.assertEqual(read("<6f",raw,64),(-1.,-2.,-3.,1.,2.,3.))
        self.assertEqual(read("<4f",raw,112),(1.,6.,1.,6.))
        self.assertEqual(read("<4I",raw,136),(0x4080ff,0x4080ff,1,1))
        with self.assertRaisesRegex(ValueError,"volumes"):
            zones.environment(a,b,5)
        lights["mpScheduler"][1]="different"
        with self.assertRaisesRegex(ValueError,"timeline"):
            zones.environment(a,b,6)
