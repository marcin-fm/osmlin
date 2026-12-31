#!/usr/bin/env python3
import math
import pathlib
import sys

try:
    if len(sys.argv) != 5:
        raise ValueError('expected both lift orders with ordinary and pan-first starts')
    for path in sys.argv[1:]:
        states, angles = {}, {}
        for line in pathlib.Path(path).read_text().splitlines():
            parts = line.split()
            if len(parts) == 4 and parts[0] in ('0', '1', '2', '3', '4', '5'):
                states[int(parts[0])] = tuple(map(float, parts[1:]))
            if len(parts) == 2 and parts[0] in ('angleHeld', 'angleLift', 'angleMove', 'angleFinal'):
                angles[parts[0]] = float(parts[1])
        if set(states) != set(range(6)) or len(angles) != 4:
            raise ValueError(f'{path}: incomplete observations')
        if not all(math.isfinite(x) for v in [*states.values(), *angles.values()] for x in (v if isinstance(v, tuple) else (v,))):
            raise ValueError(f'{path}: non-finite observations')
        if math.hypot(*states[0][:2]) > .000001 or abs(states[0][2] - 15) > .01:
            raise ValueError(f'{path}: initial camera mismatch')
        if abs(states[2][2] - 15) < .1:
            raise ValueError(f'{path}: pinch did not zoom')
        for a,b in ((2,3),(3,4),(4,5)):
            if abs(states[b][2]-states[a][2]) >= .05:
                raise ValueError(f'{path}: unexpected zoom change {a}->{b}')
        for a,b in (('angleHeld','angleLift'),('angleLift','angleMove'),('angleMove','angleFinal')):
            if abs(math.remainder(angles[b]-angles[a],360)) >= 1:
                raise ValueError(f'{path}: unexpected rotation change {a}->{b}')
        for a,b in ((2,3),(4,5)):
            if math.hypot(states[b][0]-states[a][0],states[b][1]-states[a][1]) > .0001:
                raise ValueError(f'{path}: unexpected center displacement {a}->{b}')
        if math.hypot(states[4][0]-states[3][0],states[4][1]-states[3][1]) < .0001:
            raise ValueError(f'{path}: survivor failed to pan')
        print(f'PASS {path}: held={states[2]} lift={states[3]} survivor={states[4]} final={states[5]} angles={angles}')
except (OSError,ValueError) as exc:
    print(f'FAIL: {exc}',file=sys.stderr)
    sys.exit(1)
