"""Small synthetic REVTRACE data. No card, SDK or emulator needed."""
from pathlib import Path
import tempfile
import unittest

import profile_report as p


def sample_trace(frames=((1,2,0xfffffffe),(2,4,2)),version=3):
    fmt={1:p.V1,2:p.V2,3:p.V3,4:p.ROW}[version]
    data=p.HEADER.pack(0x31545652,version,fmt.size,0,4096,0x34305045,0,333,166,900,600,8192)
    if version==4:
        data+=p.HEADER4.pack(*p.HEADER.unpack(data),bytes(range(16)),123000,102000,4096,8192)[p.HEADER.size:]
    body=bytearray()
    for i,blanks,counter in frames:
        row=dict.fromkeys(p.FIELDS,0)
        row.update(frame=i,vblanks=blanks,vcount=counter,draws=12,list_bytes=128,
                   samples=i*1024,swap_us=blanks*16667,step_us=5,fence_us=6)
        if version==4:
            row.update(ready_wall_us=16,idle_us=5,load_room=i,load_serial=i,page_bits0=7,page_bits2=1)
        body.extend(fmt.pack(*list(row.values())[:fmt.size//4]))
    tail=p.TRAILER.pack(0x21444e45,len(frames),0,0,1,1,1)
    check=p.checksum(data+body+tail if version==4 else body)
    return data+body+p.TRAILER.pack(0x21444e45,len(frames),check,0,1,1,1)


class Telemetry(unittest.TestCase):
    def test_counter_rollover_and_work(self):
        header,rows=p.decode(sample_trace())
        self.assertEqual(header["mode"],"interactive")
        summary=p.summarize(rows)
        self.assertEqual(summary["on_time_pct"],50)
        self.assertEqual(summary["ready_us"]["p95"],11)
        self.assertEqual(summary["longest_miss_streak"],1)

    def test_older_profiles_keep_their_own_stride(self):
        for version in (1,2,3,4):
            head,rows=p.decode(sample_trace(version=version))
            self.assertEqual((head["version"],len(rows),rows[0]["ready_us"]),(version,2,11))
            self.assertEqual(rows[1]["reused"],0)
            wrong=bytearray(sample_trace(version=version))
            wrong[4]=4 if version==1 else 1
            with self.assertRaises(ValueError):
                p.decode(wrong)

    def test_build_stamp_and_page_mask(self):
        data=sample_trace(version=4)
        header,rows=p.decode(data)
        self.assertEqual(header["build_tag"],bytes(range(16)).hex())
        self.assertEqual(header["initial_io_us"],102000)
        self.assertEqual(p.transfers(rows)[0]["pages"],[0,1,2,64])
        self.assertEqual(p.ROW.size,384)
        with tempfile.TemporaryDirectory() as tmp:
            path=Path(tmp)/"run.bin"
            path.write_bytes(data)
            with self.assertRaisesRegex(ValueError,"different build"):
                p.analyze(path,path.parent,"PPSSPP",expected_tag="another")

    def test_classify_waits_without_hiding_gameplay_stalls(self):
        _,rows=p.decode(sample_trace(tuple((k,2,k*2) for k in range(1,11))))
        for i,r in enumerate(rows):
            r.update(swap_us=33333,ticks=1)
            if 1<=i<=4 or 7<=i<=8:
                r["flags"]|=32
        rows[0].update(flags=8,world_tri=25001,world_draws=101)
        rows[1].update(vblanks=3)
        rows[2].update(flags2=1,vblanks=30,swap_us=500000,ticks=0)
        rows[3].update(flags2=1,vblanks=2,ticks=0)
        rows[4].update(vblanks=9,swap_us=150000,ticks=2)
        rows[5].update(flags2=2,vblanks=60,swap_us=1000000)
        rows[6].update(flags2=4,vblanks=4,swap_us=68000)
        rows[9].update(flags2=8)
        a=p.pacing(rows,"PPSSPP")
        self.assertEqual(a["gameplay"]["frames"],6)
        self.assertEqual(a["gameplay"]["world_pressure"],dict(triangles_over_25000=1,draws_over_100=1))
        self.assertEqual(a["gameplay"]["longest_miss_streak"],1)
        self.assertEqual(a["gameplay"]["catchup_presents"],1)
        self.assertEqual(a["failed_transitions"],[10])
        self.assertEqual(a["unplanned_gaps_over_100ms"],[5])
        self.assertEqual([d["wait_us"] for d in a["doors"]],[533333,0])
        self.assertEqual(a["door_wait_us"]["p95"],533333)
        self.assertFalse(a["budget_checks"]["gap_budget"])
        self.assertFalse(a["budget_checks"]["device_evidence"])
        self.assertIsNone(p.pacing(rows[2:4],"console")["gameplay"])

    def test_soak_requires_complete_equal_routes_and_accounts_for_resets(self):
        _,rows=p.decode(sample_trace(tuple((k,2,k*2) for k in range(1,36))))
        for i,r in enumerate(rows):
            room=i%7
            r.update(room=room,game_tick=room,sequence=room+1,command=room*11,
                     flags=64 if room==6 else 0,state=1000+room)
            if room==0 and i:
                r.update(flags2=256,swap_us=177000)
        runs=p.routes(rows,5)
        self.assertEqual([run["first"] for run in runs],[1,8,15,22,29])
        self.assertEqual(len({run["fingerprint"] for run in runs}),1)
        pacing=p.pacing(rows,"PPSSPP")
        self.assertEqual(len(pacing["explicit_waits"]["route_reset"]),4)
        self.assertEqual(pacing["gameplay"]["frames"],31)
        self.assertFalse(pacing["unplanned_gaps_over_100ms"])
        with self.assertRaisesRegex(ValueError,"complete routes"):
            p.routes(rows[:28],5)
        with self.assertRaisesRegex(ValueError,"incomplete"):
            p.routes(rows[:-1],5)
        for field in ("command","pose_ids","state","hp","ammo","yaw","x","z","assists","flags"):
            rows[23][field]+=1
            with self.assertRaisesRegex(ValueError,"route 4 at sample 3"):
                p.routes(rows,5)
            rows[23][field]-=1
        rows[0]["flags2"]=256
        with self.assertRaisesRegex(ValueError,"incomplete"):
            p.routes(rows)

    def test_incomplete_corrupt_and_discontinuous(self):
        data=sample_trace()
        for broken in [data[:-1],data[:-60]+b"!" +data[-59:],
                       sample_trace(((1,2,2),(3,2,4))),sample_trace(((1,2,2),(2,2,5)))]:
            with self.assertRaises(ValueError):
                p.decode(broken)

    def test_console_provenance_and_no_overwrite(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp)
            raw=root/"trace.bin"
            raw.write_bytes(sample_trace())
            with self.assertRaisesRegex(ValueError,"model"):
                p.analyze(raw,root,"console")
            result=p.analyze(raw,root,"PPSSPP")
            self.assertEqual(result["source"],"PPSSPP")
            with self.assertRaises(FileExistsError):
                p.analyze(raw,root,"PPSSPP")
