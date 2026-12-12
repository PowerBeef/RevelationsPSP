from struct import pack,pack_into
from unittest import TestCase
from inputs import decode


class Recording(TestCase):
    def test_poll_index(self):
        header=bytearray(256)
        pack_into("<4sQ",header,0,b"CTM\x1b",0x0004000000060200)
        pack_into("<Q",header,84,1)
        movie=header+pack("<BHhh",0,9,-120,110)+pack("<BHHBx",1,150,105,1)
        pad,touch=decode(movie)
        self.assertEqual(pad[1:7],(1,"pad","A Start",-120,110,""))
        self.assertEqual(touch[1:7],(1,"touch","",150,105,1))
        for invalid in (header,movie[:-1],bytes(256)):
            with self.assertRaises(ValueError):
                list(decode(invalid))
