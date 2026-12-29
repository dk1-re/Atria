"""Validate path results. Use a directory and --quick for a --paths-check run."""
import argparse
import csv
from math import ceil, isfinite, isclose
from itertools import product
from pathlib import Path
from collections import defaultdict

VIEWS = ('default', 'near', 'corridor', 'overhead')
LIGHTS = (128, 512, 1024)
PATHS = ('forward', 'grid', 'tile16', 'clustered')
COLUMNS = ('cpu', 'shadow', 'depth', 'cull', 'ao_fog', 'shading', 'post', 'gpu')


def check(condition, message, key=''):
    if not condition:
        raise ValueError(f'{message} {key}')


def read(directory, name):
    with (directory / name).open(encoding='utf-8-sig', newline='') as f:
        return list(csv.DictReader(f))


def unique(data, key, required):
    indexed = {}
    for row in data:
        k = key(row)
        check(k not in indexed, 'duplicate', k)
        indexed[k] = row
    check(set(indexed) == required, 'unexpected keys', required ^ set(indexed))
    return indexed


def case(row):
    return row['view'], int(row['lights']), row['mode']


def near(a, b):
    return isclose(a, b, rel_tol=1e-8, abs_tol=1e-7)


def quantile(values, fraction):
    return sorted(values)[ceil(len(values)*fraction)-1]


def timings(directory, modes=PATHS, expected_count=None, views=VIEWS, lights=LIGHTS, cases=None):
    required = set(product(views, lights, modes)) if cases is None else {(*k, mode) for k in cases for mode in modes}
    summary = unique(read(directory, 'path-timings.csv'), case, required)
    raw = read(directory, 'path-samples.csv')
    groups = defaultdict(dict)
    size = len(modes)
    repeats = int(next(iter(summary.values()))['frames'])//2
    check(repeats > 0 and (expected_count is None or repeats == expected_count), 'wrong round length')
    check(len(raw) == len(summary)*2*repeats, 'incomplete timing data')
    for r in raw:
        k = case(r)
        t, i, order = [int(r[c]) for c in ('round', 'iteration', 'order')]
        check(k in summary and t in (1, 2) and 0 <= i < repeats and 0 <= order < size, 'frame index', k)
        check(modes[(i+(order if t == 1 else size-1-order)) % size] == k[2], 'submission order', k)
        check((t, i) not in groups[k], 'duplicate frame', k)
        check(all(r[c] == summary[k][c] for c in ('width','height')), 'output size', k)
        times = {c: float(r[c+'_ms']) for c in COLUMNS}
        check(all(isfinite(x) and x >= 0 for x in times.values()) and times['gpu'] > 0, 'bad timestamp', k)
        check(near(times['gpu'], sum(times[c] for c in COLUMNS[1:-1])), 'stage sum', k)
        groups[k][t, i] = times
    for k, r in summary.items():
        frames = groups[k]
        check(len(frames) == int(r['frames']) == 2*repeats, 'frame count', k)
        for c in COLUMNS:
            for suffix, q in (('_ms', .5), ('_p95_ms', .95)):
                actual = quantile([t[c] for t in frames.values()], q)
                check(near(actual, float(r[c+suffix])), 'invalid '+c+suffix, k)
        for t in (1, 2):
            actual = quantile([frames[t, i]['gpu'] for i in range(repeats)], .5)
            check(near(actual, float(r[f'round{t}_ms'])), 'round median', k)
    print(f'PASS {len(raw)} timed frames and {len(summary)} summaries')
    return summary


def verify(directory, quick, archived=False):
    cases = set(product(VIEWS, LIGHTS, PATHS, [1]))
    extras = PATHS + ('tile32',) if quick else PATHS
    cases.update(product(VIEWS, [512], extras, [4]))
    if quick:
        for view, n, aa in [('stress',2048,1), ('unlit',0,1), ('sky',128,1), ('glass',30,1), ('glass',30,4)]:
            cases.update((view,n,m,aa) for m in extras)
    images = unique(read(directory, 'path-checks.csv'), lambda r: case(r)+(int(r['aa']),), cases)
    probes = unique(read(directory, 'path-coverage.csv'), case, {k[:3] for k in cases if k[3] == 1})
    sizes = {(int(r['width']), int(r['height'])) for r in [*images.values(), *probes.values()]}
    check(len(sizes) == 1, 'mixed image dimensions')
    w, h = sizes.pop()
    if archived:
        check((w, h) == ((389, 223) if quick else (1280,720)), 'unexpected archived dimensions')
    count = {'forward':0, 'grid':360, 'clustered':12960,
             'tile16':ceil(w/16)*ceil(h/16), 'tile32':ceil(w/32)*ceil(h/32)}
    for k,r in images.items():
        v,n,m,aa = k
        check(count[m] == int(r['cells']), 'cell count', k)
        changed,peak = int(r['changed_pixels']), int(r['max_srgb_delta'])
        check(0 <= changed <= w*h and bool(peak) == bool(changed) and 0 <= peak <= 1, 'LDR peak', k)
        check(0 <= float(r['mean_srgb_delta']) <= .0001 and 0 <= float(r['max_hdr_delta']) <= .005, 'image delta', k)
        check(0 <= int(r['peak']) <= n and 0 <= int(r['overflow']) <= count[m], 'grid range', k)
        if v == 'glass':
            check(int(r['glass_draws']) >= 2, 'missing glass', k)
        if v == 'sky' and m != 'clustered':
            check(int(r['peak']) == 0, 'non-empty sky', k)
    for k,r in probes.items():
        v,n,m = k
        baseline = probes[(v,n,'forward')]
        for c in ('visible', 'inside_sum', 'oriented_sum'):
            check(r[c] == baseline[c], 'changed '+c, k)
        observed, total = int(r['visible']), int(r['candidate_sum'])
        check(0 <= observed <= w*h and (observed == 0) == (v == 'sky'), 'surface coverage', k)
        check(near(float(r['mean_candidates']), total/max(1,observed)), 'mean candidates', k)
        check(0 <= int(r['oriented_sum']) <= int(r['inside_sum']) <= total <= n*observed, 'accepted lights', k)
        check(0 <= int(r['p95_candidates']) <= int(r['peak_candidates']) <= n, 'pixel quantile', k)
        overflow = int(r['overflow_pixels'])
        check(0 <= overflow <= observed and 0 <= int(r['guard_pixels']) <= observed, 'pixel fallback', k)
        check(not overflow or int(images[k+(1,)]['overflow']) > 0, 'overflow accounting', k)
        check(0 <= int(r['occupied_cells']) <= count[m] and 0 <= int(r['stored_indices']) <= count[m]*256, 'storage', k)
        if m == 'forward':
            check(total == observed*n and not overflow, 'reference loop', k)
        if v == 'stress' and m in ('grid','tile16','tile32'):
            check(overflow > 0, 'missing stress case', k)
    print(f'PASS {w}x{h}: {len(images)} image comparisons, {len(probes)} opaque-pixel probes')
    if not quick:
        summary = timings(directory, PATHS, 20 if archived else None)
        check(all((int(r['width']), int(r['height'])) == (w,h) for r in summary.values()), 'timing dimensions')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path, nargs='?')
    parser.add_argument('--quick', action='store_true')
    args = parser.parse_args()
    base = Path(__file__).resolve().parents[1] / 'docs' / 'paths'
    if args.directory:
        verify(args.directory, args.quick)
    else:
        verify(base / 'checks', True, True)
        if not args.quick:
            verify(base, False, True)
