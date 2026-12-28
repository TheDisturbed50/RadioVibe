import sys,wave,numpy as np
fs=24000; sps=5
x=np.frombuffer(open(sys.argv[1],'rb').read()[44:],np.int16).astype(float); x=x-np.median(x); x[:8]=0
c0=int(sys.argv[3]); pol=float(sys.argv[4]); NB=int(sys.argv[5]); NF=int(sys.argv[6]) if len(sys.argv)>6 else 21
x*=pol/np.std(x)
def c4(sym):
    up=np.zeros(len(sym)*sps); up[::sps]=sym
    t=np.arange(-8*sps,8*sps+1)/sps; a=0.2
    return np.convolve(up,np.sinc(t)*np.cos(np.pi*a*t)/(1-(2*a*t)**2+1e-12),mode='same')
m={1:3,0:1,2:-1,3:-3}; v=0x5575F5FF77FF; sync=np.array([m[(v>>(2*i))&3] for i in range(23,-1,-1)],float)
L=[-3,-1,1,3]
def run(c0,verbose=False):
    ph=c0%1800; kfirst=-(ph//sps); centres=ph+sps*np.arange(kfirst,(len(x)-ph)//sps)
    known={}
    for f0 in range(ph,len(x),1800):
        k=(f0-ph)//sps
        for i in range(24): known[k+i]=sync[i]
    ks=np.arange(kfirst,kfirst+len(centres))
    w=np.zeros(NF); w[NF//2]=0.3; b=np.zeros(NB)
    res=None
    for it in range(8):
        hist=np.zeros(NB); dec=np.zeros(len(ks)); errs=n=0
        for j,k in enumerate(ks):
            c=centres[j]
            if c-NF//2<0 or c+NF//2+1>len(x): continue
            seg=x[c-NF//2:c+NF//2+1]
            y=w@seg-b@hist
            q=L[int(np.argmin([abs(y-s) for s in L]))]
            d=known.get(int(k))
            if d is not None: n+=1; errs+=(q!=d)
            ref=d if d is not None else q
            if d is not None or it>=2:
                e=ref-y; nrm=seg@seg+hist@hist+1e-6; mu=0.5 if it<4 else 0.1
                if d is None: mu*=0.2
                w+=mu*e*seg/nrm; b-=mu*e*hist/nrm
            dec[j]=ref
            hist=np.roll(hist,1); hist[0]=ref
        res=(errs,n,dec,ph,kfirst)
        if verbose: print(" pass",it,"sync errors %d/%d"%(errs,n))
    return res
best=min((run(c0+o)+(o,) for o in range(int(sys.argv[7]) if len(sys.argv)>7 else -3, int(sys.argv[8]) if len(sys.argv)>8 else 4)),key=lambda r:r[0])
errs,n,dec,ph,kfirst,o=best
print("offset",o,"sync errors %d/%d"%(errs,n))
y=c4(dec)/3*10000
out=np.concatenate([np.zeros(ph+sps*kfirst),y])[:len(x)]
ow=wave.open(sys.argv[2],'wb');ow.setnchannels(1);ow.setsampwidth(2);ow.setframerate(fs);ow.writeframes(np.clip(out,-32000,32000).astype('<i2').tobytes());ow.close()
