"""Synthetic demo exports. No game data, SDK or emulator required."""
import json
from pathlib import Path
import shutil
from struct import pack,pack_into
import tempfile
import unittest
from unittest.mock import patch
from zipfile import ZipFile
import zlib

import demo
import demo_iso
import replay
import story


def metadata(category):
    fields=((b"DISC_ID",b"RVEP00001\0"),(b"TITLE",b"Revelations - Episode 1 Demo\0"),
            (b"CATEGORY",category+b"\0"),(b"BOOTABLE",pack("<I",1)),(b"MEMSIZE",pack("<I",0)))
    keys,values,entries=bytearray(),bytearray(),bytearray()
    for name,value in fields:
        fmt=0x404 if name in (b"BOOTABLE",b"MEMSIZE") else 0x204
        cap=(len(value)+3)&~3
        entries+=pack("<HHIII",len(keys),fmt,len(value),cap,len(values))
        keys+=name+b"\0"
        values+=value.ljust(cap,b"\0")
    keys+=bytes((-len(keys))%4)
    k=20+len(entries)
    return pack("<4s4I",b"\0PSF",0x101,k,k+len(keys),len(fields))+entries+keys+values


class Demo(unittest.TestCase):
    def setUp(self):
        temp=tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        work=Path(temp.name)
        for mod,key,path in ((demo,"ROOT","demos"),(demo,"PROGRAM","demo.pbp"),
                             (demo_iso,"ROOT","isos"),(demo_iso,"PROGRAM","disc"),
                             (story,"BUILD","movies"),(replay,"PACK","episode.bin")):
            p=patch.object(mod,key,work/path)
            p.start()
            self.addCleanup(p.stop)
        # One resident directory and one 64-byte page in the PSAR.
        data=bytearray(192)
        data[:4]=b"EP16"
        pack_into("<I",data,52,len(data))
        pack_into("<4I",data,64,128,64,1,96)
        pack_into("<6I",data,96,128,64,0,zlib.crc32(data[128:]),1,2)
        replay.PACK.write_bytes(data)
        self.header=bytearray(40)
        self.header[:4]=b"\0PBP"
        self.sfo=metadata(b"MG")
        self.slots=b"".join(b"ms0:/PSP/SAVEDATA/REVE02DEMO/"+s+b".BIN\0" for s in (b"A",b"B"))
        self.program=bytearray(52)
        self.program[:7]=b"\x7fELF\1\1\1"
        pack_into("<HH",self.program,16,0xffa0,8)
        self.program+=self.slots+b"INTRO.RVM\0GALLEY.RVM\0ENDING.RVM\0"
        executable=self.program+b"EBOOT.PBP\0"
        offset=40+len(self.sfo)
        pack_into("<8I",self.header,8,40,*([offset]*6),offset+len(executable)+128)
        demo.PROGRAM.write_bytes(self.header+self.sfo+executable+data)
        story.BUILD.mkdir()
        index={}
        for stem,clip,_,_ in story.ROUTE:
            f=story.BUILD/(stem+".RVM")
            f.write_bytes(stem.encode())
            index[stem]=dict(id=clip,bytes=f.stat().st_size,sha256=replay.digest(f))
        (story.BUILD/"story.json").write_text(json.dumps(index))
        (story.BUILD/"A.BIN").write_bytes(b"personal checkpoint")
        self.out=demo.folder("try1")

    def disc_fixture(self):
        program=self.program+b"disc0:/PSP_GAME/USRDIR/ROOMS.BIN\0"
        data=replay.PACK.read_bytes()
        demo_iso.PROGRAM.mkdir()
        (demo_iso.PROGRAM/"episode.prx").write_bytes(program+data[:128])
        (demo_iso.PROGRAM/"PARAM.SFO").write_bytes(metadata(b"UG"))
        replay.PACK.with_name("rooms.bin").write_bytes(data[128:])

    def test_eboot_rejects_disc_loader_and_missing_film_support(self):
        self.disc_fixture()
        disc=(demo_iso.PROGRAM/"episode.prx").read_bytes()
        header=self.header.copy()
        pack_into("<I",header,36,40+len(self.sfo)+len(disc))
        hybrid=header+self.sfo+disc+replay.PACK.with_name("rooms.bin").read_bytes()
        good=demo.PROGRAM.read_bytes()
        for bad in (hybrid,good.replace(b"ENDING.RVM",b"MISSED.RVM"),
                    good.replace(b"\x7fELF",b"????"),good.replace(self.sfo,metadata(b"UG"))):
            demo.PROGRAM.write_bytes(bad)
            with self.assertRaises(ValueError):
                demo.export("try1")
            self.assertFalse(self.out.exists())

    def test_metadata_checks_fields_instead_of_spare_bytes(self):
        good=demo.PROGRAM.read_bytes()
        # Preserve the old ID and category in the string table, but give
        # the fields the wrong names or point them outside the table.
        invalid=bytearray(self.sfo)
        pack_into("<I",invalid,32,len(invalid)+10)
        for bad in (self.sfo.replace(b"DISC_ID",b"UNKNOWN"),invalid,
                    self.sfo.replace(b"CATEGORY",b"WRONGKEY"),self.sfo[:-4]+pack("<I",1)):
            demo.PROGRAM.write_bytes(good.replace(self.sfo,bad))
            with self.assertRaises(ValueError):
                demo.check_demo(demo.PROGRAM)

    @unittest.skipUnless(shutil.which("bsdtar"),"ISO integration needs libarchive bsdtar")
    def test_disc_installation_and_offline_recheck(self):
        self.disc_fixture()
        demo_iso.export("try1")
        out=demo_iso.folder("try1")
        image=out/demo_iso.NAME
        hashes=demo_iso.inspect(image)
        self.assertEqual(set(hashes),{"UMD_DATA.BIN","PSP_GAME/PARAM.SFO","PSP_GAME/SYSDIR/EBOOT.BIN",
                                      "PSP_GAME/USRDIR/ROOMS.BIN","PSP_GAME/USRDIR/INTRO.RVM",
                                      "PSP_GAME/USRDIR/GALLEY.RVM","PSP_GAME/USRDIR/ENDING.RVM"})
        for p in demo.FULL[1:]:
            self.assertEqual(hashes[demo_iso.USER+p.name],replay.digest(story.BUILD/p.name))
        self.assertEqual(hashes[demo_iso.BOOT],replay.digest(demo_iso.PROGRAM/"episode.prx"))
        self.assertEqual(hashes[demo_iso.ROOMS],replay.digest(replay.PACK.with_name("rooms.bin")))
        with self.assertRaises(FileExistsError):
            demo_iso.export("try1")
        with self.assertRaises(ValueError):
            demo_iso.export("../bad")
        replay.PACK.unlink()
        (story.BUILD/"story.json").unlink()
        demo_iso.recheck("try1")
        with image.open("ab") as f:
            f.write(b"changed")
        with self.assertRaisesRegex(ValueError,"changed"):
            demo_iso.recheck("try1")
        with self.assertRaisesRegex(ValueError,"truncated"):
            demo_iso.inspect(image)

    def test_disc_rejects_mixed_builds(self):
        self.disc_fixture()
        prx=demo_iso.PROGRAM/"episode.prx"
        original=prx.read_bytes()
        for src,bad in ((prx,original.replace(b"disc0:",b"ms0:")),
                        (prx,original.replace(b"REVE02DEMO",b"REVE02TEST")),
                        (prx,original.replace(b"EP16",b"EP15")),
                        (prx,original.replace(b"ENDING.RVM",b"OTHER.RVM")),
                        (demo_iso.PROGRAM/"PARAM.SFO",self.sfo),
                        (replay.PACK.with_name("rooms.bin"),b"!"*64),
                        (story.BUILD/"GALLEY.RVM",b"SWITCH")):
            good=src.read_bytes()
            src.write_bytes(bad)
            with self.assertRaises(ValueError):
                demo_iso.export("try1")
            self.assertFalse(demo_iso.folder("try1").exists())
            src.write_bytes(good)

    def test_zip_payloads_and_offline_verification(self):
        demo.export("try1")
        for name,files in demo.ARCHIVES.items():
            with ZipFile(self.out/name) as z:
                self.assertEqual(z.namelist(),[p.as_posix() for p in files])
                self.assertEqual(z.read("PSP/GAME/REVDEMO/EBOOT.PBP"),demo.PROGRAM.read_bytes())
        with self.assertRaisesRegex(FileExistsError,"preserving"):
            demo.export("try1")
        with self.assertRaises(ValueError):
            demo.export("../another")
        demo.PROGRAM.unlink()
        replay.PACK.unlink()
        demo.recheck("try1")
        (self.out/demo.FULL[1]).write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError,"mismatched"):
            demo.recheck("try1")

    def test_refuse_old_program_or_wrong_save_namespace(self):
        good=demo.PROGRAM.read_bytes()
        for bad in (good[:30],good[:-1],good.replace(b"RVEP00001",b"UCJS10041"),
                    good.replace(b"REVE02DEMO",b"REVE02TEST"),good.replace(b"REVE02DEMO",b"REVE02")):
            demo.PROGRAM.write_bytes(bad)
            with self.assertRaises(ValueError):
                demo.export("try1")
            self.assertFalse(self.out.exists())

    def test_extra_payload_and_unverified_movie(self):
        demo.export("try1")
        with ZipFile(self.out/next(iter(demo.ARCHIVES)),"a") as z:
            z.writestr("PSP/SAVEDATA/REVE02/A.BIN",b"wrong")
        with self.assertRaisesRegex(ValueError,"unexpected contents"):
            demo.recheck("try1")
        (story.BUILD/"INTRO.RVM").write_bytes(b"wrong")
        with self.assertRaisesRegex(ValueError,"incomplete copy"):
            demo.export("try2")
        self.assertFalse((demo.folder("try2")/"SHA256SUMS").exists())
