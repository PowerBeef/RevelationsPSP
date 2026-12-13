"""Synthetic media, lighting and footprint regressions. No derived game bytes."""
from struct import pack,pack_into,unpack_from as read
from types import SimpleNamespace
import unittest

import cook
import episode
import illumination
import motion
import palette
import surfaces


def tex(rgb=0x779922):
    header=pack("<4s4I",b"TEX\0",165,8<<19|8<<6|1,12<<8,0)
    return header+pack("<QQ",0xfedcba9876543210,rgb<<40)*4


def material():
    m=bytearray(28+76+60+12)
    pack_into("<4s6I",m,0,b"MRL\0",32,1,1,0,28,104)
    path=b"model/stage/ok_BM"
    m[40:40+len(path)]=path
    pack_into("<II",m,108,23,12)
    m[104+24]=1
    pack_into("<I",m,104+52,164)
    pack_into("<3I",m,164,3,1,333)
    return m


def timeline():
    s=bytearray(144)
    strings=b"Root\0panel\0mColor\0"
    pack_into("<4sHH4I",s,0,b"SDL\0",21,3,0,21,0,len(s))
    pack_into("<2BH5I",s,24,1,0,0,0,0,0,0,0)
    pack_into("<2BH5I",s,48,2,0,0,5,5,200,0,0)
    pack_into("<2BH5I",s,72,7,20,2,1,11,0,96,112)
    pack_into("<II",s,96,3<<24,3<<24|20)
    pack_into("<4f4f",s,112,1,2,3,0,2,4,6,0)
    return s+strings


