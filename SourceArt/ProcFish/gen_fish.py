import numpy as np, math, sys
from PIL import Image

NS, NA = 32, 20

def smooth(a,b,x): 
    t=np.clip((x-a)/(b-a),0,1); return t*t*(3-2*t)

def prof(t,tp,ped):
    t=np.asarray(t,float)
    f=np.where(t<tp, np.sqrt(np.clip(1-((tp-t)/tp)**2,0,1)), np.clip(1-((t-tp)/(1-tp))**1.7,0,1)**0.75)
    return ped+(1-ped)*f

def build(P):
    Lb,Lt,H,W,tp,ped=P['Lb'],P['Lt'],P['H'],P['W'],P['tp'],P['ped']
    L=Lb+Lt; xn=0.40*L
    verts=[];uvs=[];tris=[]
    def addv(p,uv): verts.append(p); uvs.append(uv); return len(verts)-1
    # body rings
    idx=[]
    for i in range(NS):
        t=i/(NS-1); f=float(prof(t,tp,ped)) if i>0 else 0.0
        x=xn-t*Lb; h=H*f; w=W*f
        row=[]
        for j in range(NA+1):
            th=2*math.pi*j/NA
            c,s=math.cos(th),math.sin(th)
            z=h*c*(1.0 if c>0 else 0.82)
            row.append(addv((x,w*s,z),(0.75*t,j/NA)))
        idx.append(row)
    for i in range(NS-1):
        for j in range(NA):
            a,b,c,d=idx[i][j],idx[i][j+1],idx[i+1][j+1],idx[i+1][j]
            tris+= [(a,d,c),(a,c,b)]
    # cap at peduncle
    cx=xn-Lb; cen=addv((cx,0,0),(0.75,0.0))
    for j in range(NA): tris.append((idx[-1][j+1],idx[-1][j],cen))
    fin=[]  # fins: list of polygons (verts with uv) as triangles, double sided via material
    def top_z(t): return H*float(prof(t,tp,ped))*0.92
    def bot_z(t): return -H*float(prof(t,tp,ped))*0.82*0.92
    def strip(t0,t1,sign,height,peak,tail_taper=0.0,n=12):
        base=[];tip=[]
        for k in range(n+1):
            t=t0+(t1-t0)*k/n; u=k/n
            sh=math.sin(math.pi*min(1,(u/peak)*0.5 if u<peak else 0.5+0.5*(u-peak)/(1-peak)))**0.8
            sh=max(sh,0.0)*(1-tail_taper*u)
            x=xn-t*Lb; z0=top_z(t) if sign>0 else bot_z(t)
            base.append((x,0,z0)); tip.append((x - 0.5*height*u*0.0, 0, z0+sign*height*sh))
        ids=[]
        for k in range(n+1):
            ids.append((addv(base[k],(0.88,0.0)),addv(tip[k],(0.88,1.0))))
        for k in range(n):
            a,b=ids[k];c,d=ids[k+1]
            tris.extend([(a,c,b),(b,c,d)])
    for fdef in P['fins']:
        strip(*fdef)
    # caudal
    xt=xn-Lb; hp=H*ped*0.8; Ts=P['Ts']; fk=P['fork']
    bt=addv((xt+0.3,0,hp),(0.88,0.0)); bb=addv((xt+0.3,0,-hp),(0.88,0.0))
    tt=addv((xt-Lt,0,Ts),(0.88,1.0)); tb=addv((xt-Lt,0,-Ts),(0.88,1.0)); n=addv((xt-Lt*(1-fk),0,0),(0.88,0.7))
    tris.extend([(bt,tt,n),(bt,n,bb),(bb,n,tb)])
    # pectoral fins
    px=xn-0.30*Lb; pw=W*float(prof(0.30,tp,ped))
    for sgn in (1,-1):
        a=addv((px,sgn*pw*0.9,-0.05*H),(0.88,0.0)); b=addv((px-0.14*Lb,sgn*(pw+0.12*Lb*0.5),-0.18*H),(0.88,1.0)); c=addv((px-0.02*Lb,sgn*(pw+0.06*Lb),0.10*H),(0.88,1.0))
        tris.append((a,b,c)); tris.append((a,c,b))
    return np.array(verts,float),np.array(uvs,float),np.array(tris,int),xn,L

def write_obj(name,V,UV,T):
    # normals: welded accumulation
    N=np.zeros_like(V)
    a,b,c=V[T[:,0]],V[T[:,1]],V[T[:,2]]
    fn=np.cross(b-a,c-a)
    key={}
    for i,v in enumerate(V): key.setdefault(tuple(np.round(v,4)),[]).append(i)
    acc=np.zeros_like(V)
    fnv=np.zeros_like(V)
    for k in range(3): np.add.at(fnv,T[:,k],fn)
    for ids in key.values():
        s=fnv[ids].sum(0); 
        for i in ids: acc[i]=s
    ln=np.linalg.norm(acc,axis=1,keepdims=True); ln[ln==0]=1; N=acc/ln
    with open(name+".obj","w") as f:
        f.write("o %s\n"%name)
        for v in V: f.write("v %.5f %.5f %.5f\n"%tuple(v))
        for u in UV: f.write("vt %.5f %.5f\n"%(u[0],1-u[1]))
        for n in N: f.write("vn %.4f %.4f %.4f\n"%tuple(n))
        for t in T: f.write("f "+" ".join("%d/%d/%d"%(i+1,i+1,i+1) for i in t)+"\n")

