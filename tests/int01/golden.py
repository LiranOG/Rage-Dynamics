# SPDX-License-Identifier: GPL-3.0-only
"""Independent little-endian vectors, IEEE binary64, CRC-32/ISO-HDLC."""
from struct import pack
from zlib import crc32
from pathlib import Path
import sys
at=100_000_000
def header(kind,size):
    return pack('<4sHBBII8Q',b'RDB1',1,kind,1,size,0,1,1,at,at,1,21,10+kind,at+(30+20*kind)*1_000_000)
def vector(name,data,size):
    data+=pack('<I',crc32(data))
    assert len(data)==size
    path=Path('schemas')/('rdb1-'+name+'.hex')
    if sys.argv[1:]==['--generate']:
        path.write_text(data.hex()+'\n',encoding='ascii')
    assert bytes.fromhex(path.read_text())==data
    print(name,size,data[-4:].hex())
vector('input',header(1,292)+pack('<8B7d',0,127,127,127,0,1,2,0,-0.,-0.,-0.,-0.,.25,.5,0.)+
       bytes([0,1,1])+bytes(125)+pack('<4I',0xffffffff,*([0xfffffffe]*3)),292)
values={1:(1,0.),2:(1,0.),3:(1,6.),42:(7,at),45:(4,1)}
bits=sum(1<<(n-1) for n in values)
t=header(2,9628)+pack('<BB6x4Qd3Q64x',2,1,5,2,3,1,1/120,10**9//120,bits,bits)
for n in range(1,50):
    if n in values:
        tag,x=values[n]
        t+=pack('<BBB5xQQ',tag,2,1,at,n)+pack('<d' if tag==1 else '<Q',x)+bytes(16)
    else:t+=bytes(48)
    t+=bytes(144)
vector('telemetry',t,9628)
