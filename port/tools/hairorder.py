#!/usr/bin/env python3
"""Leon's hair in the drawing order of the PS2 (2026-12-23): the hole in his nape.

The strands are textures with soft edges that also write depth, so their order matters. gemodel._skin_batches groups the
triangles by bone set and strips.skinned joins them, and 637 pairs that cover each other changed places: a strand in front was drawn
first and hid the ones behind it. Here the skin section of that one entry is built again: a triangle waits for all those it
covers, and within that the batches and strips are as long as possible. Same triangles, same size, in place in ge.pak.

usage: hairorder.py [DISC]        (default build/disc_act; after gedup.py, cliptab.py and shadowmesh.py)

Only the hair of em/pl00.drs / .das (also pl08, pl09, pl10) is done. The hair of Ada and Ashley has pairs out of order too,
not looked at on the console. A new conversion of the model with other settings gives another key: it is reported, not guessed."""
import glob
import math
import os
import struct
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from gedup import read_index   # noqa: E402

ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
HAIR = (0x24F1C853, 0xDBA02FD1)


al=lambda n:(n+15)&~15
def tri_area2(p): return (p[1][0]-p[0][0])*(p[2][1]-p[0][1])-(p[2][0]-p[0][0])*(p[1][1]-p[0][1])
def decode(e,o):
    """[(matrices, 3 * (vertex bytes, 0))] in drawing order"""
    nf,nl,un,sp=struct.unpack_from('<4I',e,o); nrm=e[15]&1; out=[]
    for i in range(nf):
        nw,nv,ni,vo,io,po,*m=struct.unpack_from('<6I8H',e,o+16+40*i); st=((nw+1)&~1)+(14 if nrm else 10)
        V=[(e[vo+k*st:vo+k*st+st],0) for k in range(nv)]; q=0; T=[]
        while True:
            w,=struct.unpack_from('<I',e,io); io+=4
            if w>>24==0x0B: break
            n=w&0xffff
            if w>>16&7==4: pass
            if (w>>16&7)==4: T+=[(V[q+k],V[q+k+1],V[q+k+2]) if not k&1 else (V[q+k+1],V[q+k],V[q+k+2]) for k in range(n-2)]
            else: T+=[tuple(V[q+k:q+k+3]) for k in range(0,n,3)]
            q+=n
        out+=[((nw,tuple(m)),t) for t in T]
    return out,nl