def paint(name,colfn,fin_base,fin_edge,size=(1024,512)):
    Wd,Ht=size
    u=(np.arange(Wd)+0.5)/Wd; v=(np.arange(Ht)+0.5)/Ht
    U,Vv=np.meshgrid(u,v)
    img=np.zeros((Ht,Wd,3))
    body=U<0.75
    s=np.clip(U/0.75,0,1); th=2*np.pi*Vv
    cb=colfn(s,th)
    img[:]=cb
    # fin strip: gradient base->edge over v
    fb=np.array(fin_base)[None,None,:]; fe=np.array(fin_edge)[None,None,:]
    g=Vv[:,:,None]
    fin=fb*(1-g)+fe*g
    img=np.where(body[:,:,None],img,fin)
    Image.fromarray((np.clip(img,0,1)*255).astype(np.uint8)).save(name+"_DIFF.png")

def eye(s,th,col):
    out=col
    for side in (np.pi/2-0.18, 3*np.pi/2+0.18):
        d=np.sqrt(((s-0.13)/0.035)**2+(((th-side+np.pi)%(2*np.pi)-np.pi)/0.30)**2)
        out=np.where(d<1.0,np.where(d<0.55,0.02,0.95),out)
    return out

def mix(a,b,t): 
    t=np.clip(t,0,1)[...,None] if np.ndim(t)==2 else t
    return a*(1-t)+b*t

def manini_col(s,th):
    c=np.cos(th)
    top=np.array([0.75,0.82,0.86]); mid=np.array([0.90,0.92,0.88]); bel=np.array([0.96,0.96,0.92])
    base=np.where((c>0)[...,None], mix(mid,top,c**1.5)[...] if False else mid*(1-c[...,None]**1.5)+top*(c[...,None]**1.5), mid*(1-(-c[...,None])**1.2)+bel*((-c[...,None])**1.2))
    bar=np.zeros_like(s)
    for p in (0.115,0.24,0.35,0.47,0.59,0.71):
        bar=np.maximum(bar,1-smooth(0.010,0.020,np.abs(s-p)))
    bar*=smooth(0.06,0.10,s)       # no bar on the snout
    base=base*(1-bar[...,None])+np.array([0.05,0.05,0.06])*bar[...,None]
    base=base*(1-(0.35*smooth(0.9,1.0,s))[...,None])+np.array([0.95,0.85,0.35])*(0.35*smooth(0.9,1.0,s))[...,None]
    r=eye(s,th,base[...,0])
    # eye: recompute to mask all channels
    m=np.zeros_like(s,bool)
    for side in (np.pi/2-0.18, 3*np.pi/2+0.18):
        d=np.sqrt(((s-0.13)/0.035)**2+(((th-side+np.pi)%(2*np.pi)-np.pi)/0.30)**2)
        base=np.where((d<1.0)[...,None],np.where((d<0.55)[...,None],0.02,0.95),base)
    return base

def humu_col(s,th):
    c=np.cos(th)[...,None]
    top=np.array([0.50,0.38,0.16]); mid=np.array([0.82,0.72,0.36]); bel=np.array([0.93,0.90,0.70])
    base=np.where(c>0, mid*(1-c**1.2)+top*(c**1.2), mid*(1-(-c)**1.2)+bel*((-c)**1.2))
    sn=smooth(0.0,0.02,0.18-s)[...,None]
    base=base*(1-sn)+np.array([0.35,0.50,0.60])*sn                    # blue-grey snout
    band=(1-smooth(0.012,0.03,np.abs(s-0.60)))[...,None]               # pale band
    base=base*(1-band)+np.array([0.98,0.95,0.80])*band
    rear=(smooth(0.62,0.70,s)*smooth(-0.3,0.2,np.cos(th)))[...,None]   # dark rear upper body
    base=base*(1-rear)+np.array([0.10,0.09,0.09])*rear
    eb=(1-smooth(0.012,0.03,np.abs(s-0.17-0.04*np.cos(th))))[...,None]*0.8  # dark stripe through eye
    base=base*(1-eb)+np.array([0.07,0.07,0.08])*eb
    for side in (np.pi/2-0.18, 3*np.pi/2+0.18):
        d=np.sqrt(((s-0.13)/0.035)**2+(((th-side+np.pi)%(2*np.pi)-np.pi)/0.30)**2)
        base=np.where((d<1.0)[...,None],np.where((d<0.55)[...,None],0.02,0.95),base)
    return base

