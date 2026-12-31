#!/usr/bin/env python3
"""Compare settled camera motion to independently measured pan-only motion."""
import math
import pathlib
import sys


def measure(path):
    lines = pathlib.Path(path).read_text().splitlines()
    states = {}
    for i, line in enumerate(lines):
        parts = line.split()
        if len(parts) == 2 and parts[0] in ('startAngle', 'initialAngle'):
            states[parts[0]] = float(parts[1])
        if len(parts) == 4 and parts[0] in ('0', '1', '2', '3'):
            states[int(parts[0])] = tuple(map(float, parts[1:]))
            if parts[0] == '2':
                states['angle'] = float(lines[i + 1])
    if set(states) != {0, 1, 2, 3, 'angle', 'startAngle', 'initialAngle'}:
        raise ValueError(f'{path}: incomplete camera observations')
    if not all(math.isfinite(x) for value in states.values() for x in (value if isinstance(value, tuple) else (value,))):
        raise ValueError(f'{path}: non-finite camera observation')
    if math.hypot(*states[0][:2]) > 0.000001 or abs(states[0][2] - 15) > 0.01 or abs(math.remainder(states['startAngle'], 360)) > 0.1:
        raise ValueError(f'{path}: unexpected initial camera')
    if abs(states[1][2] - 15) > 0.01 or abs(math.remainder(states['initialAngle'], 360)) > 0.1:
        raise ValueError(f'{path}: unexpected pre-contact zoom or angle')
    return states


def check(a, b, label):
    if math.hypot(a[0] - b[0], a[1] - b[1]) > 0.0001:
        raise ValueError(f'{label}: center displacement proxy mismatch {a} vs {b}')


try:
    if len(sys.argv) != 8:
        raise ValueError('expected two ordinary, two pan-only and three pan-first observations')
    ordinary, repeat, pan, pan_repeat, *handoffs = map(measure, sys.argv[1:])
    if abs(ordinary[2][2] - 15) < 0.1:
        raise ValueError('ordinary pinch lacks zoom response')
    check(pan[2], pan_repeat[2], 'pan-only repeat')
    check(ordinary[2], repeat[2], 'ordinary repeat')
    expected = tuple(ordinary[2][i] - ordinary[0][i] + pan[2][i] - pan[0][i] for i in range(2))
    for label, item in [('ordinary repeat', repeat)] + [(f'pan-first {i}', v) for i, v in enumerate(handoffs, 1)]:
        if abs(item[2][2] - ordinary[2][2]) >= 0.05 or abs(math.remainder(item['angle'] - ordinary['angle'], 360)) >= 1:
            raise ValueError(f'{label}: zoom/rotation mismatch')
        if abs(item[3][2] - item[2][2]) >= 0.02:
            raise ValueError(f'{label}: zoom changed after lift')
    for i, item in enumerate(handoffs, 1):
        check(expected, item[2], f'pan-first {i}')
    print(f'PASS ordinary={ordinary[2]} pan-reference={pan[2]} expected={expected}; early pan samples={[x[1] for x in handoffs]}')
except (ValueError, IndexError, OSError) as exc:
    print(f'FAIL: {exc}', file=sys.stderr)
    sys.exit(1)
