# SPDX-License-Identifier: GPL-3.0-or-later
"""Run the built V28 driver with memory-backed registers, not a real card."""
from pathlib import Path as P
import gzip, mmap, re, struct, subprocess as sp, tempfile, time

if not __debug__:
    raise SystemExit('Run without -O to enable fixture checks')
sym={s[2]:int(s[0],16)&0x1fffffff for l in open('../kernel/System.map') if len(s:=l.split())==3}
raw=bytearray(gzip.decompress(P('../vmlinux.uImage').read_bytes()[64:]))
old=P('../kernel/usr/initramfs_inc_data').read_bytes()
test=P('probe.cpio').read_bytes()
i=sym['__initramfs_start']
assert len(test)<len(old) and raw[i:i+len(old)]==old
raw[i:i+len(old)]=test.ljust(len(old),b'\0')
# Only the test PID1 uses /dev/kmsg to signal the register fixture.
flag=b'fbcon=font:TER16x32'
dtb=sym['__appended_dtb']
mark=raw.index(flag,dtb,dtb+P('../diagnostic.dtb').stat().st_size)
raw[mark:mark+len(flag)]=b'printk.devkmsg=on'.ljust(len(flag))
P('fixture.raw').write_bytes(raw)
log=sym['__log_buf']
base=0x18800000
SND=0xa000
def read(offset,fmt='I'):
    return struct.unpack_from('<'+fmt,ram,base+offset)[0]
def write(offset,val,fmt='I'):
    struct.pack_into('<'+fmt,ram,base+offset,val)
def init(step):
    write(0x50,0 if step==0 else 1<<15)
    write(0x60,(1<<12) if step==0 else 0)
    write(0x1848c,[0,0,0x220000,0x228000,0x8000,0x28000,0x228000][step])
    write(0x184d1,173,'B')
    write(0x184d7,213,'B')
    write(0x64,0 if step<4 else 1<<15)
    write(SND+4,(1<<16) if step==1 else 0)
    write(SND+0x30,0x1234560 if step==2 else 0)
    write(SND+0x3a,0,'H')
def simulate():
    step=-1
    assertions=[]
    t0=time.monotonic()
    begin=tick=None
    done=False
    while time.monotonic()-t0<17:
        now=time.monotonic()
        text=ram[log:log+131072]
        if b'D3 io: BEGIN' in text and not begin:
            begin=now
            print('CPU fixture reached init after',round(begin-t0,3),'s',flush=True)
        if b'D3 io: TICK' in text and not tick:
            tick=now
            period=(tick-begin)/.15 * .002
            print('Guest 2ms =', round(period*1000,3),'ms wall',flush=True)
        if f'D3 io: STEP {step+1}'.encode() in text:
            step+=1
            init(step)
            frames=amp_on=amp_off=0
            stream=bytearray()
            next_tick=None
            recorded=False
        if step>=0:
            assert not (read(0x54)&1<<19), 'L19 high'
            amp=read(0x58)&1<<19
            if amp and not amp_on: amp_on=frames
            if not amp and amp_on and not amp_off: amp_off=frames
            if step>=3 and read(SND+4)&(1<<16):
                if not next_tick:
                    print('DMA',step,'ring',hex(read(SND+0x30)),'cfg',hex(read(SND+0x34)),'clocks',hex(read(0x148)), 'mux',ram[base+0x4a3:base+0x4a6].hex(),flush=True)
                    assert not read(0x64)&1<<15
                    assert (read(0x148)&1023,read(0x148)>>23)==(192,16)
                    assert read(SND+0x50)&3==1 and read(SND+0x92,'B')==48
                    assert read(SND+0x34)&0xffff==384 and read(SND+0x5c,'H')==512
                    next_tick=now+period
                if step>4 and now>=next_tick:
                    rd,wr=read(SND+0x3a,'H'),read(SND+0x38,'H')
                    units=min(24,(wr-rd)%384,384-rd)
                    start=read(SND+0x30)+rd*16
                    stream.extend(ram[start:start+16*units])
                    frames+=units*4
                    write(SND+0x3a,(rd+units)%384,'H')
                    if step==5 and frames>=12288: write(0x50,0)
                    next_tick+=period*units/24 if units else period
            if f'D3 io: RES {step} '.encode() in text and not recorded:
                rec=re.search(b'D3 io: RES %d \\[(.*?)\\]'%step,text)
                if rec:
                    print(step, rec.group(1), 'frames',frames, 'amp frames',amp_on,amp_off, 'ctrl',hex(read(SND+4)), 'gate',hex(read(0x64)),flush=True)
                    recorded=True
                    assert not amp
                    if step<3:
                        assert not frames and not amp_on
                        assert read(SND+4)==((1<<16) if step==1 else 0)
                        assert read(SND+0x30)==(0x1234560 if step==2 else 0)
                    else:
                        assert not read(SND+4)&(1<<16)
                    if step==6: P('samples.raw').write_bytes(stream)
                    assertions.append((rec.group(1),amp_on,amp_off,frames))
        if b'D3 io: DONE' in text:
            done=True
            break
        if b'Kernel panic' in text: break
        time.sleep(.0007)
    assert done,'native driver fixture did not finish'
    assert b'BEGIN access 0 0 uid 1000' in text
    for idx,pair in enumerate(['-1 -1','-1 -1','-1 -1','173 213','-1 -1','173 -1','173 213']):
        assert f'D3 io: ADC {idx} {pair}'.encode() in text,idx
    assert len(assertions)==7
    for i,r in enumerate([b'Unplug headphones',b'Audio busy',b'Audio busy',b'PCM stopped',b'PCM stopped',b'PCM stopped',b'Tone sent']):
        res,on,off,n=assertions[i]
        assert res.startswith(r),(i,res)
        if i<=4: assert not on
        else: assert 9600<=on<12288 and off>=on
    assert n>=60*512
    assert not any(stream[:30*2048]) and not any(stream[60*2048:])
    stereo=list(struct.iter_unpack('<hh',stream))
    assert all(l==r for l,r in stereo)
    assert 4095<=max(abs(l) for l,r in stereo)<=4096
    print('PASS: simulated native ADC, PCM guard, stall, jack, DMA, tone and L19 mute')
with tempfile.TemporaryDirectory(dir='.') as temp:
    backing=temp+'/mmio'
    with open(backing,'w+b') as f:
        f.truncate(400<<20)
        ram=mmap.mmap(f.fileno(),0)
        write(0x70,6<<8)
        write(0x148, (24<<23)|288)
        cmd=['qemu-system-mipsel','-object',f'memory-backend-file,id=ram,size=400M,mem-path={backing},share=on',
             '-machine','mipssim,memory-backend=ram','-cpu','74Kf','-m','400M',
             '-nodefaults','-display','none','-net','none','-no-reboot','-monitor','none','-bios','dummy.rom',
             '-device','loader,file=fixture.raw,addr=0,force-raw=on','-device','loader,addr=0xffffffff80000400,cpu-num=0']
        p=sp.Popen(cmd)
        try: simulate()
        finally:
            p.terminate();p.wait(timeout=10)
            P('io-ring.raw').write_bytes(ram[log:log+131072])
            ram.close()
