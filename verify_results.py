"""Recompute headline measurements from the bundled raw samples (Python 3.10+)."""
from csv import DictReader
from pathlib import Path
from math import ceil
from statistics import mean

DOCS = Path(__file__).resolve().parent / 'docs'


def rows(path):
    with (DOCS / path).open(encoding='utf-8-sig', newline='') as file:
        yield from DictReader(file)


def gpu_p95(scene, version):
    times = []
    # Match the release benchmark: pool two runs before taking a nearest rank.
    for run in ('r01', 'r02'):
        sample = f'performance/data/match/{scene}/{run}/{version}/frame-samples.csv'
        values = [float(r['gpu_ms']) for r in rows(sample)
                  if r['track'] == 'moving' and r['method'] == 'balanced']
        assert len(values) == 120, (scene, run, version)
        times.extend(values)
    return sorted(times)[ceil(len(times)*0.95)-1]


def compare_versions():
    for scene, reference in [('Orbit', 5.8), ('Aurora', 8.4), ('Aurelia', 8.0)]:
        old, new = (gpu_p95(scene, v) for v in ('v30', 'v31'))
        change = (1.0-new/old) * 100
        assert round(change, 1) == reference, (scene, change)
        print(f'{scene}: GPU P95 {old:.2f} -> {new:.2f} ms ({change:.1f}% less)')


def compare_shadows():
    for scene, reference in [('Orbit', 1.68), ('Aurora', 2.32)]:
        track = list(rows(f'next/data/track/{scene}/ray-track.csv'))
        scores = []
        for method in ('guided', 'neural'):
            frames = [row for row in track if row['filter'] == method]
            assert len(frames) == 48 and all(int(r['reference_spp']) == 96 for r in frames)
            scores.append(mean(float(r['psnr_db']) for r in frames))
        delta = scores[1] - scores[0]
        assert round(delta, 2) == reference, (scene, delta)
        print(f'{scene}: visibility PSNR {scores[0]:.2f} -> {scores[1]:.2f} dB (+{delta:.2f} dB)')


if __name__ == '__main__':
    compare_versions()
    compare_shadows()
