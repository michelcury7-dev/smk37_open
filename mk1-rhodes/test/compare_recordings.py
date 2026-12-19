"""Compare the C engine with recordings of the real EP-MK1 plugin (not shipped; supply your own).
Usage: python3 compare_recordings.py DIR
DIR must hold 'C2_C4_C6_---_30_VEL.wav' and 'C2_C4_C6_---_120_VEL.wav': three notes per file
(MIDI 48, 72, 96), 24-bit 44.1 kHz, plugin at 48 kHz with Base Frequency 405 Hz, tremolo off.
Requires /tmp/render_cli (see Makefile target test-rec)."""
import numpy as np, subprocess, sys, wave
D=sys.argv[1] if len(sys.argv)>1 else '.'
K=48000/44100; BASE=405.0*K
SEGS=[(0.30,6.55),(6.55,13.75),(13.75,19.3)]; NOTES=[48,72,96]
# The middle note of the original takes turned out to have been played 8 velocity steps below nominal.
VEL_FIX={72:-8}
def load(p):
    w=wave.open(p); fs=w.getframerate(); ch=w.getnchannels(); n=w.getnframes()
    raw=np.frombuffer(w.readframes(n),dtype=np.uint8).reshape(-1,3)
    v=(raw[:,0].astype(np.int32)|(raw[:,1].astype(np.int32)<<8)|(raw[:,2].astype(np.int32)<<16))
    v=np.where(v>=1<<23,v-(1<<24),v)/float(1<<23); return v.reshape(-1,ch),fs
def onset(x,thr=0.01): return int(np.argmax(np.abs(x)>np.abs(x).max()*thr))
def partials(x,fs,f0,t0=0.05,t1=0.85):
    a=x[int(t0*fs):int(t1*fs)]; S=np.abs(np.fft.rfft(a*np.hanning(len(a)),1<<19)); fr=np.fft.rfftfreq(1<<19,1/fs)
    lv=lambda f: 20*np.log10(S[(fr>f*0.985)&(fr<f*1.015)].max()+1e-12)
    r=lv(f0); return [lv(f0*k)-r for k in range(1,9) if f0*k<fs*0.45]
def env(x,fs,step=0.1,dur=3.0):
    w=int(step*fs); return np.array([np.sqrt(np.mean(x[i:i+w]**2)) for i in range(0,int(dur*fs)-w,w)])
worst=[0,0,0]
for name,vn in (('30',30),('120',120)):
    x,fs=load(f'{D}/C2_C4_C6_---_{name}_VEL.wav'); m=x[:,0]
    for (t0,t1),n in zip(SEGS,NOTES):
        vel=vn+VEL_FIX.get(n,0)
        rec=m[int(t0*fs):int(t1*fs)]; rec=rec[onset(rec):]
        subprocess.run(['/tmp/render_cli',str(n),str(vel),'4.0','44100',str(BASE),str(K),'/tmp/c.f32'],check=True)
        v=np.fromfile('/tmp/c.f32',dtype=np.float32); v=v[onset(v):]
        f=BASE*2**((n-69)/12); pr=partials(rec,fs,f); pv=partials(v,fs,f)
        er=20*np.log10(env(rec,fs)+1e-12); ev=20*np.log10(env(v,fs)+1e-12); k=min(len(er),len(ev)); mk=er[:k]>er[0]-45
        d=np.abs((ev[:k]-er[:k])[mk]).max()
        pk=20*np.log10(np.abs(v[:int(3*fs)]).max()/np.abs(rec[:int(3*fs)]).max())
        kk=min(len(pr),len(pv)); sel=np.array(pr[:kk])>-70; dp=np.abs(np.array(pr[:kk])-np.array(pv[:kk]))[sel].max()
        worst=[max(worst[0],abs(pk)),max(worst[1],d),max(worst[2],dp)]
        print(f'note {n} vel {vel:3d}: peak {pk:+5.2f} dB  envelope max|diff| {d:4.2f} dB  partials max|diff| {dp:4.2f} dB')
print('WORST: peak %.2f dB, envelope %.2f dB, partials %.2f dB'%tuple(worst))
sys.exit(0 if worst[0]<1.0 and worst[1]<1.0 and worst[2]<1.0 else 1)
