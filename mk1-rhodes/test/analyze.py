import numpy as np, wave, sys
def load(p):
    w=wave.open(p); x=np.frombuffer(w.readframes(w.getnframes()),dtype=np.int16)/32768.0; return x,w.getframerate()
for note in (48,60,72):
    x,fs=load(f"n{note}.wav")
    f0=440*2**((note-69)/12)
    seg=x[int(0.02*fs):int(0.32*fs)]*np.hanning(int(0.3*fs))
    S=np.abs(np.fft.rfft(seg,1<<17)); fr=np.fft.rfftfreq(1<<17,1/fs)
    def lvl(f):
        m=(fr>f*0.97)&(fr<f*1.03); return 20*np.log10(S[m].max()+1e-12)
    ref=lvl(f0)
    print(f"note {note} f0={f0:.1f}Hz harmonics rel. f0 (dB):"," ".join(f"{k}x:{lvl(f0*k):+.1f}".replace('+','+') if False else f"{k}x:{lvl(f0*k)-ref:6.1f}" for k in (1,2,3,4,5,7,20)))
    w=int(0.1*fs); r=[np.sqrt(np.mean(x[i:i+w]**2)) for i in range(0,len(x)-w,w*5)]
    print("   rms every 0.5s:"," ".join(f"{v:.4f}" for v in r[:7]))