def potter_col(s,th):
    c=np.cos(th)[...,None]
    org=np.array([0.97,0.46,0.07]); yel=np.array([0.98,0.72,0.15]); blue=np.array([0.10,0.12,0.55])
    base=np.where(c>0, org*(1-0.0)+yel*0.0, org*(1-(-c)**1.5*0.4)+yel*((-c)**1.5*0.4))
    head=smooth(0.0,0.04,0.24-s)[...,None]
    base=base*(1-head)+blue*head                                       # blue-violet face
    bar=(1-smooth(0.015,0.035,np.abs(s-0.30)))[...,None]*0.9
    base=base*(1-bar)+np.array([0.08,0.10,0.45])*bar
    lines=((np.sin(s*70+th*3)>0.93)&(s>0.3))[...,None]*0.5
    base=base*(1-lines)+blue*lines
    rim=smooth(0.88,1.0,s)[...,None]*0.5
    base=base*(1-rim)+blue*rim
    for side in (np.pi/2-0.18, 3*np.pi/2+0.18):
        d=np.sqrt(((s-0.13)/0.030)**2+(((th-side+np.pi)%(2*np.pi)-np.pi)/0.26)**2)
        base=np.where((d<1.0)[...,None],np.where((d<0.55)[...,None],0.02,0.95),base)
    return base


def shark_col(s,th):
    c=np.cos(th)[...,None]
    top=np.array([0.36,0.38,0.40]); mid=np.array([0.55,0.57,0.58]); bel=np.array([0.93,0.94,0.92])
    base=np.where(c>0, mid*(1-c**0.8)+top*(c**0.8), mid*(1-(-c)**0.9)+bel*((-c)**0.9))
    sp=((np.sin(s*140+th*9)*np.sin(th*13+s*40))>0.93)[...,None]*0.35*(c>0)       # faint dark flecks on the back
    base=base*(1-sp)+np.array([0.15,0.16,0.17])*sp
    gill=((np.abs(s-0.22-0.012*np.floor((s-0.20)/0.012))<0.002)&(s>0.20)&(s<0.28))[...,None]*0.25
    base=base*(1-gill)+0.1*gill
    for side in (np.pi/2-0.12, 3*np.pi/2+0.12):
        d=np.sqrt(((s-0.10)/0.020)**2+(((th-side+np.pi)%(2*np.pi)-np.pi)/0.16)**2)
        base=np.where((d<1.0)[...,None],np.where((d<0.55)[...,None],0.02,0.9),base)
    return base

SP={
 "Manini":dict(Lb=14.0,Lt=4.0,H=3.9,W=1.3,tp=0.40,ped=0.13,Ts=3.4,fork=0.30,
     fins=[(0.30,0.95,1,1.3,0.5,0.0),(0.46,0.95,-1,1.0,0.5,0.0)],col=manini_col,fb=(0.86,0.88,0.80),fe=(0.35,0.40,0.45)),
 "Humuhumu":dict(Lb=19.0,Lt=5.0,H=6.5,W=2.2,tp=0.38,ped=0.12,Ts=3.2,fork=0.08,
     fins=[(0.26,0.52,1,5.0,0.45,0.0),(0.52,0.96,1,2.6,0.5,0.0),(0.45,0.96,-1,2.4,0.5,0.0)],col=humu_col,fb=(0.80,0.70,0.30),fe=(0.20,0.16,0.10)),
 "PotterAngelfish":dict(Lb=10.0,Lt=3.2,H=5.4,W=1.5,tp=0.42,ped=0.14,Ts=2.8,fork=0.04,
     fins=[(0.24,1.0,1,3.0,0.70,0.0),(0.40,1.0,-1,2.6,0.70,0.0)],col=potter_col,fb=(0.97,0.46,0.07),fe=(0.10,0.12,0.60)),

 "Shark":dict(Lb=125.0,Lt=40.0,H=11.5,W=10.5,tp=0.30,ped=0.07,Ts=19.0,fork=0.22,
     fins=[(0.30,0.46,1,17.0,0.35,0.0),(0.66,0.76,1,6.0,0.5,0.0),(0.70,0.78,-1,5.0,0.5,0.0)],col=shark_col,fb=(0.45,0.47,0.48),fe=(0.96,0.96,0.94)),
}
if __name__=="__main__":
    only=sys.argv[1:]
    for n,P in SP.items():
        if only and n not in only: continue
        V,UV,T,xn,L=build(P)
        write_obj("SM_Fish_"+n,V,UV,T)
        paint(n,P['col'],P['fb'],P['fe'])
        print(n,"verts",len(V),"tris",len(T),"HeadX %.2f Length %.2f"%(xn,L),"bbox",V.min(0).round(1),V.max(0).round(1))
