# Writes reference renders (float32, raw voice output) of the ORIGINAL patch graph
import numpy as np, sys
from epref import voice
cases=[(36,30),(36,127),(48,80),(60,40),(60,127),(72,80),(72,127),(84,127),(96,100)]
for n,v in cases:
    r=voice(n,v,dur_on=3.0,dur_total=5.0)
    r['out'].astype(np.float32).tofile(f"ref_{n}_{v}.f32")
print("wrote",len(cases),"reference files")
