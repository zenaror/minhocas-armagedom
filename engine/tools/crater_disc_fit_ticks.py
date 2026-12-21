import json,zlib,base64,sys,math
base="/media/rafael/Dados/Arquivos/Projetos/Demais projetos/WormsArmageddon/port/build/pc-decomp-lab/state-reference/gog-"
def bit(buf,p,x,y): return buf[y*p+(x>>3)]>>(x&7)&1
for name in sys.argv[1:]:
    bm={}
    for l in open(base+name+"/state.jsonl"):
        try:r=json.loads(l)
        except: continue
        if 'bm' in r: bm[r['tick']]=(r['bm'][0],zlib.decompress(base64.b64decode(r['bm'][1])))
    p,a=bm[325];_,b=bm[600]
    rem=[];keep=[]
    # find bbox of changes
    xs=[];ys=[]
    for y in range(696):
        if a[y*p:(y+1)*p]!=b[y*p:(y+1)*p]:
            for x in range(p*8):
                if bit(a,p,x,y) and not bit(b,p,x,y): rem.append((x,y))
    x0=min(q[0] for q in rem);x1=max(q[0] for q in rem);y0=min(q[1] for q in rem);y1=max(q[1] for q in rem)
    for y in range(max(0,y0-80),min(696,y1+80)):
        for x in range(max(0,x0-80),min(p*8,x1+80)):
            if bit(a,p,x,y) and bit(b,p,x,y): keep.append((x,y))
    best=None;allr=[]
    for cy in range(y0-5,y1+6,3):
        for cx in range(x0-5,x1+6,3):
            d=sorted((x-cx)**2+(y-cy)**2 for x,y in rem); lo=math.sqrt(d[int(len(d)*0.97)])
            k=sorted((x-cx)**2+(y-cy)**2 for x,y in keep); hi=math.sqrt(k[int(len(rem)*0.03)])
            if lo<=hi+1: allr.append((lo,hi,cx,cy))
    if allr:
        print(name,len(rem),'feasible centers',len(allr),'r_lo min',round(min(q[0] for q in allr),1),'r_hi max',round(max(q[1] for q in allr),1),'best-centered',min(allr,key=lambda q:q[1]-q[0]) )
    else: print(name,len(rem),'no single disc explains it (non-circular)')
