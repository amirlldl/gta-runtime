"""Public GitHub -> one source file + Git revision/log for Astra. No checkout or execution."""
import argparse, http.server, ipaddress, os, re, struct, subprocess, sys
from pathlib import Path
from urllib.parse import urlsplit

RX = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,38}/[A-Za-z0-9][A-Za-z0-9_.-]{0,30}")
SUFFIX = {'.c':'c','.sh':'s','.lua':'l'}
CACHE = Path(__file__).resolve().parent / "mirror"

def git(*args):
    env = dict(os.environ, GIT_TERMINAL_PROMPT='0', GIT_CONFIG_NOSYSTEM='1',
               GIT_CONFIG_GLOBAL=os.devnull, GIT_ALLOW_PROTOCOL='https')
    return subprocess.check_output(['git','-c','credential.helper=','-c','http.followRedirects=false',
        '-c','core.hooksPath='+os.devnull,*map(str,args)],env=env,timeout=120)

def checksum(data):
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xffffffff
    return h

def make(repo, entry, rev, history, data):
    if not RX.fullmatch(repo) or not re.fullmatch('[a-f0-9]{40}',rev):
        raise ValueError('Bad repo or revision')
    if not 0 < len(data) <= 65536 or any(c not in (9,10,13) and not 32<=c<127 for c in data):
        raise ValueError('Choose an ASCII source of 1..65536 bytes')
    kind=SUFFIX[Path(entry).suffix.lower()]
    header=bytearray(800)
    header[:8]=b'ASTRAP04'
    header[8]=ord(kind)
    struct.pack_into('<I',header,12,len(data))
    for pos,n,s in [(16,32,repo.split('/')[1]),(48,96,repo),(144,96,entry),(240,41,rev),(281,490,history)]:
        b=s.encode('ascii','replace')
        if len(b)>=n: raise ValueError('Metadata too long')
        header[pos:pos+len(b)]=b
    struct.pack_into('<I',header,772,checksum(data))
    return bytes(header)+data

def export(repo,entry,root):
    rev=git('-C',root,'rev-parse','HEAD').decode().strip()
    log=git('-C',root,'log','-6','--format=%h %s').decode('utf8','replace')
    history=''.join(''.join(c if ' '<=c<='~' else '?' for c in s[:78])+'\n' for s in log.splitlines()[:6])
    listing=git('-C',root,'ls-tree','-r','-z','--long',rev).split(b'\0')
    files={}
    for line in listing:
        if not line: continue
        meta, name=line.split(b'\t',1)
        mode,typ,oid,size=meta.split()
        name=name.decode('utf8','replace')
        if mode in (b'100644',b'100755') and Path(name).suffix.lower() in SUFFIX and int(size)<=65536:
            files[name]=oid.decode()
    if entry is None and len(files)==1: entry=next(iter(files))
    if entry not in files: raise ValueError('Specify one entry: '+repr(list(files)[:30]))
    data=git('-C',root,'cat-file','blob',files[entry])
    pack=make(repo,entry,rev,history,data)
    dest=CACHE/'packs'/(repo+'.apkg')
    dest.parent.mkdir(parents=True,exist_ok=True)
    tmp=dest.with_suffix('.tmp')
    tmp.write_bytes(pack)
    tmp.replace(dest)
    print(repo,entry,rev,len(data),'bytes')

def add(repo,entry):
    repo=repo.removeprefix('https://github.com/').removesuffix('.git')
    if not RX.fullmatch(repo): raise ValueError('Expected owner/repo')
    root=CACHE/'repos'/(repo+'.git')
    url='https://github.com/'+repo+'.git'
    if not root.exists():
        root.parent.mkdir(parents=True,exist_ok=True)
        git('clone','--bare','--depth=6','--single-branch','--no-tags',url,root)
    else:
        git('-C',root,'fetch','--depth=6','--no-tags',url,'HEAD')
        git('-C',root,'update-ref','HEAD','FETCH_HEAD')
    export(repo,entry,root)

class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version='HTTP/1.0'
    def do_GET(self):
        path=urlsplit(self.path).path
        if not path.startswith('/git/') or not RX.fullmatch(path[5:]):
            return self.send_error(404)
        file=CACHE/'packs'/(path[5:]+'.apkg')
        if not file.is_file(): return self.send_error(404)
        data=file.read_bytes()
        self.send_response(200)
        self.send_header('Content-Length',str(len(data)))
        self.send_header('Content-Type','application/octet-stream')
        self.end_headers()
        self.wfile.write(data)

BANK,STRIDE,COUNT,META=2097152,66560,24,65664
RECORD_END=16+COUNT*STRIDE
def decode(raw,index):
    if len(raw)!=BANK: raise ValueError('Wrong container size')
    for s in range(4096):
        label=struct.pack('<8sII',b'ASTRA04!',0x15a871d3,4096*index+s)
        if raw[s*512:s*512+16]!=label: raise ValueError('Bad Astra marker')
    buf=bytearray(b''.join(raw[p+16:p+512] for p in range(0,BANK,512)))
    generation,stored=struct.unpack_from('<QI',buf)
    struct.pack_into('<I',buf,8,0)
    if generation==0:
        if any(buf): raise ValueError('Invalid empty bank')
    elif checksum(buf[:RECORD_END])!=stored: raise ValueError('Bank checksum failed')
    return generation,buf

