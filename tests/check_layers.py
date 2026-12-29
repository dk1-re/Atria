"""Recompute layer benchmark summaries or check a standalone --layer-check run.

Usage: python tests/check_layers.py [directory] [--repeats 60] [--check-only]
The default checks both archived suites. Python 3.9+, standard library only.
"""
import argparse
import csv
import itertools
import math
from collections import defaultdict
from pathlib import Path

VIEWS = ('default', 'near', 'corridor', 'overhead')
COUNTS = (128, 512, 1024)
MODES = ('log', 'first')
STAGES = ('shadow', 'depth', 'cluster', 'ao_fog', 'shading', 'post')
CELLS, CAPACITY = 24 * 15 * 36, 256
ALL = set(itertools.product(VIEWS, COUNTS, MODES))


def check(ok, msg, key=''):
    if not ok:
        raise ValueError(f'{msg} {key}')


def rows(folder, name):
    with (folder / (name + '.csv')).open(encoding='utf-8-sig', newline='') as handle:
        return list(csv.DictReader(handle))


def case(row):
    return row['camera'], int(row['lights']), row['policy']


def unique(table, expected, with_msaa=False):
    index = {}
    for row in table:
        key = case(row) + ((int(row['samples']),) if with_msaa else ())
        check(key not in index, 'duplicate row', key)
        index[key] = row
    check(set(index) == expected, 'unexpected or missing cases', expected ^ set(index))
    return index


def percentile(sample, q):
    return sorted(sample)[math.ceil(len(sample)*q)-1]


def close(a, b):
    return math.isclose(a, b, rel_tol=2e-8, abs_tol=2e-7)