def pos(v,nrm): return struct.unpack_from('<3h',v[0],len(v[0])-6)
def ps2_order(e,D):
    """place of every triangle in the entry's plain index list, which is the PS2 order"""
    nv,ni,_=struct.unpack_from('<3I',e,0); col,fr,sm,fl=e[12:16]; nrm=fl&1; vs=(20 if nrm else 16) if col else 14 if nrm else 10; oi=32+al(nv*vs)+al(nv*2); idx=struct.unpack_from('<%dH'%ni,e,oi)
    vb=[e[32+k*vs:36+k*vs]+(e[40+k*vs:32+k*vs+vs-2] if col else e[36+k*vs:32+k*vs+vs]) for k in range(nv)]; pi=struct.unpack_from('<%dH'%nv,e,32+al(nv*vs))
    rot=lambda t:min(t,t[1:]+t[:1],t[2:]+t[:2]); w={}
    for t in range(0,ni,3): w.setdefault(rot(tuple((vb[v],0) for v in idx[t:t+3])),[]).append(t//3)
    return [w[rot(tuple((v[0][((m[0]+1)&~1):],v[1]) for v in t))].pop(0) for m,t in D]
def conflicts(X,N):
    """pairs of triangles that cover each other from at least one direction from which both face the viewer"""
    n=len(X); C=np.zeros((n,n),bool); dirs=[(math.cos(b)*math.sin(a),math.sin(b),math.cos(b)*math.cos(a)) for b in np.radians((-35,-10,15,40)) for a in np.radians(range(0,360,20))]
    S=6.0
    for d in dirs:
        d=np.array(d); u=np.cross((0,1,0),d); u/=np.linalg.norm(u); v=np.cross(d,u); P=np.stack([X@u,X@v],-1)/S; fr=np.nonzero(N@d>0)[0]
        lo=np.floor(P.min((0,1))).astype(int); wh=np.ceil(P.max((0,1))).astype(int)-lo+1; cell={}
        for t in fr:
            p=P[t]-lo; de=tri_area2(p)
            if abs(de)<1e-6: continue
            a,b=np.floor(p.min(0)).astype(int),np.ceil(p.max(0)).astype(int)
            gx,gy=np.meshgrid(np.arange(a[0],b[0]+1)+.5,np.arange(a[1],b[1]+1)+.5)
            w1=((gx-p[0][0])*(p[2][1]-p[0][1])-(p[2][0]-p[0][0])*(gy-p[0][1]))/de; w2=((p[1][0]-p[0][0])*(gy-p[0][1])-(gx-p[0][0])*(p[1][1]-p[0][1]))/de
            k=(w1>=0)&(w2>=0)&(w1+w2<=1)
            for c in zip(gx[k],gy[k]): cell.setdefault(c,[]).append(t)
        for q in {tuple(c) for c in cell.values() if len(c)>1}: C[np.ix_(q,q)]=True
    np.fill_diagonal(C,False); return C
def schedule(mats,O,C,tris):
    n=len(mats); rank=np.argsort(np.argsort(O)); need=[0]*n; nxt=[[] for _ in range(n)]
    for i in range(n):
        for j in np.nonzero(C[i])[0]:
            if rank[j]>rank[i]: nxt[i].append(j); need[j]+=1
    ready={i for i in range(n) if not need[i]}; batches=[]
    def closure(m):                       # how many triangles of m can be drawn in a row
        nd={}; st=[i for i in ready if mats[i]==m]; c=0
        while st:
            i=st.pop(); c+=1
            for j in nxt[i]:
                nd[j]=nd.get(j,0)+1
                if nd[j]==need[j] and mats[j]==m: st.append(j)
        return c
    left={}
    for m in mats: left[m]=left.get(m,0)+1
    while ready:
        ms={mats[i] for i in ready}; m=max(sorted(ms),key=lambda m:(closure(m)==left[m],closure(m)/left[m],closure(m)))
        sts=[]                            # strips; a strip goes on only with a triangle that is ready
        def take(i):
            ready.discard(i); left[m]-=1
            for j in nxt[i]:
                need[j]-=1
                if not need[j]: ready.add(j)
        while True:
            R=[i for i in ready if mats[i]==m]
            if not R: break
            edge={}
            for i in R:
                t=tris[i]
                for a,b,c in((0,1,2),(1,2,0),(2,0,1)): edge.setdefault((t[a],t[b]),[]).append((i,t[c]))
            best=None
            for i in sorted(R,key=lambda i:rank[i]):
                for r in((0,1,2),(1,2,0),(2,0,1)):
                    s=[tris[i][k] for k in r]; g=[i]
                    while True:
                        ed=(s[-1],s[-2]) if len(s)&1 else (s[-2],s[-1]); c=[q for q in edge.get(ed,()) if q[0] not in g]
                        if not c: break
                        g.append(c[0][0]); s.append(c[0][1])
                    if best is None or len(g)>len(best[1]): best=(s,g)
            for i in best[1]: take(i)
            sts.append(best)
        batches.append((m,sts))
    assert not any(left.values()); return batches
def rebuild(e,o):
    D,nl=decode(e,o); assert nl==0; nrm=e[15]&1; O=ps2_order(e,D); mats=[m for m,_ in D]; tris=[t for _,t in D]
    s=1/(1<<e[13]); X=np.array([[pos(v,nrm) for v in t] for t in tris],float)*s; N=np.cross(X[:,1]-X[:,0],X[:,2]-X[:,0])
    nn=np.array([[struct.unpack_from('<3b',v[0],len(v[0])-10) for v in t] for t in tris],float).sum(1); N*=np.sign((N*nn).sum(1))[:,None]
    C=conflicts(X,N); B=schedule(mats,O,C,tris); recs=[]; blobs=[]; words=[]; off=o+al(16+40*len(B)); oldn=struct.unpack_from('<I',e,o)[0]
    for (nw,m),sts in B:
        run=[]; order=[]; gw=[]           # single triangles in a row: one PRIM
        for s_,g in sts:
            if len(g)==1 and gw and (gw[-1]>>16)==0x0403: gw[-1]+=3
            else: gw.append((0x04030000 if len(g)==1 else 0x04040000)|len(s_))
            order+=s_
        gw.append(0x0B000000); vb=b''.join(v[0] for v in order); w=struct.pack('<%dI'%len(gw),*gw); p=struct.pack('<%dH'%len(order),*[v[1] for v in order])
        recs.append([nw,len(order),3*sum(len(g) for _,g in sts),off,None,o,m]); blobs.append(vb+bytes(-len(vb)%16)); off+=al(len(vb)); words.append(w)
    pool=b''; base=off                     # equal PRIM lists are stored once
    for w in sorted(set(words),key=lambda w:(-len(w),w)):
        k=pool.find(w)
        while k>=0 and k%4: k=pool.find(w,k+1)
        if k<0: pool+=w
    for r,w in zip(recs,words):
        k=pool.find(w)
        while k%4: k=pool.find(w,k+1)
        r[4]=base+k
    # all PRIM words at the end; the game never reads pi_off (= o)
    h=struct.pack('<4I',len(B),0,1,1)+b''.join(struct.pack('<6I8H',*r[:6],*r[6]) for r in recs); out=e[:o]+h+bytes(-len(h)%16)+b''.join(blobs)+pool
    n0=len(out); assert n0<=len(e),('too large',n0); out+=bytes(len(e)-n0)
    print('hairorder: triangles',len(D),'batches',oldn,'->',len(B),'bytes',len(e),'->',n0,'covering pairs',int(C.sum()//2))
    D2,_=decode(out,o); rk=lambda D:sorted((m,min(t,t[1:]+t[:1],t[2:]+t[:2])) for m,t in D); assert rk(D)==rk(D2),'triangles changed'
    def bad(D):                            # covering pairs drawn in another order than on the PS2
        o2=ps2_order(e,D); c=conflicts(*geo(D)); r=np.array(o2); return int((np.triu(c,1)&(r[:,None]>r[None,:])).sum())
    def geo(D):
        t=[t for _,t in D]; X=np.array([[pos(v,nrm) for v in q] for q in t],float)*s; N=np.cross(X[:,1]-X[:,0],X[:,2]-X[:,0]); nn=np.array([[struct.unpack_from('<3b',v[0],len(v[0])-10) for v in q] for q in t],float).sum(1); return X,N*np.sign((N*nn).sum(1))[:,None]
    print('hairorder: pairs out of order: before',bad(D),'after',bad(D2)); return out

def skin_section(e):
    """offset of the skin section of a model entry (strips.skinned)"""
    nv, ni, nl, col, _f, _s, fl = struct.unpack_from("<IIIBBBB", e, 0)
    nrm = fl & 1
    pv = 14 if nrm else 10
    return 32 + al(nv * ((20 if nrm else 16) if col else pv)) + al(nv * 2) + al(ni * 2) + al(nl * 2) + (al(nv * pv) + al(nv * 2) if col else 0) + (al(nv * 2) if nrm else 0)


def main():
    disc = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "build", "disc_act")
    at = set()
    for p in sorted(glob.glob(os.path.join(disc, "em", "pl*.ge"))):
        ver, rows = read_index(p)
        if ver == 4:
            at |= {(off, size) for k1, k2, off, size in rows if (k1, k2) == HAIR}
    if not at:
        sys.exit("hairorder: no entry %08x/%08x: the hair was converted in another way, set HAIR again" % HAIR)
    with open(os.path.join(disc, "ge.pak"), "r+b") as f:
        for off, size in sorted(at):
            f.seek(off)
            e = f.read(size)
            new = rebuild(e, skin_section(e))
            if new != e:
                f.seek(off)
                f.write(new)
    print("hairorder: %d entry" % len(at))


if __name__ == "__main__":
    main()
