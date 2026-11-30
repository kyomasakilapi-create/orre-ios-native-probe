"""合成GPU画像だけをRGBAからPNGへ保存する。ゲーム画像は入力しない。"""
from pathlib import Path
import struct
import zlib

def write_png(source,destination,width=64,height=64):
    data=Path(source).read_bytes()
    if len(data)!=width*height*4: raise ValueError('合成RGBAのサイズが一致しません')
    def chunk(name,value):
        return struct.pack('>I',len(value))+name+value+struct.pack('>I',zlib.crc32(name+value)&0xffffffff)
    # GLの読み戻しは下から上。PNGは上から下へ並べる。
    rows=b''.join(b'\0'+data[y*width*4:(y+1)*width*4] for y in reversed(range(height)))
    png=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',width,height,8,6,0,0,0))+chunk(b'IDAT',zlib.compress(rows))+chunk(b'IEND',b'')
    Path(destination).write_bytes(png)
