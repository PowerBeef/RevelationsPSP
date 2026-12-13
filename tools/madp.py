"""Decode the supplied card's mono/stereo MADP v4 streams to native-rate PCM."""
from array import array
from struct import unpack_from


def decode(data, expected_channels):
    if len(data)<44 or data[:8]!=b"MADP\4\0\0\0":
        raise ValueError("expected MADP v4")
    channels,flags,block,count,rate,_,_,start,size=unpack_from("<BBH6I",data,8)
    if (channels!=expected_channels or channels not in (1,2) or flags or block!=256 or
            start!=44+48*channels or not 4000<=rate<=44100 or not count or size%8 or
            start+size!=len(data) or (count+13)//14*8*channels>size or
            (channels>1 and size%(channels*block))):
        raise ValueError("invalid MADP channel layout or extent")
    # The first 32 bytes per channel are eight signed predictor pairs.
    # The remaining 16 are state, outside the coefficient table. Frames
    # of fourteen samples alternate in blocks of 256 bytes per channel.
    out=array("h",[0])*(count*channels)
    for channel in range(channels):
        coefficients=unpack_from("<16h",data,44+48*channel)
        a=b=0
        cursor=channel
        for frame in range((count+13)//14):
            chunk,offset=divmod(frame*8,block)
            pos=start+(chunk*channels+channel)*block+offset
            predictor,shift=divmod(data[pos],16)
            if predictor>=8:
                raise ValueError("invalid MADP predictor")
            first,second=coefficients[2*predictor:2*predictor+2]
            for byte in data[pos+1:pos+8]:
                for nibble in divmod(byte,16):
                    y=(((nibble^8)-8)<<shift)+((first*a+second*b+1024)>>11)
                    b,a=a,-32768 if y< -32768 else 32767 if y>32767 else y
                    if cursor<len(out):
                        out[cursor]=a
                    cursor+=channels
    return rate,out
