"""Exercise console packaging and trace provenance without an SDK or media."""
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import card
import device
import profile_report
import replay
import stamp
from test_profile import sample_trace


class Kit(unittest.TestCase):
    def setUp(self):
        tmp=tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        for key in ("ROOT","RESULTS"):
            p=patch.object(device,key,Path(tmp.name)/key)
            p.start()
            self.addCleanup(p.stop)
        self.root=device.base("trial")
        self.docs=dict(private=True,version=3,card=card.SHA256,builds={},
                       pack=dict(version="EP04",bytes=4096))
        for index,(build,(name,mode)) in enumerate(device.APPS.items()):
            pbp=device.application(self.root,build)
            pbp.parent.mkdir(parents=True)
            tag=bytes(range(16)) if mode=="interactive" else bytes([index])*16
            data=name.encode()+(b"RVT4TAG:"+tag if mode!="play" else b"")
            pbp.write_bytes(data)
            self.docs["builds"][build]=dict(directory=name,mode=mode,
                        build_tag=tag.hex() if mode!="play" else None,
                        sha256=replay.digest(pbp),bytes=len(data))
        (self.root/"identity.json").write_text(json.dumps(self.docs))

    def test_stamps_track_variant_source_and_pack(self):
        tag=stamp.stamp("vector","source","pack")
        self.assertEqual(len(tag),32)
        for other in [("scalar","source","pack"),("vector","change","pack"),("vector","source","other")]:
            self.assertNotEqual(stamp.stamp(*other),tag)
        self.assertIn("0x03020100u",stamp.header(bytes(range(16)).hex()))

    def test_preserve_verify_and_reject_incomplete_copies(self):
        self.assertEqual(device.verify("trial"),self.docs)
        with self.assertRaises(FileExistsError):
            device.kit("trial")
        pbp=device.application(self.root,"profile")
        pbp.write_bytes(pbp.read_bytes()[:-1])
        with self.assertRaisesRegex(ValueError,"changed"):
            device.verify("trial")

    def test_story_kit_identifies_each_local_movie(self):
        self.docs.update(version=4,movies={})
        for stem,clip,_,_ in device.story.ROUTE:
            movie=device.application(self.root,"Episode1").with_name(stem+".RVM")
            movie.write_bytes(stem.encode())
            self.docs["movies"][stem]=dict(id=clip,sha256=replay.digest(movie),bytes=len(stem))
        (self.root/"identity.json").write_text(json.dumps(self.docs))
        self.assertEqual(device.verify("trial"),self.docs)
        movie.write_bytes(b"x"*len(stem))
        with self.assertRaisesRegex(ValueError,"changed or missing"):
            device.verify("trial")
        del self.docs["movies"]["ENDING"]
        (self.root/"identity.json").write_text(json.dumps(self.docs))
        with self.assertRaisesRegex(ValueError,"incomplete movie"):
            device.verify("trial")

    def test_older_kits_remain_verifiable(self):
        self.docs["version"]=2
        self.docs["builds"].pop("profile-matte")
        (self.root/"identity.json").write_text(json.dumps(self.docs))
        device.application(self.root,"profile-matte").unlink()
        self.assertEqual(device.verify("trial"),self.docs)
        self.docs["version"]=1
        self.docs["builds"].pop("profile-soak")
        (self.root/"identity.json").write_text(json.dumps(self.docs))
        with self.assertRaisesRegex(ValueError,"extra"):
            device.verify("trial")
        device.application(self.root,"profile-soak").unlink()
        self.assertEqual(device.verify("trial"),self.docs)

    def test_no_extra_payload_or_external_run_name(self):
        with self.assertRaises(ValueError):
            device.base("../bad")
        (self.root/"PSP/unexpected").write_bytes(b"x")
        with self.assertRaisesRegex(ValueError,"extra"):
            device.verify("trial")

    def test_ingest_preserves_raw_record_and_matches_identity(self):
        path=self.root/"run.bin"
        path.write_bytes(sample_trace(version=4))
        args=("trial","record",path,"PPSSPP","sim","temporary","AC","warm")
        out=device.ingest(*args)
        self.assertEqual((out/"trace.bin").read_bytes(),path.read_bytes())
        self.assertEqual(json.loads((out/"conditions.json").read_text())["build"],"profile-live")
        with self.assertRaises(FileExistsError):
            device.ingest(*args)
        meta,_=profile_report.decode(path.read_bytes())
        for changes in (dict(mode="scripted"),dict(pack_bytes=7),dict(build_tag="unexpected")):
            with self.assertRaises(ValueError):
                device.identify(meta|changes,self.docs)

    def test_metadata_damage_and_corrupt_marker(self):
        for i in (20,48,77,-1):
            trace=bytearray(sample_trace(version=4))
            trace[i]^=1
            with self.assertRaises(ValueError):
                profile_report.decode(trace)
        with self.assertRaisesRegex(ValueError,"marker"):
            stamp.verify_marker(device.application(self.root,"profile"),"0"*32)
