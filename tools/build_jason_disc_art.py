"""Lay out original game material samples on the custom boss's existing UVs."""
from pathlib import Path
import struct
import sys

def sections(path):
    data = path.read_bytes()
    offset = 40
    result = []
    for size in struct.unpack_from("<5I", data, 20):
        result.append(memoryview(data)[offset:offset+size])
        offset += size
    return result


def word(data, offset):
    return struct.unpack_from("<I",data,offset)[0]


def build(disc_art, boss, output):
    data=disc_art.read_bytes()
    if len(data)!=sum((256>>i)**2//2 for i in range(7)):
        raise ValueError('Expected 256-square BC1 art with mip levels through 4 by 4')
    _, _, _, tx, fx = sections(boss)
    desc = word(tx,8)
    fmt=word(tx,desc+12)
    if (fmt & 0xffff)!=0x0c29: raise ValueError("Expected a BC1 boss atlas")
    base_size=(1 << ((fmt>>20)&15))*(1 << ((fmt>>24)&15))//2
    start = word(tx,desc+4)
    samples = b''.join(fx[start+i:start+i+16] for i in (0,base_size//2,base_size-16))
    def array(name, values):
        rows = [",".join(f"0x{v:02x}" for v in values[i:i+16]) for i in range(0,len(values),16)]
        return "static constexpr unsigned char " + name + "[] = {\n" + ",\n".join(rows) + "\n};\n"
    output.write_text(array("jasonArtSamples",samples) + array("jasonDiscArt",data), encoding="ascii")


if __name__ == "__main__":
    build(*(Path(p) for p in sys.argv[1:]))
