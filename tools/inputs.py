"""Export Azahar 2127.1 CTM samples without equating input polls with video frames."""
import argparse
import csv
import hashlib
from pathlib import Path
from struct import unpack_from

TYPES=("pad","touch","accelerometer","gyroscope","ir","extra")
BUTTONS="A B Select Start Right Left Up Down R L X Y Debug GPIO14".split()


def decode(data):
    if len(data)<256 or data[:4]!=b"CTM\x1b" or (len(data)-256)%7:
        raise ValueError("incomplete or unsupported CTM")
    title=unpack_from("<Q",data,4)[0]
    if title!=0x0004000000060200:
        raise ValueError("expected the US Episode 1 reference title")
    count=unpack_from("<Q",data,84)[0]
    poll=0
    for pos in range(256,len(data),7):
        kind=data[pos]
        if kind>=len(TYPES):
            raise ValueError("unrecognized device")
        buttons=""
        x=y=z=""
        if kind==0:
            poll+=1
            mask,x,y=unpack_from("<Hhh",data,pos+1)
            buttons=" ".join(k for n,k in enumerate(BUTTONS) if mask&(1<<n))
        elif kind==1:
            x,y,z=unpack_from("<HHB",data,pos+1)
        elif kind in (2,3):
            x,y,z=unpack_from("<hhh",data,pos+1)
        yield ((pos-256)//7,poll,TYPES[kind],buttons,x,y,z,data[pos+1:pos+7].hex())
    if count!=poll:
        raise ValueError(f"expected {count} pad samples, received {poll}")


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("movie",type=Path)
    parser.add_argument("csv",type=Path)
    args=parser.parse_args()
    data=args.movie.read_bytes()
    if args.csv.resolve()==args.movie.resolve():
        raise SystemExit("choose a different output path")
    # Validate all input records before writing a new timeline.
    samples=sum(1 for _ in decode(data))
    with args.csv.open("w",newline="") as f:
        writer=csv.writer(f)
        writer.writerow("record,pad_poll,device,buttons,x,y,z_or_valid,raw_hex".split(","))
        writer.writerows(decode(data))
    print(samples,"samples, revision",data[12:32].hex(),"SHA-256",hashlib.sha256(data).hexdigest())