class Surfaces(unittest.TestCase):
    def test_panel_order_requires_verified_galley_material(self):
        note=dict(model="model/stage/s1/s100/scr01/Galley",policy="opaque",
                  base="model/stage/s1/textures/s100_041_BM",key=0x51b00879)
        wall=dict(note,base="model/stage/s1/textures/s100_037_BM",key=0xe1414176)
        case=dict(note,key=0x7b8e9834)
        decal=dict(note,policy="decal")
        self.assertEqual(sorted([note,case,decal,wall],key=surfaces.surface_order),
                         [wall,case,note,decal])
        for field in ("base","model"):
            self.assertEqual(surfaces.surface_order(dict(note,**{field:"other"})),1)

    def test_room_vertices_preserve_attributes_and_world_positions(self):
        for origin in episode.ORIGINS:
            x,z=origin
            data=pack("<ffI3f",.5,-1.,0x12345678,x+3.25,-.5,z-4.75)
            local=episode.room_vertices(data*2,origin)
            self.assertEqual(local,pack("<ffI3f",.5,-1.,0x12345678,3.25,-.5,-4.75)*2)

    def test_seams_keep_geometry_winding_and_local_attributes(self):
        def triangle(points,base=0):
            return b"".join(pack("<ffIfff",x+base,z+base,0xff000000+round(40*x+60*z),
                                 x,y,z) for x,y,z in points),[0,1,2]
        floor=triangle([(0,0,0),(2,0,0),(0,0,2)])
        wall=triangle([(1,0,0),(0,0,0),(0,1,0)],10)
        side=triangle([(0,0,.5),(0,0,1.5),(0,1,.5)],20)
        parallel=triangle([(.5,.001,0),(1.5,.001,0),(.5,1,0)])
        diagonal=triangle([(1,0,1),(2,0,0),(1,1,1)])
        source=[floor,wall,side,parallel,diagonal]
        aligned=episode.align_seams(source)
        self.assertEqual(aligned[1:],source[1:])
        data,idx=aligned[0]
        self.assertEqual(len(idx),12)
        vertices=[read("<ffIfff",data,i) for i in range(0,len(data),24)]
        self.assertEqual({v[3:] for v in vertices[3:]},{(1,0,0),(0,0,.5),(0,0,1.5)})
        for u,v,color,x,y,z in vertices:
            self.assertEqual((u,v,color),(x,z,0xff000000+40*x+60*z))
        area=0
        for j in range(0,len(idx),3):
            a,b,c=(vertices[k] for k in idx[j:j+3])
            twice=(b[0]-a[0])*(c[1]-a[1])-(c[0]-a[0])*(b[1]-a[1])
            self.assertGreater(twice,0)
            area+=twice
        self.assertEqual(area,4)
        self.assertEqual(episode.align_seams(aligned),aligned)

    def test_coverage_is_per_material_and_exact_path(self):
        path="model/stage/s1/textures/s100_006_BM"
        self.assertEqual(surfaces.coverage(path,0x4499102c),"decal")
        self.assertEqual(surfaces.coverage(path,0x6342f5c9),"cutout")
        self.assertEqual(surfaces.coverage("alternate/"+path,0x4499102c),"opaque")
        with self.assertRaisesRegex(ValueError,"unverified"):
            surfaces.coverage(path,0x12345678)

    def test_t8_coverage_is_exact_with_more_than_256_colors(self):
        samples={(i%256,i//256,(23*i)%256,i%16):i%11+1 for i in range(2500)}
        table,indices,stats=palette.palette(samples)
        self.assertEqual(stats["colors"],256)
        self.assertEqual(len(table),1024)
        self.assertEqual(palette.palette(dict(reversed(list(samples.items())))),(table,indices,stats))
        err=0
        for c,n in samples.items():
            i=indices[c]
            self.assertEqual(table[4*i+3],17*c[3])
            err+=sum((table[4*i+k]-c[k])**2 for k in range(3))*n*c[3]**2
        self.assertEqual(stats["rgb_rms"],round((err/(3*sum(samples.values())))**.5/15,4))
        for invalid in ({},{(1,2,3,16):1},{(1,2,3,15):0}):
            with self.assertRaises(ValueError):
                palette.palette(invalid)

    def test_t8_mips_share_one_palette_and_use_byte_aligned_tiles(self):
        data=pack("<4s6I",b"TEX\0",165,32<<19|64<<6|3,12<<8,0,2048,2560)
        for m in range(3):
            data+=pack("<QQ",0xfedcba9876543210,(0x779922+200*m)<<40)*(128>>(2*m))
        w,h,blob,quality=palette.indexed(data,3)
        self.assertEqual((w,h,len(blob)),(64,32,1024+2048+512+128))
        self.assertEqual(quality["bytes"],len(blob))
        self.assertEqual(quality["rgb_rms"],0)
        pos=1024
        for m in range(3):
            w,h,rgb,a=cook.decode(data,m)
            for i in range(w*h):
                y,x=divmod(i,w)
                tile=(y//8)*(w//16)+x//16
                label=blob[pos+tile*128+16*(y%8)+x%16]
                self.assertEqual(blob[label*4:label*4+4],rgb[3*i:3*i+3]+bytes([17*a[i]]))
            pos+=w*h
        for w,h in ((8,8),(32,7),(31,16)):
            with self.assertRaisesRegex(ValueError,"swizzle"):
                palette.tiles(bytes(w*h),w,h)

    def test_largest_world_map_keeps_the_same_smallest_level(self):
        self.assertEqual(episode.world_limit("model/stage/s1/textures/s100_016_BM"),512)
        self.assertEqual(episode.world_limit("model/textures/s100_016_BM"),256)
        self.assertEqual(episode.world_limit("model/stage/s1/textures/s100_016_NM"),256)
        self.assertEqual(episode.world_limit("model/stage/s1/textures/s100_036_BM"),256)
        for width,height in ((512,128),(256,512),(512,512)):
            levels=episode.world_mips(width,height)
            self.assertEqual(levels,4)
            self.assertEqual(levels-1,episode.world_mips(width>>1,height>>1))
            self.assertEqual(max(width,height)>>(levels-1),64)
        self.assertEqual(episode.world_mips(256,128),3)

    def test_wall_trim_only_on_overlapping_standing_shell(self):
        wall=[(-2,0,2,0,0,2)]
        upright=(0,.2,.1,.2,.2,1.6)
        choices=[upright,(0,.22,.1,.22,.5,1.), # shorter duplicate
                 (0,.05,.1,.05,0,1), (0,.3,.1,.3,0,1), # too close or freestanding
                 (0,.2,.1,.2,3,4), (2,.2,2.1,.2,0,1), # another deck or beyond the jamb
                 (0,.2,1.,.2,1,1.1)] # long, thin sloping rail
        self.assertEqual(episode.protrusions(wall,reversed(choices)),[upright])
        self.assertEqual(episode.protrusions([],choices),[])

    def test_wall_grid_sorts_each_bucket_independently(self):
        walls=[(x,1,x,1.2,0,2) for x in (1.,.95,.75,1.,-31.)]
        data=episode.wall_bins(b"".join(pack("<6f",*w) for w in walls))
        offsets=read("<257H",data)
        self.assertEqual(offsets[-1]*2,len(data))
        self.assertEqual(read("<5H",data,514),(4,2,1,0,3))
        with self.assertRaisesRegex(ValueError,"16-bit"):
            episode.wall_bins(pack("<6f",0,0,32,32,0,1)*256)

    def test_compact_preserves_seams_and_joints(self):
        def vertex(u,normal,joint,weight):
            return pack("<ff3bx4B4f",u,.2,normal,11,-2,1,joint,255,255,1,2,3,weight)
        a=vertex(.1,2,2,.5)
        b=vertex(.9,3,2,.5)
        c=vertex(.9,3,2,.4)
        d=vertex(.9,3,3,.5)
        unique,index,reuse,rigid=motion.compact(a+a+b+c+d,[1,2,3,4,0])
        self.assertEqual((unique,index,reuse,rigid),(a+b+c+d,[0,1,2,3,0],[0,0,2,3],0))
        # A split normal cannot reuse the first light. Differing weight or
        # joint invalidates it too. Position and UV differences alone do not.
        moved=bytearray(b)
        pack_into("<f",moved,16,-17.)
        lit=motion.shade_links(unique+moved,reuse+[4])
        self.assertEqual(lit[11::32],bytes([0,0,0,0,3]))
        far=motion.shade_links(a+b*254+a+moved,[0]+[1]*254+[0,256])
        self.assertEqual(far[255*32+11::32],bytes([255,2]))
        self.assertEqual(motion.shade_links(a+b*254+moved,[0]+[1]*254+[255])[-21],1)
        with self.assertRaises(ValueError):
            motion.shade_links(a,[1])
        with self.assertRaises(ValueError):
            motion.shade_links(a,[])
        self.assertEqual(motion.compact(vertex(.1,4,1,0),[0])[3],2)
        for blob,index in ((a,[-1]),(a,[1]),(a[:-1],[0])):
            with self.assertRaises(ValueError):
                motion.compact(blob,index)

    def test_four_weight_actor_binding(self):
        mod=bytearray(720)
        pack_into("<H",mod,6,5)
        pack_into("<f",mod,128+5*88,10)
        p=640
        pack_into("<3f",mod,p,1,2,3)
        pack_into("<2f",mod,p+16,.25,.5)
        pack_into("4B",mod,p+24,0,2,143,51)
        pack_into("4B",mod,p+28,7,8,9,10)  # Tangent, never joints.
        pack_into("4B",mod,p+32,1,3,48,13)
        full=motion.bind_vertices(mod,[p])
        self.assertEqual(len(full),32)
        self.assertEqual(read("4B",full,12),(0,2,1,3))
        self.assertEqual(read("4B",full,28),(143,51,48,13))
        self.assertEqual(motion.joints_at(full),{0,1,2,3})
        mod[p+35]=0
        with self.assertRaisesRegex(ValueError,"weights"):
            motion.bind_vertices(mod,[p])
        mod[p+34]=61
        triple=motion.bind_vertices(mod,[p])
        self.assertEqual(motion.joints_at(triple),{0,1,2})
        mod[p+26]=204
        mod[p+34]=0
        pair=motion.bind_vertices(mod,[p])
        self.assertAlmostEqual(read("<f",pair,28)[0],.2)
        self.assertEqual(motion.joints_at(pair),{0,2})
        merged,_,reuse,rigid=motion.compact(full+triple+pair,[0,1,2])
        self.assertEqual((len(merged),reuse,rigid),(96,[0,1,2],0))
        self.assertEqual(motion.shade_links(merged,reuse)[11::32],bytes(3))
        with self.assertRaisesRegex(ValueError,"additional"):
            motion.joints_at(full,bones=3)
        with self.assertRaisesRegex(ValueError,"weights"):
            motion.joints_at(full[:-1]+b"\0")
        mod[p+25]=4
        with self.assertRaisesRegex(ValueError,"bone index"):
            motion.bind_vertices(mod,[p])

    def test_alternating_passage_rows(self):
        grid=[(z,y,x) for z in range(-4,5) for y in range(-3,3) for x in range(-4,5)]
        ordered=sorted(grid,key=episode.passage_order)
        self.assertEqual(len(set(map(episode.passage_order,grid))),len(grid))
        for a,b in zip(ordered,ordered[1:]):
            self.assertEqual(sum(abs(k-v) for k,v in zip(a,b)),1)
        self.assertEqual(sorted([(2,1),(4,1),(0,1)],key=episode.passage_order),
                         [(4,1),(2,1),(0,1)])

    def test_root_cycle(self):
        def track(x,z):
            return {(255,4):([(0,(3,0,8,0)),(32,(3+x,0,8+z,0))],32)}
        self.assertEqual(motion.cycle_metres("WALK",track(0,175)),1.75)
        self.assertEqual(motion.cycle_metres("AIM_LEFT",track(150,0)),1.5)
        self.assertEqual(motion.cycle_metres("RIGHT",track(-150,0)),1.5)
        self.assertEqual(motion.cycle_metres("BACK",track(0,-150)),1.5)
        self.assertEqual(motion.cycle_metres("FIRE",{}),0)
        for bad in ({},track(0,-50),track(80,0),track(0,510)):
            with self.assertRaises(ValueError):
                motion.cycle_metres("WALK",bad)

    def test_scoped_names_and_mrl(self):
        p="model/stage/ok_BM"
        q="model/other/ok_BM"
        src=[(SimpleNamespace(name=path),45,tex(i)) for i,path in enumerate([p,q])]
        stage=surfaces.Stage(1,"room.arc",src)
        self.assertNotEqual(stage.get(p,"TEX"),stage.get(q,"TEX"))
        with self.assertRaisesRegex(ValueError,"ambiguous"):
            surfaces.Stage(1,"room.arc",src+src)
        with self.assertRaisesRegex(ValueError,"unresolved"):
            stage.get("ok_BM","TEX")
        m=material()
        self.assertEqual(surfaces.records(m)[23]["slots"][0]["path"],p)
        self.assertEqual(cook.materials(m)[23],p)
        pack_into("<I",m,168,3)
        with self.assertRaisesRegex(ValueError,"texture index"):
            surfaces.records(m)

    def test_actor_same_basename(self):
        a,b="model/hero/common_BM","model/other/common_BM"
        assets={(a+".tex","FILE"):tex(0xff0000),(b+".tex","FILE"):tex(0x0000ff)}
        self.assertNotEqual(episode.actor_texture(assets,a,8,False,0),
                            episode.actor_texture(assets,b,8,False,0))

    def test_opaque_highlight_response(self):
        t=tex(0x8888ff)
        out=surfaces.shine_mask(t,t,0,8,8)
        self.assertEqual(len(out),64)
        self.assertEqual(out[0],0)
        self.assertGreater(out[3],out[1])
        self.assertLessEqual(max(out),15)
        with self.assertRaisesRegex(ValueError,"dimensions"):
            surfaces.shine_mask(t,t,0,16,8)
        broken=bytearray(t)
        broken[13]=11
        with self.assertRaisesRegex(ValueError,"A4"):
            surfaces.shine_mask(broken,t,0,8,8)
        with self.assertRaisesRegex(ValueError,"dimensions"):
            cook.swizzle_t4(out,8,8)

    def test_raw_etc_rgba_swizzle_and_length(self):
        t=tex()
        w,h,pixels,alpha=cook.decode(t)
        self.assertEqual((w,h),(8,8))
        self.assertEqual(list(alpha[:4]),[0,4,8,12])
        self.assertEqual(list(alpha[8:12]),[1,5,9,13])
        packed=cook.texture(t,cutout=True)[2]
        for y in range(h):
            for x in range(w):
                k=y*w+x
                r,g,b=pixels[3*k:3*k+3]
                expected=(r>>3)|((g>>3)<<5)|((b>>3)<<10)|((alpha[k]>=7)<<15)
                self.assertEqual(read("<H",packed,episode.texel(x,y,w))[0],expected)
        with self.assertRaisesRegex(ValueError,"truncated"):
            cook.decode(t[:-1])

    def test_atlas_midpoint_and_seam(self):
        colors=[0xff0000ff,0xff00ff00,0xffff0000]
        points=[(0,0),(2,0),(1,.1)]
        vertices=b"".join(pack("<ffI3f",x,y,c,x,y,0) for (x,y),c in zip(points,colors))
        uv=[(0,0),(1,0),(.5,1)]
        blob,idx=episode.subdivide(vertices,[0,1,2],1.4,coords=uv)
        self.assertEqual((len(idx),len(uv),uv[3]),(6,4,(.5,0.)))
        self.assertEqual(read("<I",blob,80)[0],0xff007f7f)
        atlas=2,2,bytes([200,0,0, 0,200,0, 0,0,200, 0,0,0])
        self.assertEqual(surfaces.bilinear(atlas,(.5,.5)),[50,50,50])
        self.assertEqual(surfaces.bilinear(atlas,(.25,.25)),[200,0,0])
        with self.assertRaisesRegex(ValueError,"subdivided"):
            surfaces.illuminate(blob,atlas,uv[:-1],0)

    def test_rotor_schedule(self):
        nodes=[dict(name=f"Fan{i:02}",fields=dict(mpModel=surfaces.ROOT+"scr01/Fan",
                    mDrawMode=9,mPos=(10*i,100,200)),curves=dict(mAngle=[
                        dict(mode=3,frame=0,value=(0.,0.,0.)),
                        dict(mode=3,frame=239,value=(0.,0.,44.-i*4))])) for i in range(3)]
        schedule=dict(duration=240,nodes=nodes)
        self.assertEqual(episode.fan_tracks(schedule),[(0.,1.,2.,44.),(.1,1.,2.,40.),(.2,1.,2.,36.)])
        with self.assertRaisesRegex(ValueError,"animation"):
            episode.fan_tracks(dict(schedule,duration=0))
        with self.assertRaisesRegex(ValueError,"placements"):
            episode.fan_tracks(dict(schedule,nodes=nodes[:2]))
        nodes[2]["curves"]["mAngle"][1]["value"]=(1.,0.,30.)
        with self.assertRaisesRegex(ValueError,"orientation"):
            episode.fan_tracks(schedule)
        nodes[2]["fields"]["mpModel"]=surfaces.ROOT+"scr02/Fan"
        with self.assertRaisesRegex(ValueError,"placements"):
            episode.fan_tracks(schedule)

    def test_key_bounds_and_falloff(self):
        data=timeline()
        node,=illumination.tracks(data)["nodes"]
        self.assertEqual(node["fields"]["mColor"],(1,2,3))
        self.assertEqual(node["curves"]["mColor"][1]["frame"],20)
        self.assertEqual(node["curves"]["mColor"][1]["value"],(2,4,6))
        pack_into("<I",data,100,0)
        with self.assertRaisesRegex(ValueError,"order"):
            illumination.tracks(data)
        point=illumination.coefficients({"fields":dict(mPos=(0,100,0),mStart=100,mEnd=300,
              mDir=(0,-1,0),mCone=60,mSpread=5,mColor=(1,1,1))})
        self.assertEqual(illumination.weight(point,(0,0,0)),1)
        self.assertEqual(illumination.weight(point,(0,2,0)),0)
        self.assertAlmostEqual(illumination.weight(point,(0,-1,0)),.5)
        self.assertEqual(illumination.weight(point,(0,-2,0)),0)
