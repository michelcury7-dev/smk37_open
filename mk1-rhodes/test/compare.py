"""Perceptual comparison C engine (float32) vs reference of the original patch graph:
amplitude envelope per 100 ms and partial levels, instead of raw waveform error."""
import numpy as np, sys
FS=44100
cases=[(36,30),(36,127),(48,80),(60,40),(60,127),(72,80),(72,127),(84,127),(96,100)]
worst_env=0; worst_h=0
for n,v in cases:
    r=np.fromfile(f"ref_{n}_{v}.f32",dtype=np.float32); c=np.fromfile(f"c_{n}_{v}.f32",dtype=np.float32)
    w=int(0.1*FS); pk=np.abs(r).max()
    env=[]
    for i in range(0,len(r)-w,w):
        a=np.sqrt(np.mean(r[i:i+w]**2)); b=np.sqrt(np.mean(c[i:i+w]**2))
        if a>pk*10**(-50/20): env.append(20*np.log10((b+1e-12)/(a+1e-12)))   # only where >-50 dB re peak
    f0=440*2**((n-69)/12)
    def parts(x,t0,t1):
        seg=x[int(t0*FS):int(t1*FS)]*np.hanning(int((t1-t0)*FS))
        S=np.abs(np.fft.rfft(seg,1<<17)); fr=np.fft.rfftfreq(1<<17,1/FS)
        out=[]
        for k in (1,2,3,4,5,6,7,8):
            f=f0*k
            if f>20000: break
            m=(fr>f*0.97)&(fr<f*1.03); out.append(20*np.log10(S[m].max()+1e-12))
        return np.array(out)
    pr=parts(r,0.02,0.32); pc=parts(c,0.02,0.32)
    # only compare partials that are within 50 dB of the strongest one
    mask=pr>pr.max()-50
    dh=np.abs(pr-pc)[mask].max()
    e=np.abs(env).max() if env else 0
    worst_env=max(worst_env,e); worst_h=max(worst_h,dh)
    print(f"note {n:3d} vel {v:3d}: envelope diff max {e:5.2f} dB   partial-level diff max {dh:5.2f} dB")
print(f"WORST: envelope {worst_env:.2f} dB, partials {worst_h:.2f} dB")
sys.exit(0 if worst_env<1.5 and worst_h<1.5 else 1)
