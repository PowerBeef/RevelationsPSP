"""Convert the card's English GFD, A4 glyphs and cockpit numerals to a PSP T4 sheet."""
import hashlib
from cook import swizzle_t4
from struct import pack, unpack_from as read

ROOT="id_bhr/"
FONT=ROOT+"00_font/Font_eng"
GLYPHS=FONT+".gfd"
ALPHA=FONT+"_00_AM_NOMIP.tex"
HUD=ROOT+"10_cockpit/tex/cockpit_01_ID_HQ.tex"
GOAL=ROOT+"10_cockpit/goal.gui"
COCKPIT=ROOT+"10_cockpit/cockpit_sub.gui"
INPUTS={GLYPHS,ALPHA,HUD,GOAL,COCKPIT}

W,H=256,128
SIZE=96*4+64+W*H//2


def glyphs(gfd):
    if len(gfd)<57 or gfd[:8]!=b"GFD\0\5\10\1\0":
        raise ValueError("bad GFD header")
    sheets,count=read("<II",gfd,24)
    n,=read("<I",gfd,52)
    start=57+n
    if (sheets!=1 or start+16*count!=len(gfd) or
            gfd[56:start]!=FONT.replace("/","\\").encode()+b"\0"):
        raise ValueError("unexpected font name or table length")
    chars={}
    for pos in range(start,len(gfd),16):
        k,page=read("<IB",gfd,pos)
        if not 32<=k<=126:
            continue
        xy=int.from_bytes(gfd[pos+5:pos+8],"little")
        wh=int.from_bytes(gfd[pos+9:pos+12],"little")
        bearing,advance=gfd[pos+8],gfd[pos+12]
        x,y,w,h=xy&4095,xy>>12,wh&4095,wh>>12
        if (page or k in chars or h!=24 or not 1<=w<=16 or x+w>W or y+h>96 or
                bearing>1 or not 1<=advance<=16):
            raise ValueError("GFD glyph extent or duplicate character")
        chars[k]=(x,y,w,advance|bearing<<7)
    if len(chars)!=95:
        raise ValueError("incomplete printable alphabet")
    return chars


def pixels(blob,w,h,fmt,size):
    if (len(blob)!=20+size or blob[:5]!=b"TEX\0\xa5" or blob[13]!=fmt or
            read("<I",blob,8)[0]!=(h<<19|w<<6|1) or read("<I",blob,16)[0]):
        raise ValueError("bad interface texture")
    return memoryview(blob)[20:]


def morton(x,y,width):
    tile=((y//8)*(width//8)+x//8)*64
    return tile+(x&1)+(y&1)*2+(x&2)*2+(y&2)*4+(x&4)*4+(y&4)*8


def swizzle(coverage):
    return swizzle_t4(coverage,W,H)


def sheet(inputs):
    for gui,key in ((GOAL,FONT),(COCKPIT,HUD[:-4])):
        if key.replace("/","\\").encode()+b"\0" not in inputs[gui]:
            raise ValueError("unexpected interface binding")
    chars=glyphs(inputs[GLYPHS])
    alpha=pixels(inputs[ALPHA],256,256,14,32768)
    numbers=pixels(inputs[HUD],512,256,3,524288)
    coverage=bytearray(W*H)
    header=bytearray(96*4)
    for k,(x,y,w,spacing) in chars.items():
        header[(k-32)*4:(k-31)*4]=bytes((x,y,w,spacing))
        for v in range(y,y+24):
            for u in range(x,x+w):
                i=morton(u,v,256)
                coverage[v*W+u]=alpha[i//2]>>((i&1)*4)&15
    # The first ten cockpit cells are 12x14. Discard the panel color and
    # retain just the bright strokes so the runtime can tint a low count.
    for y in range(14):
        for x in range(120):
            a,b,g,r=read("4B",numbers,4*morton(x,y,512))
            if a and min(b,g,r)>128:
                coverage[(96+y)*W+x]=a>>4
    for k in range(10):
        if not any(coverage[(96+y)*W+12*k+x] for x in range(12) for y in range(14)):
            raise ValueError("missing cockpit number")
    palette=b"".join(pack("<I",0xffffff | i*17<<24) for i in range(16))
    return header+palette+swizzle(coverage)


def convert(assets):
    inputs={key:assets[key,"FILE"] for key in INPUTS}
    data=sheet(inputs)
    return data,dict(font=FONT,symbols=95,numerals=10,bytes=len(data),format="T4",
                     sources={k:hashlib.sha256(v).hexdigest() for k,v in sorted(inputs.items())})
