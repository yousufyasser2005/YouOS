#!/usr/bin/env python3
"""Writes the WebP files in tests/host/media/data, each with a PNG of the pixels
libwebp reads back. Run once by hand (needs Pillow with WebP); the results are
committed."""
import io, os, random
from PIL import Image

d = os.path.join(os.path.dirname(os.path.abspath(__file__)), "data")

def make(t):
    r=random.Random(t);w=r.randint(1,300);h=r.randint(1,220);kind=r.choice(["noise","grad","pal","blocks","mix"])
    mode=r.choice(["RGB","RGBA"]);n=len(mode)
    if kind=="noise": data=bytes(r.randrange(256) for _ in range(w*h*n))
    elif kind=="grad": data=bytes(((x*3+y*2+k*31+r.randrange(4))&255) for y in range(h) for x in range(w) for k in range(n))
    elif kind=="pal":
        cols=[bytes(r.randrange(256) for _ in range(n)) for _ in range(r.choice([1,2,3,4,5,16,17,200,256]))]
        data=b"".join(r.choice(cols) for _ in range(w*h))
    elif kind=="blocks":
        data=bytes((((x//13)*40+(y//7)*90+k*60)&255) for y in range(h) for x in range(w) for k in range(n))
    else:
        data=bytearray()
        for y in range(h):
            for x in range(w):
                if (x//40+y//40)%2: data+=bytes(r.randrange(256) for _ in range(n))
                else: data+=bytes(((x+y+k*50)&255) for k in range(n))
        data=bytes(data)
    im=Image.frombytes(mode,(w,h),data)
    b=io.BytesIO();im.save(b,"WEBP",lossless=True,exact=True,quality=r.choice([0,50,80,100]),method=r.randint(0,6))
    return b.getvalue()
def save(name, data):
    open(os.path.join(d, name + ".webp"), "wb").write(data)
    Image.open(io.BytesIO(data)).convert("RGBA").save(os.path.join(d, name + "_webp.png"), optimize=True)

def lossless(im, **kw):
    b = io.BytesIO()
    im.save(b, "WEBP", lossless=True, exact=True, **kw)
    return b.getvalue()

# three generated pictures that together use every transform and predictor
for seed in (52, 42, 204):
    save("wmix%d" % seed, make(seed))
# palette sizes: 8, 4, 2 and 1 indices per pixel byte
for n in (2, 4, 16, 200):
    r = random.Random(n)
    cols = [tuple(r.randrange(256) for _ in range(4)) for _ in range(n)]
    im = Image.new("RGBA", (45, 29))
    im.putdata([cols[r.randrange(n)] for _ in range(45 * 29)])
    save("wpal%d" % n, lossless(im))
save("wone", lossless(Image.new("RGB", (1, 1), (12, 200, 99))))
# unlike areas side by side: several groups of codes
im = Image.new("RGB", (160, 128))
r = random.Random(3)
im.putdata([(r.randrange(256), r.randrange(64), 0) if x < 40 else ((x * 2) & 255, (y * 2) & 255, 128)
            for y in range(128) for x in range(160)])
save("wgroups", lossless(im, method=6, quality=100))
# an extended header and an odd-sized chunk in front of the picture
save("wicc", lossless(Image.new("RGB", (20, 10), (1, 2, 3)), icc_profile=b"abcde"))

b = io.BytesIO()
Image.new("RGB", (16, 16), (200, 10, 10)).save(b, "WEBP", quality=80)
open(os.path.join(d, "wlossy.webp"), "wb").write(b.getvalue())
b = io.BytesIO()
Image.new("RGB", (8, 8), (255, 0, 0)).save(b, "WEBP", save_all=True, lossless=True,
                                          append_images=[Image.new("RGB", (8, 8), (0, 255, 0))])
open(os.path.join(d, "wanim.webp"), "wb").write(b.getvalue())
