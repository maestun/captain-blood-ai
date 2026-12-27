"""Reproduce the Pocketsoft 1 MiB reference run. No native runtime dependency."""
import argparse
import os
import re
import struct
from pathlib import Path
import subprocess
import time
from hatari_reference import auto_disk, flight_packets, verify_landing

root = Path(__file__).resolve().parents[1]
encounters=('sinox','sinox-return','duplicate','tromps')
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--scene', choices=['landing','title','terrain','arm','bridge','destroy','reference',*encounters,'scanner','flight','steering','probe-loss','probe-audio','contact','voice','portrait','transfer','disintegrate','upcom','save','restore'], default='reference')
parser.add_argument('--state',type=Path,help='4096-byte CPT for the restore scene')
parser.add_argument('--position',choices=['1e65','1ac4','432d','397e','7095','616f','360f'],default='1e65',
                    help='packed planet coordinate for landing replay')
args=parser.parse_args()
scene=args.scene
out = root / 'build' / (scene+'-'+args.position if scene=='landing' else scene)
out.mkdir(parents=True, exist_ok=True)
auto_disk(root, out)
(out/'rng.ini').write_text('e d0\n')
commands=[]
ticks=[3110,6200,6350,9300]
events=[(3110,'keypress 57'),(6350,'doubleclick')]
if scene=='title':
    # No key or button events. Record the original title cue and the
    # actual shifter changes, rather than estimating from screenshots.
    ticks=[1000,2000,3600,5100,6700]
    events=[]
    (out/'panel.ini').write_text('e VBL\nm b $1658a-$1658e\n')
    (out/'start.ini').write_text('e VBL\n')
elif scene!='reference':
    ticks.extend([9600,10000])
    if scene not in ('save','restore','arm','bridge','destroy'): events.append((9600,'doubleclick'))
    (out/'10000.bin').unlink(missing_ok=True)
if scene=='terrain':
    # Exercise all four subdivision levels and both signs of each warp.
    positions=(0x1522,0x1523,0x1526,0x1530,0x1544,0x154c,0x29ba)
    events=events[:2]
    ticks.extend([11000,13000])
    for i,pos in enumerate(positions):
        (out/f'planet{i}.ini').write_text(
            f'w $16b4a {pos>>8} {pos&255}\nb pc = $1b3e8 :once :trace :file grid{i}.ini\n')
        grid=f'savebin grid{i}.bin $70000 $4000\n'
        if i+1<len(positions):
            grid+=f'b pc = $1b1ec :once :trace :file planet{i+1}.ini\nr pc=$1b1ec\n'
        (out/f'grid{i}.ini').write_text(grid)
        (out/f'grid{i}.bin').unlink(missing_ok=True)
if scene=='landing':
    ticks.extend([13000,15500])
    # Supply IKBD packets, leaving the collision, steering and final bend
    # counters entirely under the original flight routine's control.
    position=int(args.position,16)
    guarded=args.position not in ('1e65','432d')
    for section in (root/'tools/flight_inputs.txt').read_text().split('0 0 0\n'):
        header,*moves=section.splitlines()
        coordinate,count,*expected=header.split()
        if coordinate==args.position:
            break
    count=int(count)
    expected=tuple(int(h,16) for h in expected)
    changes={t:(x,y) for t,x,y in (map(int,row.split()) for row in moves)}
    (out/'terrain.ini').write_text(f'w $1ac44 0 0 {position>>8} {position&255}\n')
    (out/'guard.ini').write_text(f'w $16b4e 0 {16 if guarded else 0}\n')
    (out/'manual.ini').write_text('b pc = $1799c :once :trace :file input64.ini\n'
        'b pc = $1bf66 :trace :file step.ini\n'
        'b pc = $1bf94 :once :trace :file landed.ini\n')
    (out/'landed.bin').unlink(missing_ok=True)
    (out/'step.ini').write_text('m b $1c2b0-$1c2df\n')
    (out/'sky.ini').write_text('savebin sky.bin $78000 $7d00\n')
    (out/'sky.bin').unlink(missing_ok=True)
    (out/'landed.ini').write_text('e VBL\nsavebin landed.bin $0 $100000\nb pc = $1bf98 :once :trace :file sky.ini\n')
    flight_packets(out, count, changes)
