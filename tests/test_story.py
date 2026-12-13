"""Synthetic subtitle schedules, movie packets and offline playback checks."""
from io import BytesIO
from pathlib import Path
from struct import pack, pack_into
import tempfile
import unittest
import zlib

import story
import story_run
import story_reference


def bank():
    # Deliberately permute message ordinals. Do not trust unrelated addresses.
    keys=b"line2\0line1\0"
    text=b"First\0Second\0"
    return (pack("<4s9I",b"GMD\0",0x10201,1,0,0,2,2,len(keys),len(text),3)+b"abc\0"+
            pack("<4I",1,746,0,792)+keys+text)


def schedule():
    data=bytearray(24+6*24)
    names=bytearray()
    def key(s):
        pos=len(names)
        names.extend(s.encode()+b"\0")
        return pos
    def row(n,kind,name,parent,when=(),values=()):
        t=len(data)
        data.extend(pack(f"<{len(when)}I",*when))
        v=len(data)
        data.extend(pack(f"<{len(values)}{'B' if kind==0x309 else 'I'}",*values))
        pack_into("<HH5I",data,24+n*24,kind,len(when),parent,key(name),0,t,v)
    row(0,1,"Root",0)
    row(1,0xe0c,"MessageResourcePath",0,[0],[key("msg\\test_jpn")])
    row(2,0x105,"Subtitles",0)
    row(3,0x606,"Language",2,[0],[2])
    row(4,0xe0c,"IndexName",2,[0,2<<24|17],[key("line1"),key("line2")])
    row(5,0x309,"Visible",2,[0,3,11,17,22,29,35],[0,1,0,1,0,1,0])
    pack_into("<4sHH4I",data,0,b"SDL\0",21,6,0,24,0,len(data))
    return data+names


def jpeg():
    return b"\xff\xd8\xff\xc0\0\x11\x08\0\xf0\x01\x90\x03\x01\x22"+b"test\xff\xd9"


