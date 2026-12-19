"""Reference render of ONE EP-MK1 v2.3 voice, translated from EP-MK1.pd (voice subpatch).
Signal graph traced by hand from the .pd connections. Defaults from EP-MK1.txt."""
import numpy as np
from scipy.signal import lfilter
FS=44100.0
D=dict(ham_lvl=-30,ton_lvl=-6,tin_lvl=-30,tin_snd=-21,off_lvl=-36,
       pic_gan=15,pic_atk=3,pic_lvl=-6,pic_sym=15,buz_lvl=-9,buz_pha=1.0,
       ton_dec=1000.0,ton_rel=10.0,tin_dec=500.0,tin_hip=2000.0,pic_lop=1000.0,
       tin_r1=7.0,tin_r2=20.0,master=0.0,tre_on=1,tre_rate=3.0,tre_depth=-9)
def db(x): return 10**(x/20.0)
def bpf_cs(x,f,Q):      # constant-skirt band-pass (peak gain = Q), RBJ cookbook
    f=min(max(f,20),20000); w=2*np.pi*f/FS; al=np.sin(w)/(2*Q); a0=1+al
    b=[np.sin(w)/2/a0,0,-np.sin(w)/2/a0]; a=[1,-2*np.cos(w)/a0,(1-al)/a0]
    return lfilter(b,a,x)
def hpf(x,f,Q=0.404061):
    f=min(max(f,20),22050); w=2*np.pi*f/FS; c=np.cos(w); al=np.sin(w)/(2*Q); a0=1+al
    b=[(1+c)/2/a0,-(1+c)/a0,(1+c)/2/a0]; a=[1,-2*c/a0,(1-al)/a0]
    return lfilter(b,a,x)
def lpf(x,f,Q=0.404061):
    f=min(max(f,20),22050); w=2*np.pi*f/FS; c=np.cos(w); al=np.sin(w)/(2*Q); a0=1+al
    b=[(1-c)/2/a0,(1-c)/a0,(1-c)/2/a0]; a=[1,-2*c/a0,(1-al)/a0]
    return lfilter(b,a,x)
def hvtanh(x):
    x=np.clip(x,-3,3); return x*(27+x*x)/(27+9*x*x)
def halfsine(n_total,start,T_samp):
    y=np.zeros(n_total); n=int(round(T_samp))
    t=np.arange(n)/T_samp; y[start:start+n]=np.sin(np.pi*t); return y
def voice(note,vel,dur_on=3.0,dur_total=5.0,P=None,pedal=False):
    P=dict(D,**(P or {})); N=int(dur_total*FS)
    f0=440*2**((note-69)/12.0); T=FS/f0                       # hammer = one period
    start=int(0.002*FS)
    vamp=2.0**(-5.0*(1.0-(vel-1)/126.0))
    H=halfsine(N,start,T)*vamp
    # note-off impulse (same half-sine shape, level off_lvl, no velocity)
    off=int(dur_on*FS)
    NO=halfsine(N,off,T)*db(P['off_lvl'])
    # tone bar: Q switches from ton_dec to ton_rel at note-off (resonator state kept)
    xb=H+NO
    Qd,Qr=P['ton_dec'],P['ton_rel']
    # run two segments with filter state carried over
    def bpf_seg(x,f,Q,zi=None):
        f=min(max(f,20),20000); w=2*np.pi*f/FS; al=np.sin(w)/(2*Q); a0=1+al
        b=[np.sin(w)/2/a0,0,-np.sin(w)/2/a0]; a=[1,-2*np.cos(w)/a0,(1-al)/a0]
        if zi is None: zi=np.zeros(2)
        y,zf=lfilter(b,a,x,zi=zi); return y,zf
    y1,z=bpf_seg(xb[:off],f0,Qd); y2,_=bpf_seg(xb[off:],f0,Qr,zi=z*0+z)
    ybar=np.concatenate([y1,y2])
    # tines: excited by high-passed hammer
    Hh=hpf(H,P['tin_hip'])
    tin=bpf_cs(Hh,f0*P['tin_r1'],P['tin_dec'])+bpf_cs(Hh,f0*P['tin_r2'],P['tin_dec'])
    # pickup
    pin=lpf(H*db(P['pic_atk'])+0.707946*ybar,P['pic_lop'])*db(P['pic_gan'])+tin*db(P['tin_snd'])
    t=hvtanh(pin); S=db(P['pic_sym'])
    y=(2.0**(S*t)-1.0)*2.0**(-S)
    ph=2*P['buz_pha']-1 if P['buz_pha']<=1 and False else P['buz_pha']
    z_=hpf(y*db(P['pic_lvl'])+db(P['buz_lvl'])*ph*y**4,f0)
    out=H*db(P['ham_lvl'])+z_+0.707946*ybar*db(P['ton_lvl'])+tin*db(P['tin_lvl'])
    return dict(out=out,bar=ybar,tin=tin,pick=z_,H=H,pin=pin)
if __name__=='__main__':
    for note in (36,48,60,72,84):
        for vel in (30,80,127):
            r=voice(note,vel)
            print(f"note {note} vel {vel:3d}  out pk {np.abs(r['out']).max():8.3f}  bar pk {np.abs(r['bar']).max():9.2f} "
                  f" pick pk {np.abs(r['pick']).max():6.3f}  tin pk {np.abs(r['tin']).max():7.3f}  pin pk {np.abs(r['pin']).max():8.2f}")
