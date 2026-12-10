# The factory sounds of FM DRUM and NOISE2 (0.22), in the engines own units, and their check: rendered with the
# firmware engines (a small library of core/inst_fmd.c and core/inst_nzv.c, /tmp/p4/rend.so), each sound`s peak
# (its trim), centroid, fall to -20 dB, highs. The result went into core/bank.c by hand (FMD_PATCH, NZV_PATCH, SOUND).
import math, json, numpy as np, sys
sys.argv=['x']
R=[0.25,0.5,0.75,1.0,1.41,1.5,1.73,2.0,2.13,2.5,2.76,3.0,3.14,3.5,3.53,4.0,4.17,4.5,5.0,5.41,6.0,6.5,7.0,7.13,8.0,8.63,9.0,10.0,11.0,12.0,13.5,15.0]
c=lambda v:max(0,min(127,int(round(v))))
secs=lambda s,lo,hi:c(127*math.log2(max(s,lo)/lo)/math.log2(hi/lo))
def F(ratio=1,index=1,idec=0.03,isus=0,fb=0,par=0,sweep=0,stime=0.03,dec=0.3,drive=0,noise=0,ndec=0.05,ntone=3000,click=0,fine=1.0):
    r=min(range(32),key=lambda i:abs(R[i]-ratio))
    return [64,r*4+2,c(64+(fine-1)/0.05*64),c(index/8*127),secs(idec,.002,1),c(isus*127),c(fb/1.5*127),127 if par else 0,
            c(sweep/36*127),secs(stime,.003,.15),secs(dec,.01,3),c(drive*127),c(noise/1.5*127),secs(ndec,.002,.3),
            c(127*math.log2(ntone/300)/5.32),c(click/0.6*127)]
def N(type=0,freq=4000,q=1,filt=0,sweep=0,stime=0.05,dec=0.06,att=0,drive=0):
    return [type*32+16,64,filt*43+21,c(127*math.log2(freq/200)/6.13),c(127*math.log2(q/0.5)/4),c(64+sweep/4*64),secs(stime,.003,.3),
            secs(dec,.004,2),c(att/0.05*127),c(drive*127),0,0,0,0,0,0]