if scene in ('steering','probe-loss'):
    ticks.extend([10500,11000])
    # Pin the flight generator coordinate before $1bc7a. Leave the game
    # world intact. Use the guarded planet threshold and a constant IKBD
    # packet after descent, recording terrain and every manual update.
    (out/'terrain.ini').write_text('w $1ac44 0 0 41 186\n')
    (out/'guard.ini').write_text('w $1c2da 0 160\n')
if scene=='probe-audio':
    # Change only the speed word at the packet handler, once per packet.
    # Restore cruise speed before the forced touchdown used by contact.
    ticks.append(11000)
    (out/'finish.ini').write_text('w $1c736 $ff $ff\n')
    for speed in range(23):
        commands_for_speed=[f'w $1c2ba 0 {speed}']
        if speed<22:
            # Rearm after the write so a new breakpoint cannot fire on the same instruction.
            commands_for_speed.append(f'b pc = $17a7e :once :trace :file next{speed}.ini')
            (out/f'next{speed}.ini').write_text(f'b pc = $1799c :once :trace :file speed{speed+1}.ini\n')
        (out/f'speed{speed}.ini').write_text('\n'.join(commands_for_speed)+'\n')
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
if scene in ('contact','voice','portrait','transfer','disintegrate','upcom',*encounters):
    # Research shortcut: signal the end of the canyon to the original
    # flight loop. All contact selection and dialogue run in the ST game.
    (out/'finish.ini').write_text('w $1c736 $ff $ff\n')
    ticks.extend([11000,13000])
    if scene in encounters: ticks.append(15000)
    for tick in (11000,13000):
        (out/f'{tick}.bin').unlink(missing_ok=True)
