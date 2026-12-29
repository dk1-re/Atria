"""Recalculate the 1.5 measurements from raw CSV files. No external dependencies."""
import sys
sys.dont_write_bytecode = True
import argparse
from math import isfinite
from pathlib import Path
from itertools import product
from collections import defaultdict
from check_paths import VIEWS, LIGHTS, check, read, unique, near, case, timings, quantile

MODES = ('box', 'frustum', 'visible', 'compact')
DIAGNOSTIC = ('full', 'no_point', 'no_pcf', 'base_only')
SUB = ('sky_ms', 'geometry_ms', 'opaque_ms', 'transparent_ms', 'resolve_ms')


def stages(directory, summary, size):
    rows = read(directory, 'path-samples.csv')
    values = defaultdict(list)
    for r in rows:
        k = case(r)
        parts = [float(r[f]) for f in SUB]
        check(all(isfinite(x) and x >= 0 for x in parts), 'bad substage', k)
        check(near(sum(parts), float(r['shading_ms'])), 'incomplete stage', k)
        check(0 <= float(r['local_shadow_ms']) <= float(r['shadow_ms']) + 1e-7, 'shadow time', k)
        for f,x in zip(SUB, parts):
            values[k,f].append(x)
    for k,r in summary.items():
        check((int(r['width']), int(r['height'])) == size, 'size', k)
        for f in SUB:
            check(near(float(r[f]), quantile(values[k,f], .5)), 'median '+f, k)


def verify(directory, quick, archived=False):
    modes = ('forward',) + MODES
    cases = set(product(VIEWS, LIGHTS, modes, [1]))
    cases.update(product(VIEWS, [512], modes, [4]))
    if quick:
        for view, n, aa in [('stress',2048,1), ('limited',512,1), ('unlit',0,1), ('sky',128,1),
                            ('glass',30,1), ('glass',30,4)]:
            cases.update((view,n,m,aa) for m in modes)
    images = unique(read(directory, 'path-checks.csv'), lambda r: case(r)+(int(r['aa']),), cases)
    probes = unique(read(directory, 'path-coverage.csv'), case, {k[:3] for k in cases if k[3] == 1})
    sizes = {(int(r['width']), int(r['height'])) for r in [*images.values(), *probes.values()]}
    check(len(sizes) == 1, 'mixed image dimensions')
    w, h = sizes.pop()
    if archived:
        check((w, h) == ((389, 223) if quick else (1280,720)), 'unexpected archived dimensions')
    for k,r in images.items():
        v,n,m,aa = k
        cells = 0 if m == 'forward' else 12960
        check(int(r['cells']) == cells and 0 <= int(r['overflow']) <= cells, 'physical grid', k)
        changed, peak = int(r['changed_pixels']), int(r['max_srgb_delta'])
        check(0 <= changed <= w*h and bool(peak) == bool(changed) and 0 <= peak <= 1, 'RGB peak', k)
        check(0 <= float(r['mean_srgb_delta']) <= .0001 and 0 <= float(r['max_hdr_delta']) <= .005, 'image delta', k)
        check(0 <= int(r['peak']) <= n, 'grid range', k)
        if v == 'glass':
            check(int(r['glass_draws']) >= 2, 'missing glass', k)
        if v == 'sky' and m in ('visible', 'compact'):
            check(int(r['peak']) == 0, 'non-empty sky', k)
    for k,r in probes.items():
        v,n,m = k
        baseline = probes[v,n,'forward']
        for c in ('visible', 'inside_sum', 'oriented_sum'):
            check(r[c] == baseline[c], 'changed '+c, k)
        observed, total = int(r['visible']), int(r['candidate_sum'])
        check(0 <= observed <= w*h and (observed == 0) == (v == 'sky'), 'surface coverage', k)
        check(near(float(r['mean_candidates']), total/max(1,observed)), 'mean candidates', k)
        check(0 <= int(r['oriented_sum']) <= int(r['inside_sum']) <= total <= n*observed, 'accepted lights', k)
        check(0 <= int(r['p95_candidates']) <= int(r['peak_candidates']) <= n, 'pixel quantile', k)
        overflow, guard = int(r['overflow_pixels']), int(r['guard_pixels'])
        check(0 <= overflow <= observed and 0 <= guard <= observed, 'pixel fallback', k)
        check(not overflow or int(images[k+(1,)]['overflow']) > 0, 'overflow accounting', k)
        limit = 3 if v == 'limited' and m == 'compact' else 12960
        check(0 <= int(r['occupied_cells']) <= limit and 0 <= int(r['stored_indices']) <= limit*256, 'storage', k)
        if m == 'forward':
            check(total == observed*n and not overflow and not guard, 'reference loop', k)
        if v == 'limited' and m == 'compact':
            check(guard > 0, 'missing capacity fallback', k)
        if v == 'stress' and m == 'box':
            check(overflow > 0, 'missing list overflow', k)
    print(f'PASS {w}x{h}: {len(images)} image comparisons, {len(probes)} opaque-pixel probes')
    if quick:
        return
    count = 24 if archived else None
    stages(directory, timings(directory, MODES, count), (w,h))
    d = directory / 'diagnostic'
    stages(d, timings(d, DIAGNOSTIC, count, ('default','near','glass'), (512,)), (w,h))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path, nargs='?')
    parser.add_argument('--quick', action='store_true')
    args = parser.parse_args()
    base = Path(__file__).resolve().parents[1] / 'docs' / 'tuning'
    if args.directory:
        verify(args.directory, args.quick)
    else:
        verify(base / 'checks', True, True)
        if not args.quick:
            verify(base, False, True)