def verify(folder, check_only, repeats, archived):
    cases = ALL.copy()
    if check_only:
        cases.update(('default', 2048, p) for p in MODES)
    expected = {k+(1,) for k in cases} | {(v, 512, p, 4) for v in VIEWS for p in MODES}
    tests = unique(rows(folder, 'layers-checks'), expected, True)
    coverage = unique(rows(folder, 'coverage'), cases)
    sizes = {(int(row['width']), int(row['height'])) for row in coverage.values()}
    check(len(sizes) == 1, 'inconsistent dimensions')
    w, h = sizes.pop()
    check(w > 0 and h > 0, 'invalid size')
    if archived:
        check((w, h) == ((384, 216) if check_only else (1280, 720)), 'unexpected archived size')
    first = float(coverage[('default', 512, 'first')]['first_slice'])
    check(0.08 < first < 64 and (not archived or first == 1), 'unexpected first plane')

    def plane(row):
        expected_first = 0 if row['policy'] == 'log' else first
        check(float(row['first_slice']) == expected_first, 'mismatched first plane', case(row))

    for k, row in tests.items():
        plane(row)
        changed = int(row['changed_pixels'])
        peak = int(row['max_srgb_delta'])
        mean = float(row['mean_srgb_delta'])
        hdr = float(row['max_hdr_delta'])
        check(0 <= changed <= w*h and (changed > 0) == (peak > 0), 'pixel count', k)
        check(0 <= peak <= 1 and 0 <= mean <= .0001 and 0 <= hdr <= .005, 'image tolerance', k)
        check(changed <= mean*w*h*3 + .00001 <= 3*changed + .001, 'mean sRGB error', k)
        if archived:
            check(changed == 0 and hdr == 0, 'non-zero archived image error', k)
    for k, row in coverage.items():
        plane(row)
        n = k[1]
        v = int(row['surface_pixels'])
        near = int(row['near_pixels'])
        overflow = int(row['overflow_cells'])
        pixels = int(row['overflow_pixels'])
        occ = int(row['occupied_cells'])
        stored = int(row['stored_indices'])
        total = int(row['candidate_sum'])
        peak, p95 = int(row['peak_candidates']), int(row['p95_candidates'])
        hist = [int(row[f'slice_{i}']) for i in range(36)]
        check(0 <= near <= v <= w*h and v > 0, 'visible surfaces', k)
        check(sum(hist) == v and min(hist) >= 0, 'depth histogram', k)
        if k[2] == 'first' and first == 1:
            check(hist[0] == near, 'near coverage', k)
        check(0 <= overflow <= occ <= CELLS, 'cell counts', k)
        check(occ + overflow*(CAPACITY-1) <= stored <= occ*min(CAPACITY, n), 'index usage', k)
        check(0 <= pixels <= v and (not pixels or overflow > 0), 'fallback pixels', k)
        check(0 <= p95 <= peak <= n and (not pixels or peak == n), 'loop length', k)
        check(0 <= int(row['oriented_sum']) <= int(row['in_radius_sum']) <= total, 'accepted lights', k)
        check(pixels*n <= total <= peak*v and close(float(row['mean_candidates']), total/v),
              'mean candidates', k)
        if n == 2048:
            check(overflow > 0, 'missing overflow test', k)
        if archived and n <= 1024:
            check(overflow == 0, 'unexpected overflow in archived normal loads', k)
        ref = coverage[(k[0], n, 'log')]
        for col in ('surface_pixels', 'near_pixels', 'in_radius_sum', 'oriented_sum'):
            check(row[col] == ref[col], 'policy changed ' + col, k)
        check(hist == [int(coverage[(k[0], 128, k[2])][f'slice_{i}']) for i in range(36)],
              'light count changed depth coverage', k)
    print(f'PASS {w}x{h}, {len(tests)} reference comparisons, {len(cases)} pixel histograms')
    if check_only:
        return

    summary = unique(rows(folder, 'layers'), ALL)
    raw = rows(folder, 'layer-samples')
    groups = defaultdict(dict)
    if not repeats:
        samples = int(next(iter(summary.values()))['samples'])
        check(samples % 2 == 0, 'unpaired runs')
        repeats = samples//2
    check(1 <= repeats <= 500 and len(raw) == len(ALL)*repeats*2, 'frame count')
    cols = ('cpu', *STAGES, 'gpu')
    for row in raw:
        k = case(row)
        plane(row)
        run, i, order = map(int, (row['run'], row['iteration'], row['order']))
        check(k in ALL and run in (1, 2) and 0 <= i < repeats and order in (0, 1),
              'invalid timing record', k)
        check(MODES[order ^ (run-1) ^ (i & 1)] == k[2], 'pair order', k)
        check((run, i) not in groups[k], 'duplicate frame', k)
        t = {col: float(row[col + '_ms']) for col in cols}
        check(all(math.isfinite(x) and x >= 0 for x in t.values()) and t['gpu'] > 0,
              'invalid timing', k)
        check(close(sum(t[c] for c in STAGES), t['gpu']), 'GPU stage sum', k)
        groups[k][run, i] = t

    for k, row in summary.items():
        plane(row)
        frames = groups[k]
        check(len(frames) == int(row['samples']) == 2*repeats, 'incomplete run', k)
        for col in cols:
            values = [t[col] for t in frames.values()]
            for q, suffix in ((.5, '_ms'), (.95, '_p95_ms')):
                check(close(percentile(values, q), float(row[col+suffix])), 'incorrect ' + col+suffix, k)
        for run in (1, 2):
            med = percentile([frames[run, i]['gpu'] for i in range(repeats)], .5)
            check(close(med, float(row[f'run{run}_ms'])), 'run median', k)
    print(f'PASS {len(raw)} frames, {len(ALL)} paired summaries, CPU and GPU stage medians and P95')


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('directory', type=Path, nargs='?')
    cli.add_argument('--check-only', action='store_true')
    cli.add_argument('--repeats', type=int)
    args = cli.parse_args()
    doc = Path(__file__).resolve().parents[1] / 'docs'
    if args.directory is None:
        if not args.check_only:
            verify(doc, False, args.repeats or 60, True)
        verify(doc / 'layer-tests', True, None, True)
    else:
        verify(args.directory, args.check_only, args.repeats, False)