class Story(unittest.TestCase):
    def test_bank_and_english_scheduler(self):
        self.assertEqual(story.messages(bank()),{"line1":"First","line2":"Second"})
        data=schedule()
        result=story.schedule(data,{"msg/test_eng.gmd":bank()}.__getitem__)
        self.assertEqual(result,[(3,11,"First"),(17,22,"Second")])
        for offset,value in [(4,20),(6,0),(20,2),(24+4*24+4,7),(24+5*24+20,1)]:
            bad=data[:]
            pack_into("<I",bad,offset,value)
            with self.assertRaises(ValueError):
                story.schedule(bad,lambda _:bank())
        for bad in (bank()[:-1],bank().replace(b"line1",b"line2"),bank().replace(b"GMD",b"BAD")):
            with self.assertRaises(ValueError):
                story.messages(bad)

    def test_caption_fit_and_voice_offset(self):
        metrics=[10]*95
        data=story.subtitles([(0,3,"Hi\r\nthere"),(3,8,"Zöe")],metrics,2,9)
        rows=list(story.CAPTION.iter_unpack(data))
        self.assertEqual([(a,b,c.rstrip(b"\0")) for a,b,c in rows],[(2,5,b"Hi\nthere"),(5,10,b"Zoe")])
        self.assertIn(b"\n",story.caption_text("abc "*14,metrics))
        for lines in ([(0,6,"a"),(5,7,"b")],[(1,8,"a")],[(1,1,"a")],[(1,2,"x"*43)],
                      [(1,2,"x\ny\nz\nw")],[(1,2,"")]):
            with self.assertRaises(ValueError):
                story.subtitles(lines,metrics,0,7)

    def test_jpeg_framing_and_source_count(self):
        pair=jpeg()*2
        self.assertEqual(list(story.images(BytesIO(pair))),[jpeg(),jpeg()])
        for bad in (pair[:-1],pair[1:],jpeg().replace(b"\xff\xc0",b"\xff\xc2"),b"x"*65537):
            with self.assertRaises(ValueError):
                list(story.images(BytesIO(bad)))
        for imgs in ([],[jpeg()]*2):
            with self.assertRaises(ValueError):
                story.mux(BytesIO(),"00_000_0",1,0,b"",b"test",iter(imgs))

    def test_video_lead_and_audio_tail(self):
        for length in (2,story.SAMPLES*4+19):
            pcm=b"abcd"*length
            out=BytesIO()
            info=story.mux(out,"00_000_0",2,1,b"",pcm,iter([jpeg(),jpeg()]))
            data=out.getvalue()
            header=story.HEADER.unpack(data[:64])
            self.assertEqual(header[-1],zlib.crc32(data[:60]))
            self.assertEqual(header[8],max(3,(length+1469)//1470))
            self.assertEqual(header[11],len(data))
            self.assertEqual(info["bytes"],len(data))
            cursor=64
            sound=bytearray()
            for i in range(info["ticks"]):
                index,size,valid,crc=story.PACKET.unpack_from(data,cursor)
                self.assertEqual(index,i)
                self.assertEqual(size,len(jpeg()) if 1<=i<=2 else 0)
                cursor+=16
                block=data[cursor:cursor+5880+size]
                self.assertEqual(zlib.crc32(block),crc)
                sound.extend(block[:valid*4])
                self.assertFalse(any(block[valid*4:5880]))
                cursor+=len(block)
            self.assertEqual(cursor,len(data))
            self.assertEqual(sound,pcm)
            with tempfile.TemporaryDirectory() as temp:
                path=Path(temp)/"trial"
                path.write_bytes(data)
                self.assertEqual(story_reference.film_pcm(path,info),pcm)
                with self.assertRaises(ValueError):
                    story_reference.film_pcm(path,dict(info,samples=length-1))

    def test_bad_copy_is_late_and_does_not_touch_source(self):
        with tempfile.TemporaryDirectory() as tmp:
            source=Path(tmp)/"a"
            target=Path(tmp)/"b"
            with source.open("wb") as f:
                info=story.mux(f,"00_000_0",14,0,b"",b"abcd"*800,iter([jpeg()]*14))
            before=source.read_bytes()
            story_run.bad_copy(source,target)
            self.assertEqual(source.read_bytes(),before)
            changed=[i for i,(x,y) in enumerate(zip(before,target.read_bytes(),strict=True)) if x!=y]
            self.assertEqual(changed,[64+12*(16+5880+len(jpeg()))+16])
            info.update(id="00_000_0",conversion="v",sha256=story.digest(source))
            self.assertTrue(story.reusable(info,source,info["id"],"v"))
            self.assertFalse(story.reusable(info,target,info["id"],"v"))
            self.assertFalse(story.reusable(info,source,info["id"],"other"))
            stats=dict(samples=140,crc=zlib.crc32(b"abcd"*140))
            self.assertEqual(story_run.packet_check(source,info,stats,{}),{})
            with self.assertRaises(ValueError):
                story_run.packet_check(target,info,stats,{})

    def test_reference_never_carries_phase_across_a_bad_counter(self):
        anchor=dict(pts=101.25,source_s=1.25)
        rows=[dict(start_s=t,end_s=t+1,speed_pct=100,game_fps=30,max_video_gap_ms=17,
                   flags="review") for t in (101,102,103)]
        clock=story_reference.local_clock
        self.assertEqual(clock(anchor,2.2,102.267,rows)["offset_s"],.067)
        self.assertIsNone(clock(anchor,3.1,103.167,rows))
        for k,v in (("speed_pct",97),("game_fps",25),("flags","stale")):
            self.assertIsNone(clock(anchor,2.2,102.267,[dict(rows[0],**{k:v}),*rows[1:]]))
        self.assertIsNone(clock(anchor,2.2,102.267,rows[1:]))

    def test_reference_rejects_missing_evidence_wrong_eye_and_excess_phase(self):
        matches=[dict(eye="odd",offset_s=.065)]*8
        info=dict(eye="odd",lead=2)
        self.assertEqual(story_reference.summary(matches,info)["median_offset_ms"],65)
        for proof,movie in ((matches[:3],info),(matches,dict(info,eye="even")),
                            (matches,dict(info,lead=4))):
            with self.assertRaises(ValueError):
                story_reference.summary(proof,movie)

    def test_phantom_completion_rejected(self):
        row=dict(case=1,result=0,error=0,pauses=0,free_before=5<<20,free_after=5<<20,
                 free_min=4<<20,ticks=10,room=6,stage=2,ammo=6,done=0,jpegs=8,
                 samples=14700,frames=10,drops=0)
        story_run.check_row(row,False)
        for key,value in (("free_min",100),("room",5),("free_after",4<<20),("result",2),
                          ("frames",9),("samples",14699),("pauses",1),("jpegs",0)):
            with self.assertRaises(ValueError):
                story_run.check_row(dict(row,**{key:value}),False)