def write_usb(path,pack):
    if path.name.upper()!='ASTRA4.DAT' or path.is_symlink() or path.stat().st_size!=2*BANK:
        raise ValueError('Choose an existing ASTRA4.DAT from Astra 0.4')
    origin=pack[48:144].split(b'\0')[0]
    name=pack[16:48].split(b'\0')[0]
    if pack[:8]!=b'ASTRAP04' or not RX.fullmatch(origin.decode()) or name!=origin.split(b'/')[1]:
        raise ValueError('Invalid package')
    suffix={99:b'.c',108:b'.lua',115:b'.sh'}[pack[8]]
    data=pack[800:]
    if not 0<len(data)<=65536 or checksum(data)!=struct.unpack_from('<I',pack,772)[0]:
        raise ValueError('Invalid package size or checksum')
    target=b'/home/'+name+suffix
    with path.open('r+b') as f:
        banks=[f.read(BANK),f.read(BANK)]
        decoded=[decode(b,i) for i,b in enumerate(banks)]
        current=int(decoded[1][0]>decoded[0][0])
        gen,buf=decoded[current]
        if gen==0:
            buf[16:21]=b'/home'
            buf[16+96]=1
            buf[16+STRIDE:20+STRIDE]=b'/bin'
            buf[16+STRIDE+96]=1
            for i,filename in enumerate(('hello.elf','prime.c'),2):
                at=16+i*STRIDE
                initial=(Path(__file__).parent/filename).read_bytes()
                if len(initial)>65536: raise ValueError('Invalid template')
                full=b'/bin/hello' if i==2 else b'/home/prime.c'
                buf[at:at+len(full)]=full
                if i==2:
                    buf[at+96]=2
                    struct.pack_into('<I',buf,at+100,len(initial))
                buf[at+112:at+112+len(initial)]=initial
        pos=None
        for off in range(16,RECORD_END,STRIDE):
            file=buf[off:off+96].split(b'\0')[0]
            if not file and pos is None: pos=off
            if file==target:
                old=buf[off+META:off+META+800]
                content=buf[off+112:off+112+65537].split(b'\0')[0]
                if old[:8]!=pack[:8] or old[48:144]!=pack[48:144] or checksum(content)!=struct.unpack_from('<I',old,772)[0]:
                    raise ValueError('Name conflict or local modifications. Back up your file in Astra.')
                pos=off
                break
        if pos is None: raise ValueError('No free slots')
        buf[pos:pos+STRIDE]=bytes(STRIDE)
        buf[pos:pos+len(target)]=target
        buf[pos+112:pos+112+len(data)]=data
        buf[pos+META:pos+META+800]=pack[:800]
        struct.pack_into('<Q',buf,0,gen+1)
        struct.pack_into('<I',buf,8,checksum(buf[:RECORD_END]))
        other=1-current
        dest=bytearray(banks[other])
        for i in range(4096):
            dest[i*512+16:i*512+512]=buf[i*496:i*496+496]
        f.seek(other*BANK)
        f.write(dest)
        f.flush()
        os.fsync(f.fileno())
        f.seek(other*BANK)
        if f.read(BANK)!=dest: raise IOError('Read-back failed. Preserve the previous bank.')
    print('Installed',target.decode(),'generation',gen+1)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    sub=parser.add_subparsers(dest='cmd',required=True)
    a=sub.add_parser('add',aliases=['update'])
    a.add_argument('repository')
    a.add_argument('entry',nargs='?')
    b=sub.add_parser('serve')
    b.add_argument('--bind',type=ipaddress.IPv4Address,default='127.0.0.1')
    b.add_argument('--port',type=int,default=18743)
    sub.add_parser('list')
    u=sub.add_parser('usb')
    u.add_argument('repository')
    u.add_argument('entry')
    u.add_argument('container',type=Path)
    args=parser.parse_args()
    if args.cmd=='serve':
        if not (args.bind.is_private and not args.bind.is_unspecified): parser.error('Use loopback or a private LAN address')
        with http.server.HTTPServer((str(args.bind),args.port),Handler) as server:
            print('Serving only exported packages on',server.server_address,flush=True)
            server.serve_forever()
    elif args.cmd=='list':
        for p in (CACHE/'packs').glob('*/*.apkg'):
            print(p.parent.name+'/'+p.stem)
    else:
        add(args.repository,args.entry)
        if args.cmd=='usb':
            repo=args.repository.removeprefix('https://github.com/').removesuffix('.git')
            write_usb(args.container,(CACHE/'packs'/(repo+'.apkg')).read_bytes())
if __name__=='__main__': main()




