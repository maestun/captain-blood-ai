"""Reproduce the Pocketsoft 1 MiB reference run. No native runtime dependency."""
import argparse
import os
import re
import struct
from pathlib import Path
import subprocess
import time

root = Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--scene', choices=['arm','bridge','destroy','reference','scanner','flight','steering','probe-loss','contact','voice','portrait','transfer','disintegrate','upcom','save','restore'], default='reference')
parser.add_argument('--state',type=Path,help='4096-byte CPT for the restore scene')
args=parser.parse_args()
scene=args.scene
out = root / 'build' / scene
out.mkdir(parents=True, exist_ok=True)
disk = (root / 'data/captain_blood_pocketsoft.stx').read_bytes()

# Launch before AES allocates the desktop. Track records on this particular
# STX have a 176-byte header and nine consecutive sectors through track 157.
def sector(i):
    return 176 + (i // 9)*4768 + 512*(i % 9)

def directory(name, cluster):
    return name.ljust(11, b' ') + b'\x10' + bytes(14) + cluster.to_bytes(2,'little') + bytes(4)

def auto_disk():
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

auto_disk()
(out/'rng.ini').write_text('e d0\n')
commands=[]
ticks=[3110,6200,6350,9300]
events=[(3110,'keypress 57'),(6350,'doubleclick')]
if scene!='reference':
    ticks.extend([9600,10000])
    if scene not in ('save','restore','arm','bridge','destroy'): events.append((9600,'doubleclick'))
    (out/'10000.bin').unlink(missing_ok=True)
if scene in ('steering','probe-loss'):
    ticks.extend([10500,11000])
    # Pin the flight generator coordinate before $1bc7a. Leave the game
    # world intact. Use the guarded planet threshold and a constant IKBD
    # packet after descent, recording terrain and every manual update.
    (out/'terrain.ini').write_text('w $1ac44 0 0 41 186\n')
    (out/'guard.ini').write_text('w $1c2da 0 160\n')
if scene=='probe-loss':
    (out/'manual.ini').write_text('b pc = $1bfe8 :trace :file lost.ini\n')
    (out/'lost.ini').write_text('e VBL\nsavebin lost.bin $76000 $1fc0\n')
    (out/'lost.bin').unlink(missing_ok=True)
if scene=='steering':
    (out/'manual.ini').write_text('savebin manual.bin $0 $100000\n'
        'b pc = $1799c :trace :file packet.ini\n'
        'b pc = $1bf56 :once :trace :file project1.ini\n'
        'b pc = $1bf66 :trace :file steering.ini\n')
    # Alternate breakpoint addresses so the next capture can't trigger
    # until the current frame has reached the end of the drawing routine.
    frames=(1,5,12,32,64,90,94)
    for i in range(1,max(frames)+1):
        script=[]
        if i in frames:
            script.append(f'savebin projection{i}.bin $76000 $1fc0')
            (out/f'projection{i}.bin').unlink(missing_ok=True)
        if i<max(frames):
            script.append(f'b pc = $1bf62 :once :trace :file drawn{i}.ini')
            (out/f'drawn{i}.ini').write_text(f'b pc = $1bf56 :once :trace :file project{i+1}.ini\n')
        (out/f'project{i}.ini').write_text('\n'.join(script)+'\n')
    (out/'packet.ini').write_text('w $17775 0 0 142 0 88\n')
    (out/'steering.ini').write_text('m b $1c2b0-$1c2df\nm b $1bc0e-$1bc12\nm b $1c720-$1c723\n')
    (out/'manual.bin').unlink(missing_ok=True)
if scene in ('save','restore'):
    ticks.append(10200)
if scene=='restore':
    if not args.state or args.state.stat().st_size!=4096:
        parser.error('restore requires --state FILE with a 4096-byte save')
    (out/'native.cpt').write_bytes(args.state.read_bytes())
    # Supply the buffer after the original size check, without writing the disk.
    (out/'restore.ini').write_text('loadbin native.cpt $70000\nr pc=$18356\n')
    ticks.append(11000)
    (out/'11000.bin').unlink(missing_ok=True)
if scene=='save':
    # Force the save branch of the shared save/load button before 05:00.
    (out/'choose-save.ini').write_text('r d0=$1f4\n')
    (out/'state.ini').write_text('savebin original.cpt $70000 $1000\nsavebin state.bin $0 $100000\n')
    (out/'original.cpt').unlink(missing_ok=True)
if scene in ('contact','voice','portrait','transfer','disintegrate','upcom'):
    # Research shortcut: signal the end of the canyon to the original
    # flight loop. All contact selection and dialogue run in the ST game.
    (out/'finish.ini').write_text('w $1c736 $ff $ff\n')
    ticks.extend([11000,13000])
    for tick in (11000,13000):
        (out/f'{tick}.bin').unlink(missing_ok=True)
if scene=='portrait':
    (out/'buggol.ini').write_text('r d0=$10\n')
    (out/'actor.ini').write_text('b pc = $17044 :trace :file cursor.ini\n')
    (out/'cursor.ini').write_text('e a5\n')
if scene in ('voice','transfer','disintegrate','upcom'):
    # Pin only the bank choice. Retain the game's own opening, dictionary,
    # symbol scheduling and timer handler. Trace D0 before its PSG lookup.
    (out/'migrax.ini').write_text('r d0=$20\n')
    (out/'voice.ini').write_text('b pc = $17500 :trace :file sample.ini\n')
    (out/'sample.ini').write_text('e d0\n')
if scene=='arm':
    ticks.extend([9400,9450,9500,*range(9510,9523),9550,9605,9620,9640,9700,
                  *range(10005,10121,5),10200,10300,10400,10500,10510,10520,10600])
    ticks.sort()
if scene in ('bridge','destroy'): ticks.extend([10200,10400,10600,11000,11600])
# Advance MIGRAX via the transmitter. Then drag the vocabulary slider,
# select a symbol, move the insertion point and press the erase button.
if scene=='upcom':
    clicks={13000:(160,78),13600:(160,78),14200:(160,78),14800:(160,78),
            15400:(160,78),16000:(160,78),16600:(160,78),17200:(160,78),
            17800:(160,78),18400:(160,78),19000:(160,78),19600:(160,78)}
    ticks.extend(range(13600,20200,600))
    ticks.extend([20200,20210,20300,20400,20500,20600,20700,20800,20900])
    clicks.update({20200:(216,5),20300:(52,56),20400:(68,36),20500:(176,78),
                   20600:(196,56),20700:(280,54)})
if scene in ('transfer','disintegrate'):
    clicks={tick:(160,78) for tick in range(13000,16600,600)}
    # Up to three optional answers precede MIGRAX's consent at $360a.
    clicks[16800]=(132,56)
    clicks.update({tick:(160,78) for tick in range(16900,20900,700)})
    clicks[21200]=(12,36)
    clicks[22000]=(248,68) if scene=='transfer' else (60,66)
    if scene=='transfer':
        clicks[23400]=(12,36)
        ticks.extend([23410,23430,23460,23498,23499,23500,23600,24000,24500,25000])
    ticks.extend(sorted(set(clicks)-set(ticks)))
    ticks.extend(range(21201,21237))
    ticks.extend(range(21240,21401,5))
    ticks.extend([21500,22200,22410,22500,22800,23100])
    if scene=='disintegrate': ticks.extend(range(22002,22200,3))
    ticks.sort()
    (out/f'{ticks[-1]}.bin').unlink(missing_ok=True)
for tick in ticks:
    script=[f'screenshot {tick}.png']
    if (scene=='upcom' and tick in (20300,20400,20500,20600,20700)) or (scene in ('transfer','disintegrate') and tick in clicks and tick>16000):
        # Move first, then click once the hand has tracked the pointer.
        x,y=clicks[tick]
        (out/f'move{tick}.ini').write_text(f'w $1792e {x>>8} {x&255} 0 {y}\n')
        commands.append(f'b VBL = {tick-25} :once :trace :file move{tick}.ini')
    if tick==6200:
        # Put the pointer on English before sending a button event.
        script+=['w $17930 $00 $64','b pc = $1697c :trace :file rng.ini',
                 'b pc = $169b6 :trace :file rng.ini']
        if scene=='portrait':
            script[-1]='b pc = $169b6 :once :trace :file buggol.ini'
        if scene in ('voice','transfer','disintegrate','upcom'):
            script[-1]='b pc = $169b6 :once :trace :file migrax.ini'
    if tick==9300 and scene in ('steering','probe-loss'):
        script+=['b pc = $1bc7a :once :trace :file terrain.ini',
                 'b pc = $1bd4e :once :trace :file guard.ini',
                 'b pc = $1be6a :once :trace :file manual.ini']
    if tick==9300:
        script+=['savebin world.bin $0 $100000','d $16000-$1d000']
        if scene!='reference':
            pointer='$fc $00 $24' if scene=='scanner' else '$bc $00 $10'
            if scene=='restore':
                pointer='$40 $00 $24'
                script.append('b pc = $18326 :once :trace :file restore.ini')
            if scene=='save':
                pointer='$40 $00 $24'
                script+=['b pc = $18330 :once :trace :file choose-save.ini',
                         'b pc = $1843c :once :trace :file state.ini']
            script.append('w $1792e $00 '+pointer)
        if scene in ('contact','voice','portrait','transfer','disintegrate','upcom'):
            script.append('b pc = $1bf6e :once :trace :file finish.ini')
        if scene=='portrait':
            script.append('b pc = $18dd0 :once :trace :file actor.ini')
        if scene=='voice':
            script.append('b pc = $1937c :once :trace :file voice.ini')
    # First click leaves the orbital display, second selects the disk button.
    # Revisit runs the flight loop again, starting below the descent.
    if scene=="transfer" and tick==22000:
        script.append("b pc = $1bf6e :once :trace :file finish.ini")
    if tick in (9600,10200) and scene in ('save','restore'):
        script.append('w $1792c $00 $02 $00 $40 $00 $24')
    if scene=='arm' and tick>=9400:
        script.append(f'savebin {tick}.bin $0 $100000')
        if tick==9400: script.append('w $1792e 0 160 0 188')
        if tick==9500: script.append('w $1792e 0 160 0 50')
        if tick==9510: script.append('w $1792c 2 0')
        if tick==9522: script.append('w $1792c 0 0')
        if tick==9550: script.append('w $1792e 0 64 0 36')
        if tick==9600: script.append('w $1792c 0 2')
        if tick==9700: script.append('w $1792e 0 126 0 16')
        if tick==10000: script.append('w $1792c 0 2')
        if tick==10400: script.append('w $1792e 0 160 0 199')
        if tick==10500: script.append('w $1792c 2 0')
        if tick==10520: script.append('w $1792c 0 0')
    elif scene in ('bridge','destroy') and tick>=9600:
        script.append(f'savebin {tick}.bin $0 $100000')
        if tick==9600: script.append('w $1792c $00 $02 $00 '+('$40 $00 $24' if scene=='bridge' else '$e0 $00 $18'))
        if tick==10000 and scene=='bridge': script.append('w $1792c $00 $02 $00 $7e $00 $10')
    elif tick in (11000,13000):
        script.append(f'savebin {tick}.bin $0 $100000')
    elif tick==10000:
        script.append('savebin 10000.bin $0 $100000')
    if scene in ('transfer','disintegrate','upcom'):
        if tick>13000: script.append(f'savebin {tick}.bin $0 $100000')
        if tick in clicks:
            x,y=clicks[tick]
            held=2 if tick==20200 else 0
            script.append(f'w $1792c {held} 2 {x>>8} {x&255} 0 {y}')
        if tick==20210: script.append('w $1792c 0 0')
    (out/f'{tick}.ini').write_text('\n'.join(script)+'\n')
    commands.append(f'b VBL = {tick} :once :trace :file {tick}.ini')
    (out/f'{tick}.png').unlink(missing_ok=True)
    if scene in ('arm','transfer','disintegrate'):
        (out/f'{tick}.bin').unlink(missing_ok=True)
# Install only the next VBL breakpoint. Testing dozens of future frame
# numbers at every instruction dramatically slows dense animation traces.
if scene in ('arm','transfer','disintegrate'):
    for current,following in zip(commands,commands[1:]):
        with (out/current.split()[-1]).open('a') as f:
            print(following,file=f)
    commands=commands[:1]
(out/'boot.ini').write_text('\n'.join(commands)+'\n')
(out/'world.bin').unlink(missing_ok=True)
fifo=out/'events'
if fifo.is_fifo():
    fifo.unlink()
rom=os.environ.get('TOS_IMAGE','/opt/homebrew/share/hatari/tos.img')
args=['hatari','--tos',rom,'--disk-a','auto.stx','--protect-floppy','on',
      '--machine','st','--memsize','1','--monitor','rgb','--sound','off',
      '--fast-forward','on','--confirm-quit','off','--parse','boot.ini',
      '--cmd-fifo','events','--run-vbls',str(ticks[-1]+100)]
env=dict(os.environ,SDL_VIDEODRIVER='dummy',SDL_AUDIODRIVER='dummy')
with (out/'trace.log').open('w') as log:
    proc=subprocess.Popen(args,cwd=out,env=env,stdout=log,stderr=log)
    try:
        for tick,event in events:
            deadline=time.monotonic()+45
            while not (out/f'{tick}.png').exists():
                if proc.poll() is not None or time.monotonic()>deadline:
                    raise RuntimeError(f'Capture failed, see {out}/trace.log')
                time.sleep(.01)
            fd=os.open(fifo,os.O_WRONLY|os.O_NONBLOCK)
            os.write(fd,f'hatari-event {event}\n'.encode())
            os.close(fd)
        result='world.bin' if scene=='reference' else '10000.bin'
        if scene in ('contact','voice','portrait','transfer','disintegrate','upcom'): result='13000.bin'
        if scene in ('transfer','disintegrate'): result=f'{ticks[-1]}.bin'
        if scene=='upcom': result='20900.bin'
        if scene=='arm': result='10600.bin'
        if scene=='restore': result='11000.bin'
        if scene=='save': result='original.cpt'
        if proc.wait(timeout=90) or not (out/result).exists():
            raise RuntimeError('No RAM capture')
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
        if fifo.is_fifo():
            fifo.unlink()

if scene=='arm':
    def arm_word(tick,address):
        return struct.unpack_from('>H',(out/f'{tick}.bin').read_bytes(),address)[0]
    if arm_word(9450,0x17930)!=109 or arm_word(10400,0x17940)!=38 or arm_word(10400,0x17942)!=188:
        raise RuntimeError('Unexpected orbit or map reach')
    for tick in range(9510,9523):
        ram=(out/f'{tick}.bin').read_bytes()
        phase=struct.unpack_from('>H',ram,0x17944)[0]
        height=struct.unpack_from('>H',ram,0x17932)[0]
        colors=[]
        for v in struct.unpack_from('>16H',ram,0x17fb8):
            r,g,b=[((v>>shift)&7)*255//7 for shift in (8,4,0)]
            colors.append(0xff000000|(r<<16)|(g<<8)|b)
        checksum=0
        for y in range(200-height,200):
            for x in (160,176):
                planes=struct.unpack_from('>4H',ram,0x78000+y*160+x//2)
                for bit in range(15,-1,-1):
                    index=sum(((p>>bit)&1)<<i for i,p in enumerate(planes))
                    checksum=(checksum*31+colors[index])&0xffffffff
        print(f'VBL {tick} arm height {height}, phase {phase:04x}, pixels {checksum:08x}')

def projection_hash(data):
    checksum=0
    for low,high in struct.iter_unpack('>2H',data):
        for bit in range(15,-1,-1):
            pixel=((low>>bit)&1)+2*((high>>bit)&1)
            checksum=(checksum*31+pixel)&0xffffffff
    return checksum

if scene=='probe-loss':
    log=(out/'trace.log').read_text(errors='replace')
    noise=projection_hash((out/'lost.bin').read_bytes())
    print(f'Last probe loss frame {noise:08x}')
    if log.count("Reading debugger commands from 'lost.ini'")!=10 or noise!=0x56310c4c:
        raise RuntimeError('Unexpected probe loss frames')

if scene=='steering':
    for tick in frames:
        print(f'Projection {tick}: {projection_hash((out/f"projection{tick}.bin").read_bytes()):08x}')
    ram=(out/'manual.bin').read_bytes()
    terrain=0
    for byte in ram[0x70400:0x74400]:
        terrain=(terrain*31+byte)&0xffffffff
    log=(out/'trace.log').read_text(errors='replace')
    steps=log.split("Reading debugger commands from 'steering.ini'")[1:121]
    checksum=0
    for step in steps:
        def row(address):
            match=re.search(f'^{address:08X}: ([0-9a-fA-F ]+)',step,re.M)
            if not match:
                raise RuntimeError(f'Missing flight state at {address:x}')
            return bytes.fromhex(match[1].split('  ')[0])
        lives,front,_,distance,_,speed,hi,lo=struct.unpack('>8H',row(0x1c2b0))
        altitude=struct.unpack_from('>H',row(0x1c2c0),12)[0]
        progress=struct.unpack_from('>H',row(0x1c720))[0]
        alarm,warning=struct.unpack('>2H',row(0x1bc0e))
        for n in (7-(lives>>8),(front//4)%16,distance,speed,hi,lo,altitude,progress,alarm,warning):
            checksum=(checksum*31+n)&0xffffffff
    print(f'Terrain {terrain:08x}, {len(steps)} manual steps {checksum:08x}')
    if (terrain,len(steps),checksum)!=(0x6ec081b2,120,0x3b5b1480):
        raise RuntimeError('Unexpected flight trace')

if scene in ('transfer','disintegrate'):
    expected={21500:(0xffff,32,0x21e)}
    if scene=='transfer':
        expected.update({23100:(0xffff,32,1),23410:(32,0xffff,1),25000:(32,0xffff,0)})
    else:
        expected[23100]=(0xffff,0xffff,0x21c)
    for tick,state in expected.items():
        ram=(out/f'{tick}.bin').read_bytes()
        observed=tuple(struct.unpack_from('>H',ram,a)[0] for a in (0x16b4c,0x16b50,0x17e02))
        if observed!=state:
            raise RuntimeError(f'Unexpected resident, passenger or controls at {tick}: {observed}')
    print(f'{scene} passenger and controls verified')
if scene=='restore':
    memory=(out/'11000.bin').read_bytes()
    saved=(out/'native.cpt').read_bytes()
    if "Reading debugger commands from 'restore.ini'" not in (out/'trace.log').read_text():
        raise RuntimeError('Save button was not activated')
    for start,addr,size in [(0x1c,0x62b30,256),(0x1b8,0x16b4a,2),
                            (0x1be,0x16b50,258),(0x4c6,0x16e58,2)]:
        if memory[addr:addr+size]!=saved[start:start+size]:
            raise RuntimeError(f'Restored state differs at block {addr:x}')
    print('Restored story, position, passenger, sites and first encounter match')

if scene=='voice':
    log=(out/'trace.log').read_text()
    raw=re.findall(r"Reading debugger commands from 'sample.ini'.*?\n> e d0\n=.*?\$(\w+) ",log)
    samples=bytes(int(v,16)&255 for v in raw)
    vx=(root/'data/BLOOD_VX').read_bytes()
    expected=bytes(x&252 for x in (vx[0x1c11:0x2011]+vx[0x91f2:0x95f2][::-1])*3)
    if samples!=expected:
        raise RuntimeError(f'MIGRAX voice mismatch ({len(samples)} samples)')
    print(f'MIGRAX matched {len(samples)} PSG lookup indices')

if scene=='portrait':
    log=(out/'trace.log').read_text().split('> screenshot 13000.png')[0]
    cursors=re.findall(r"Reading debugger commands from 'cursor.ini'.*?\n> e a5\n=.*?\$(\w+) ",log)
    if not cursors:
        raise RuntimeError('No BUGGOL animation commands captured')
    print(f'BUGGOL at VBL 13000: {len(cursors)-1} updates after setup, cursor ${cursors[-1]}')
    # The first command sets up the list. Each subsequent update paints
    # one part or advances through the terminator.
    frame=len(cursors)-1
    native=subprocess.check_output([root / 'build' / 'blood','--portrait',root/'data'],
                                   input=f'1 {frame} 0\n'.encode())
    ram=(out/'13000.bin').read_bytes()
    palette=[]
    for v in struct.unpack_from('>8H',ram,0x70000):
        rgb=[((v>>shift)&7)*255//7 for shift in (8,4,0)]
        palette.append(0xff000000|(rgb[0]<<16)|(rgb[1]<<8)|rgb[2])
    covered=0
    for i,c in enumerate(struct.unpack('=64000I',native)):
        if not c: continue
        planes=struct.unpack_from('>4H',ram,0x78000+i//16*8)
        k=sum(((p>>(15-i%16))&1)<<j for j,p in enumerate(planes))
        if k>=8 or palette[k]!=c:
            raise RuntimeError(f'BUGGOL differs at {i%320},{i//320}')
        covered+=1
    if not covered:
        raise RuntimeError('Empty native portrait')
    print(f'BUGGOL matched {covered} covered pixels')

if scene=='upcom':
    # Compare against the same panel rectangle exercised by upcom_test.
    # XBIOS Random can choose a different opening, even for resident 8.
    for tick in range(13000,16601,600):
        ram=(out/f'{tick}.bin').read_bytes()
        record=struct.unpack_from('>I',ram,0x197ca)[0]-0x61400
        print(f'VBL {tick} record {record:04x} slots {ram[0x18fee:0x18ff6].hex()}')
    for tick in (13000,20800):
        ram=(out/f'{tick}.bin').read_bytes()
        palette=[]
        for v in struct.unpack_from('>16H',ram,0x18058):
            r,g,b=[((v>>shift)&7)*255//7 for shift in (8,4,0)]
            palette.append(0xff000000|(r<<16)|(g<<8)|b)
        checksum=0
        for offset in range(106*160,32000,8):
            planes=struct.unpack_from('>4H',ram,0x78000+offset)
            for bit in range(15,-1,-1):
                index=sum(((p>>bit)&1)<<i for i,p in enumerate(planes))
                checksum=(checksum*31+palette[index])&0xffffffff
        print(f'VBL {tick} UPCOM {checksum:08x}, cursor and phrase {ram[0x18fdc:0x18fe6].hex()}')