WHITE,LFSR,METAL,CRACK=0,1,2,3; BP,HP,LP=0,1,2
FAM=[
 ("LOWS","LOWS",[
  ("THUMP",1,31,F(index=.4,idec=.01,sweep=2.5,stime=.012,dec=.11,click=.03)),
  ("THWACK",1,45,F(ratio=2.0,index=2.6,idec=.004,sweep=2,stime=.006,dec=.06,click=.1)),
  ("SUBTIK",1,26,F(index=0,idec=.01,dec=.22,noise=.6,ndec=.006,ntone=5000)),
  ("SINK",1,33,F(index=.3,idec=.02,sweep=12,stime=.04,dec=.30)),
  ("DULL",1,43,F(ratio=3.0,par=1,index=.6,idec=.06,sweep=6,stime=.04,dec=.14)),
  ("PULSE",1,40,F(index=.6,idec=.02,fb=.3,dec=.06,drive=.3,sweep=2,stime=.01)),
  ("ABYSS",1,28,F(index=.15,idec=.05,sweep=5,stime=.03,dec=.6)),
  ("GRITLO",1,36,F(index=2.0,idec=.004,fb=.6,dec=.09,drive=.4,noise=.2,ndec=.01,ntone=800,sweep=3,stime=.01))]),
 ("BODIES","BODY",[
  ("BLOCK",1,72,F(ratio=2.76,index=1.3,idec=.01,dec=.05,click=.08)),
  ("HOLLOW",1,55,F(ratio=3.5,par=1,index=.9,idec=.05,isus=.3,dec=.25)),
  ("TOM",1,47,F(ratio=1.41,index=1.0,idec=.03,sweep=4,stime=.02,dec=.25)),
  ("PIPE",1,62,F(ratio=2.13,index=.7,idec=.08,fb=.2,dec=.18)),
  ("TINE",1,67,F(ratio=3.14,index=1.8,idec=.01,dec=.35)),
  ("CLONK",1,55,F(ratio=3.53,index=3,idec=.03,fb=1.0,dec=.15,noise=.1,ndec=.02,ntone=2000)),
  ("PRISM",1,72,F(ratio=3.53,par=1,index=1.2,idec=.03,isus=.2,dec=.5)),
  ("RUBBER",1,50,F(ratio=1.73,index=3,idec=.02,sweep=7,stime=.015,dec=.12))]),
 ("TICKS","TICKS",[
  ("PIN",2,60,N(WHITE,4000,2,BP,dec=.012)),
  ("DUST",2,60,N(CRACK,2500,.7,BP,dec=.12)),
  ("METTIK",2,60,N(METAL,2500,4,BP,dec=.04)),
  ("CRACK",2,40,N(LFSR,1500,1,BP,dec=.015,drive=.5)),
  ("FMTIK",1,84,F(ratio=8.63,index=2,idec=.003,dec=.02)),
  ("SWISH",2,60,N(WHITE,4000,1,BP,sweep=-1,stime=.06,att=.015,dec=.09)),
  ("BITTIK",2,60,N(WHITE,1500,3,BP,sweep=3,stime=.01,dec=.02)),
  ("HATCL",2,80,N(METAL,4500,1.2,BP,dec=.03,drive=.2))]),
 ("GRAINS","GRAIN",[
  ("CRISP",1,60,F(ratio=1.41,index=1.0,idec=.01,dec=.05,noise=.6,ndec=.05,ntone=2500,click=.3)),
  ("SMEAR",2,60,N(WHITE,1800,1,BP,sweep=-1,stime=.1,att=.01,dec=.12)),
  ("HATOP",2,80,N(METAL,5000,1,BP,dec=.35)),
  ("EDGE",1,70,F(ratio=3.53,index=2,idec=.004,dec=.03,click=.4,noise=.2,ndec=.01,ntone=4000)),
  ("RISER",2,60,N(WHITE,600,4,BP,sweep=3,stime=.08,dec=.2)),
  ("FIZZ",2,60,N(CRACK,3500,1,BP,dec=.25)),
  ("GRIME",2,50,N(LFSR,2000,2,LP,dec=.1,drive=.6)),
  ("VOID",1,43,F(ratio=.5,index=3,idec=.2,fb=1.0,dec=.4,noise=.3,ndec=.2,ntone=600,drive=.3))]),
]
json.dump(FAM,open('/tmp/p4/fam.json','w'))
if __name__=='__main__' and len(sys.argv)>0:
    from fit import render
    SR=44100; out=[]
    for fn,tag,S in FAM:
        for nm,e,note,P in S:
            y=render(e,note,P).astype(float)
            import ctypes
            env=np.sqrt(np.convolve(y**2,np.ones(900)/900,'same'))+1e-9; pk=env.argmax(); pv=env[pk]
            def fall(db):
                i=np.where(env[pk:]<pv*10**(db/20))[0]; return i[0]/SR*1000 if len(i) else 999
            S2=np.abs(np.fft.rfft(y*np.hanning(len(y)),16384))**2; fr=np.fft.rfftfreq(16384,1/SR)
            cen=(S2*fr).sum()/S2.sum()
            hi=10*np.log10(S2[fr>5000].sum()/S2.sum()+1e-12)
            trim=int(max(-12,min(12,round(20*np.log10(0.45/np.abs(y).max())))))
            out.append(dict(fam=fn,tag=tag,name=nm,e=e,note=note,P=P,trim=trim))
            print(f"{trim:+3d} {fn:7s}{nm:7s} pk{np.abs(y).max():.2f} cen{cen:6.0f} -20dB {fall(-20):6.1f}ms  hi>5k {hi:6.1f}dB")

    json.dump(out,open('/tmp/p4/sounds.json','w'))
