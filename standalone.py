"""Build a private single-disc Geek 1.12 in a disposable, prepared Geek checkout."""
from pathlib import Path
import argparse, hashlib, subprocess, sys, struct, re

here = Path(__file__).resolve().parent
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('data', type=Path, help='Your local Astra-SA-AV.iso')
parser.add_argument('--with-doom',action='store_true')
args = parser.parse_args()
out = Path('Astra-Geek-1.12-SA.iso')
if out.exists():
    sys.exit('Output exists. Choose a fresh build directory.')
with args.data.open('rb') as data:
    if hashlib.file_digest(data,'sha256').hexdigest() != '2bf4fa18a08207e6a79280ca52b890dccb621254b41882c74726d0633ebb4228':
        sys.exit('Wrong resource image. Aborting before editing the build tree.')

def insert(file, anchor, extra):
    p=Path(file)
    s=p.read_text(encoding='utf-8')
    if extra in s: return
    if s.count(anchor)!=1: raise ValueError(f'Unexpected Geek source: {file} {anchor}')
    p.write_bytes(s.replace(anchor,anchor+'\n'+extra).encode())

insert('astra.asm','%include "media.inc"','%include "optical.inc"')
insert('astra.asm','\nlinux_data','dvd_data')
insert('astra.asm',"command 'photo',qphoto","command 'gta',qgta\ncommand 'gtatest',qgtatest")
insert('astra.asm',' row qphoto',' row qgta\n row qgtatest')
insert('abi.inc',' syscallcase 608,media_read',' syscallcase 609,optical_read')
insert('tools.inc',"asset mfile13,mbin13,'video9.c'","asset gtaapp,gtacbin,'gta.c'")
insert('tools.inc',"includeapp mbin11,'photo9.c'","includeapp gtacbin,'gta.c'")
insert('shell.inc',"quick qphoto,'photo9.c'","quick qgta,'gta.c gta_sa.exe'\nquick qgtatest,'gta.c check'")
manual=Path('manual.txt')
if 'gtatest|' not in manual.read_text(encoding='utf-8'):
    with manual.open('a',encoding='utf-8') as f:
        f.write('gtatest|Check eight local resources on the boot ISO.|gtatest|gtatest\n')
        f.write('gta|Start experimental PE32 runtime. Enter selects, Space skips, Q exits.|gta|gta\n')

c=(here/'gta.c').read_text(encoding='utf-8')
def numbers(name):
    return [int(i) for i in re.search(name+r'\[\]=\{([0-9,]+)\}',c)[1].split(',')]
old=numbers('start')
sizes=numbers('length')
assert len(old)==len(sizes)==8
base=40982*2048
pos=base
offsets=[]
for size in sizes:
    offsets.append(pos)
    pos=(pos+size+2047)&~2047
c=c.replace(','.join(map(str,old)),','.join(map(str,offsets))).replace('1879093248L',str(pos)+'L')
c=c.replace('Missing SA DVD. Attach Astra-SA-AV.iso as DVD 2 and reboot.', 'Boot media unavailable. Use the complete SA ISO in UEFI mode.')
c=c.replace('SA DVD','embedded SA data')
Path('gta.c').write_bytes(c.encode())
asm=(here/'optical.inc').read_text().replace('secondary DVD','single-disc')
asm=asm.replace(' test r10,2047\n jnz invalid',f' cmp r10,{pos}\n jne invalid\n cmp rdx,{base}\n jb invalid')
Path('optical.inc').write_bytes(asm.encode())
subprocess.run([sys.executable,'build.py','geek']+(['--with-doom'] if args.with_doom else []),check=True)
iso=Path('Astra-Geek-1.12'+('-personal' if args.with_doom else '')+'.iso')
if iso.stat().st_size!=base: raise ValueError('Boot ISO layout changed')
tmp=out.with_suffix('.partial')
with tmp.open('xb') as f, args.data.open('rb') as data:
    head=bytearray(iso.read_bytes())
    p=16*2048
    if head[p+1:p+6]!=b'CD001': raise ValueError('Missing PVD')
    head[p+80:p+88]=struct.pack('<I',pos//2048)+struct.pack('>I',pos//2048)
    f.write(head)
    for start,offset,count in zip(old,offsets,sizes):
        assert f.tell()==offset
        data.seek(start)
        while count:
            block=data.read(min(count,4<<20))
            if not block: raise EOFError
            f.write(block)
            count-=len(block)
        f.write(bytes(-f.tell()%2048))
    assert f.tell()==pos
tmp.rename(out)
print(out,pos)