if scene in encounters:
    # Isolate a late encounter after the shared forced landing. The original
    # sets the session bits, finds the bank and decodes each continuation.
    if scene=='sinox':
        # Second SINOX, code already accepted (603), first SINOX alive (280).
        setup=['w $16b4c 0 148','w $62b7b 8']
        (out/'alert.ini').write_text('w $62b30 $84\n')
        setup.append('b pc = $1987a :once :trace :file alert.ini')
    elif scene=='sinox-return':
        # First SINOX with bit 600 and code 603. Clear 103 and set 420
        # to take the less common $4a31 branch instead of $4a10.
        # Set the four Antennas away from home (302, 307, 312, 317 clear).
        setup=['w $16b4c 0 144','w $62b7b 9','w $62b3c $70','w $62b64 $1f',
               'w $62b55 $bf $d6 $5a']
    elif scene=='tromps':
        setup=['w $16b4c 0 192','b pc = $1987a :once :trace :file alert.ini',
               'b pc = $1982a && a5 = $66249 :trace :file raw.ini',
               'b pc = $19b40 && a5 = $66249 :trace :file skip.ini',
               'b pc = $19a60 && a5 = $66249 :trace :file match.ini']
        (out/'alert.ini').write_text('w $62b30 2\n')
        (out/'raw.ini').write_text('e a5\n')
        (out/'skip.ini').write_text('e a5\n')
        (out/'match.ini').write_text('e a5\n')
    else:
        # After boarding and disintegrating #1-3, their alive and home
        # bits are clear. #1 granted bit 990. #4 is still at home.
        setup=['w $16b4c 0 252','w $62b62 $5a $eb $0f','w $62bab $40']
    setup+=['savebin before.bin $16b52 $100',
            'b pc = $195ec :trace :file reply.ini',
            'b pc = $195ec && ($197de).b = 1 :trace :file continue.ini']
    if scene!='sinox':
        # Re-enter the original session initializer after the opening call
        # returns. Retain the story table and both position words per site.
        setup.append('b pc = $18dfc :once :trace :file return.ini')
        revisit=['savebin first.bin $62b30 $100']
        if scene=='duplicate':
            # Simulate pickup and disintegration of #4, then visit slot #1.
            revisit+=['w $62b63 $6b $0d','w $16b4c 0 240']
        if scene=='tromps':
            revisit.append('b pc = $1987a :once :trace :file alert-on.ini')
            (out/'alert-on.ini').write_text('w $62b30 $82\n')
        (out/'return.ini').write_text('\n'.join(revisit+['r pc=$18c3e'])+'\n')
        (out/'first.bin').unlink(missing_ok=True)
    (out/'encounter.ini').write_text('\n'.join(setup)+'\n')
    (out/'reply.ini').write_text('m b $197ca-$197ce\nm b $19800-$19810\n'
        'savebin flags.bin $62b30 $100\nsavebin after.bin $16b52 $100\n')
    # Advance via the transmitter continuation path without waiting for speech.
    (out/'continue.ini').write_text('r pc=$195d4\n')
    for name in ('before.bin','flags.bin','after.bin'):
        (out/name).unlink(missing_ok=True)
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
    if scene=='title' and tick==1000:
        script+=['b pc = $167be :once :trace :file start.ini',
                 'b pc = $16606 :trace :file panel.ini']
    if scene=='terrain' and tick==6200:
        script.append('b pc = $1b1ec :once :trace :file planet0.ini')
    if tick==6200:
        # Put the pointer on English before sending a button event.
        script+=['w $17930 $00 $64','b pc = $1697c :trace :file rng.ini',
                 'b pc = $169b6 :trace :file rng.ini']
        if scene=='portrait':
            script[-1]='b pc = $169b6 :once :trace :file buggol.ini'
        if scene in ('voice','transfer','disintegrate','upcom'):
            script[-1]='b pc = $169b6 :once :trace :file migrax.ini'
    if tick==9300 and scene in ('steering','probe-loss','probe-audio'):
        # Log the IKBD channel writes and the separate mixer/envelope programs.
        (out/'probe-psg.ini').write_text('e VBL\nm b $17a82-$17a8e\nm b $1c2ba-$1c2bc\n')
        (out/'mixer.ini').write_text('e VBL\ne a0\n')
        script+=['b pc = $17a74 :trace :file probe-psg.ini',
                 'b pc = $171ce :trace :file mixer.ini']
        if scene=='probe-audio':
            script+=['b pc = $1799c :once :trace :file speed0.ini',
                     'b pc = $1bf6e :once :trace :file finish.ini']
    if tick==9300 and scene in ('steering','probe-loss','landing'):
        script+=['b pc = $1bc7a :once :trace :file terrain.ini',
                 'b pc = $1bd36 :once :trace :file guard.ini' if scene=='landing' else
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
        if scene in ('contact','voice','portrait','transfer','disintegrate','upcom',*encounters):
            script.append('b pc = $1bf6e :once :trace :file finish.ini')
        if scene in encounters:
            script.append('b pc = $18c3e :once :trace :file encounter.ini')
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
        if scene in ('contact','voice','portrait','transfer','disintegrate','upcom',*encounters): result='13000.bin'
        if scene in ('transfer','disintegrate'): result=f'{ticks[-1]}.bin'
        if scene=='upcom': result='20900.bin'
        if scene=='title': result='6700.png'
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

if scene=='landing':
    verify_landing(out, coordinate, count, expected,
                   (out/'trace.log').read_text(errors='replace'))

if scene=='terrain':
    expected=(0x6e7ba65e,0xd589d43b,0x17b503d5,0xf43f8aee,0x369ebc31,0xd6a6d6d7,0x64d53d7d)
    for i,pos in enumerate(positions):
        grid=(out/f'grid{i}.bin').read_bytes()
        h=0
        for b in grid:
            h=(31*h+b)&0xffffffff
        if len(grid)!=16384 or h!=expected[i]:
            raise RuntimeError(f'Terrain mismatch at {pos:04x}: {h:08x}')
    print('All seven terrain grids matched')
if scene=='title':
    trace=(out/'trace.log').read_text(errors='replace')
    panels=[int.from_bytes(bytes.fromhex(row),'big') for row in
            re.findall(r'^0001658A: ((?:[0-9a-fA-F]{2} ){4})',trace,re.M)]
    times=[int(t) for t in re.findall(
        r"Reading debugger commands from 'panel.ini'.*\n> e VBL\n.*?#(\d+)",trace)]
    if (panels[-3:]!=[0x70300,0x78000,0x70300] or len(times)<3 or
            any(abs(b-a-1534)>1 for a,b in zip(times[-3:],times[-2:]))):
        raise RuntimeError(f'Title panels {panels}, refreshes {times}')
    print('Title changes at', times)

if scene in encounters:
    # Each selected pointer is relative to the dictionary loaded at $61400.
    # These replies have no hidden tokens or dynamic hour substitution.
    expected={
        'sinox': [(8,0xc072c750)],
        'sinox-return': [(33,0xee9e1dae),(24,0x7cafe6f3)],
        'duplicate': [(10,0x25bacd4f),(16,0xc0394a13)],
        'tromps': [(3,0xaeb50f54),(4,0x47c9120a)]
    }
    log=(out/'trace.log').read_text(errors='replace')
    visits=log.split("Reading debugger commands from 'return.ini'")
    dictionary=(root/'data/BLOOD.DIK').read_bytes()
    results=[]
    for visit in visits:
        checksum=0
        offsets=[]
        for pointer,buffer in re.findall(r'^000197CA: ([0-9a-fA-F ]+).*?^00019800: ([0-9a-fA-F ]+)',visit,re.M|re.S):
            offset=int.from_bytes(bytes.fromhex(pointer.split('  ')[0]),'big')-0x61400
            reply=bytes.fromhex(buffer.split('  ')[0])
            if not reply[0]:
                continue
            size=dictionary[offset]&31
            if reply[:size]!=dictionary[offset+2:offset+2+size] or reply[size]:
                raise RuntimeError(f'Unexpected reply at {offset:04x}')
            offsets.append(offset)
            checksum=(checksum*31+offset)&0xffffffff
            for value in reply[:size]:
                checksum=(checksum*31+value)&0xffffffff
        results.append((len(offsets),checksum))
        print(f'{scene} visit {len(results)} {checksum:08x}',*(f'{x:04x}' for x in offsets))
    if results!=expected[scene]:
        raise RuntimeError(f'Unexpected {scene} dialogue sequence')
    if (out/'before.bin').read_bytes()!=(out/'after.bin').read_bytes():
        raise RuntimeError('Site coordinates changed during dialogue')
    flags=(out/'flags.bin').read_bytes()
    if scene=='duplicate':
        fourth=(out/'first.bin').read_bytes()
        if fourth[50:53]!=bytes.fromhex('5f eb 0f') or not fourth[124]&64 or not flags[0]&64:
            raise RuntimeError('Duplicate #5 restoration or boarding failed')
    if scene=='sinox-return':
        first=(out/'first.bin').read_bytes()
        if not (first[75]&flags[75]&4 and flags[0]&64):
            raise RuntimeError('SINOX bit 602 or boarding flag missing')
    if scene=='tromps':
        def hits(visit,name):
            return visit.count(f"Reading debugger commands from '{name}.ini'")
        if hits(visits[0],'skip')!=1 or hits(visits[1],'raw') or hits(log,'match'):
            raise RuntimeError('Unexpected traversal of malformed TROMPS line')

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

if scene in ('steering','probe-loss','probe-audio'):
    log=(out/'trace.log').read_text(errors='replace')
    mixers=[int(value,16) for value in re.findall(
        r"Reading debugger commands from 'mixer.ini'.*?> e a0\n[^\n]*?\$([0-9a-fA-F]+)",log,re.S)]
    last=0x1bc16 if scene=='steering' else 0x171de
    expected=[0x1bc16,0x1bc3a,last]
    if scene=='probe-audio':
        expected=[0x1bc16,0x1bc16]
        mixers=[m for m in mixers if m==0x1bc16]
    if mixers[-len(expected):]!=expected:
        raise RuntimeError(f'Unexpected flight mixer sequence {mixers}')
    packets=re.findall(r'^00017A82: ([0-9a-fA-F ]+).*?^0001C2BA: ([0-9a-fA-F ]+)',log,re.M|re.S)
    speeds=set()
    for i,(raw,velocity) in enumerate(packets):
        speed=int.from_bytes(bytes.fromhex(velocity.split('  ')[0]),'big')
        speeds.add(speed)
        registers=bytes.fromhex(raw.split('  ')[0])
        if registers!=bytes([8,min(speed,7),6,255-speed,9,registers[5],3,0,2,44,255,255]):
            raise RuntimeError(f'Unexpected PSG packet {i} at speed {speed}')
        if registers[5] not in (0,8) or (scene!='probe-audio' and i<32 and registers[5]!=(8 if i%2==0 else 0)):
            raise RuntimeError(f'Unexpected detection pulse at packet {i}')
    expected_speeds={'steering':{0,22},'probe-loss':{22},'probe-audio':set(range(23))}
    if len(packets)<32 or speeds!=expected_speeds[scene]:
        raise RuntimeError(f'Unexpected probe speeds {speeds}')
    print(f'Probe PSG verified {len(packets)} packets and {len(speeds)} speeds')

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
