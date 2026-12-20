# in-place: ladder AEV records as ps2body.aev_be (2026-12-20) now writes them; dry run unless --write
import sys,struct,glob,re
W=b'\x3f\x80\x00\x00'; write='--write' in sys.argv; tot=0; rooms=[]
for f in sorted(glob.glob(sys.argv[1]+'/st*/r*.das')):
    d=bytearray(open(f,'rb').read()); n_f=0
    for m in re.finditer(b'AEV\0',d):
        i=m.start(); n=struct.unpack_from('<H',d,i+6)[0]
        if d[i+4:i+6]!=b'\x04\x01' or not 0<n<512 or i+0x10+0x9C*n>len(d): continue
        if any(d[i+0x10+0x9C*k+0x35]>21 for k in range(n)): continue
        for k in range(n):
            o=i+0x10+0x9C*k+0x5C
            if d[o-0x5C+0x35]!=16: continue
            if d[o+0xC:o+0x10]!=W: print('skip (no w)',f,k,d[o:o+0x1A].hex()); continue
            new=d[o:o+0xC]+d[o+0x10:o+0x1A]; new+=bytes(0x40-len(new))
            d[o:o+0x40]=new; n_f+=1
            h=struct.unpack_from('b',d,o+0x10)[0]
            if h>=-1 and h<=1: print('BAD height',f,k,h)
    if n_f:
        rooms.append((f.split('/')[-1],n_f)); tot+=n_f
        if write: open(f,'wb').write(d)
print(tot,'ladders in',len(rooms),'rooms', rooms)
