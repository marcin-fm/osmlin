#!/usr/bin/env python3
import math, pathlib, sys

def measure(path):
    lines=pathlib.Path(path).read_text().splitlines()
    states={}
    for i,line in enumerate(lines):
        parts=line.split()
        if len(parts)==2 and parts[0]=='initialAngle': states['initialAngle']=float(parts[1])
        if len(parts)==4 and parts[0] in ('1','2','3'):
            states[int(parts[0])]=tuple(map(float, parts[1:]))
            if parts[0]=='2': states['angle']=float(lines[i+1])
    if set(states)!={1,2,3,'angle','initialAngle'}: raise ValueError(f'{path}: incomplete camera observations')
    if not all(math.isfinite(x) for value in states.values() for x in (value if isinstance(value,tuple) else (value,))):
        raise ValueError(f'{path}: non-finite camera observation')
    if abs(states[1][2]-15)>0.01: raise ValueError(f'{path}: unexpected initial zoom')
    if abs(math.remainder(states['initialAngle'],360))>0.1: raise ValueError(f'{path}: unexpected initial angle')
    return states
try:
    ordinary, pan=map(measure,sys.argv[1:3])
    oz=ordinary[2][2]-ordinary[1][2]; pz=pan[2][2]-pan[1][2]
    oa=math.remainder(ordinary['angle'],360); pa=math.remainder(pan['angle'],360)
    mode = sys.argv[3] if len(sys.argv)>3 else 'mixed'
    if mode != 'translation' and abs(oz)<0.1: raise ValueError(f'ordinary pinch lacks zoom response {oz}')
    if mode == 'mixed' and abs(oa)<2: raise ValueError(f'ordinary pinch lacks rotation response {oa}')
    if abs(pz-oz)>=0.05 or abs(math.remainder(pa-oa,360))>=1:
        raise ValueError(f'pan-first geometry mismatch ordinary={oz}/{oa}, pan-first={pz}/{pa}')
    oc=tuple(ordinary[2][i]-ordinary[1][i] for i in range(2)); pc=tuple(pan[2][i]-pan[1][i] for i in range(2))
    if mode == 'translation' and math.hypot(*oc)<0.001: raise ValueError(f'ordinary translation lacks visible center response {oc}')
    if math.hypot(pc[0]-oc[0],pc[1]-oc[1])>0.0001: raise ValueError(f'anchor-relative center movement mismatch {oc} vs {pc}')
    for label, s in [('ordinary',ordinary),('pan-first',pan)]:
        if abs(s[3][2]-s[2][2])>=0.02: raise ValueError(f'{label}: zoom changed after lift')
    print(f'PASS ordinary={oz}/{oa} pan-first={pz}/{pa}')
except (ValueError,IndexError,OSError) as exc:
    print(f'FAIL: {exc}',file=sys.stderr)
    sys.exit(1)
