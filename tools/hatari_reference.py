"""Shared Pocketsoft disk and debugger fixtures for offline Hatari runs."""
import re
import struct

# Launch before AES allocates the desktop. Track records on this particular
# STX have a 176-byte header and nine consecutive sectors through track 157.
def sector(i):
    return 176 + (i // 9)*4768 + 512*(i % 9)

def directory(name, cluster):
    return name.ljust(11, b' ') + b'\x10' + bytes(14) + cluster.to_bytes(2,'little') + bytes(4)

def auto_disk(root, out):
    disk = (root / 'data/captain_blood_pocketsoft.stx').read_bytes()
    image = bytearray(disk)
    base = sector(7)
    prg = image[base+128:base+160]
    if len(image)!=793456 or prg[:11]!=b'BLOOD   PRG' or image[base+416]:
        raise ValueError('Expected Pocketsoft STX directory')
    for fat in (1,4):
        p = sector(fat+1)+238  # even FAT12 cluster 500
        assert image[p:p+2]==bytes(2)
        image[p:p+2]=b'\xff\x0f'
    image[base+416:base+448]=directory(b'AUTO',500)
    p=sector(14+(500-2)*2)
    image[p:p+512]=directory(b'.',500)+directory(b'..',0)+prg+bytes(416)
    (out/'auto.stx').write_bytes(image)


def flight_packets(out, count, changes):
    """Supply the right button and steering at each manual IKBD read."""
    x,y=changes.get(1,(158,78))
    for t in range(64,count+1):
        x,y=changes.get(t,(x,y))
        packet=f'w $17775 1 0 {x-48} 0 {y-22}\n'
        if t<count:
            packet+=f'b pc = $17a7e :once :trace :file next{t}.ini\n'
            (out/f'next{t}.ini').write_text(f'b pc = $1799c :once :trace :file input{t+1}.ini\n')
        (out/f'input{t}.ini').write_text(packet)

def verify_landing(out, coordinate, count, expected, log):
    def hash31(values):
        h=0
        for value in values:
            h=(31*h+value)&0xffffffff
        return h

    steps=log.split(
        "Reading debugger commands from 'step.ini'")[1:]
    if len(steps)!=count-63 or not (out/'landed.bin').exists():
        raise RuntimeError(f'No touchdown at tick {count}, saw {len(steps)} manual steps')
    trace=[]
    for step in steps:
        def read_row(address):
            row=re.search(f'^{address:08X}: ([0-9a-fA-F ]+)',step,re.M)
            return bytes.fromhex(row[1].split('  ')[0])
        lives,front,_,distance,_,speed,hi,lo=struct.unpack('>8H',read_row(0x1c2b0))
        altitude=struct.unpack_from('>H',read_row(0x1c2c0),12)[0]
        trace.extend((7-(lives>>8),(front//4)%16,distance,speed,hi,lo,altitude))
    ram=(out/'landed.bin').read_bytes()
    if ram[0x1c736:0x1c738]!=b'\xff\xff':
        raise RuntimeError('Canyon did not finish naturally')
    screen=(out/'sky.bin').read_bytes()
    indices=[]
    for y in range(18,146):
        for x in range(32,288,16):
            planes=struct.unpack_from('>4H',screen,160*y+x//2)
            for bit in reversed(range(16)):
                indices.append(sum(((word>>bit)&1)<<i for i,word in enumerate(planes)))
    actual=(hash31(trace),hash31(ram[0x70400:0x74400]),hash31(indices))
    if actual!=expected:
        raise RuntimeError(f'Flight, terrain or landing mismatch {actual} vs {expected}')
    print(f'{coordinate}: {count} ticks, 16 KiB terrain and 256 x 128 landing matched')

