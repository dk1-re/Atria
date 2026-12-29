"""Turn a completed --layer-bench directory into a standalone local report.

Usage: python tools/layer_report.py captures/layer-bench
No external modules, servers or network access are needed.
"""
import argparse
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.dont_write_bytecode = True
sys.path.insert(0, str(ROOT / 'tests'))
import check_layers as checks


def report(folder, archived=False):
    checks.verify(folder, False, 60 if archived else None, archived)
    images = 'layers/' if archived else ''
    log = 'layers.log' if archived else 'atria.log'
    logs = (folder / log).read_text(encoding='utf-8-sig', errors='replace').splitlines()
    gpu = next((s.split(' / ', 1)[0] for s in logs if ' / 4.' in s), 'OpenGL 4.5')
    if not all(any(s.startswith(t) for s in logs) for t in ('PASS 32 image comparisons', 'GL errors: 0')):
        raise ValueError('The GPU log is incomplete or contains an error')
    coverage = {checks.case(r): r for r in checks.rows(folder, 'coverage')}
    samples = {checks.case(r): r for r in checks.rows(folder, 'layers')}
    tests = checks.rows(folder, 'layers-checks')
    width, height = (int(next(iter(coverage.values()))[k]) for k in ['width', 'height'])
    cases = {}
    for view in checks.VIEWS:
        for n in checks.COUNTS:
            name = f'{view}-{n}'
            for suffix in ('', '-log', '-first'):
                image = folder / images / f'{name}{suffix}.png'
                with image.open('rb') as f:
                    header = f.read(24)
                if header[:8] != b'\x89PNG\r\n\x1a\n' or struct.unpack('>II', header[16:24]) != (width, height):
                    raise ValueError(f'Unexpected screenshot {image.name}')
            cases[name] = []
            for mode in checks.MODES:
                key = (view, n, mode)
                row = coverage[key]
                record = {col: float(t) for col, t in samples[key].items() if col.endswith('_ms')}
                for col in ['surface_pixels', 'near_pixels', 'p95_candidates', 'peak_candidates',
                            'overflow_cells', 'overflow_pixels', 'occupied_cells', 'stored_indices']:
                    record[col] = int(row[col])
                record['mean_candidates'] = float(row['mean_candidates'])
                record['hist'] = [int(row[f'slice_{i}']) for i in range(36)]
                cases[name].append(record)
    return dict(w=width, h=height, gpu=gpu, tests=len(tests), log=log, images=images, cases=cases,
                samples=int(next(iter(samples.values()))['samples']),
                first=float(samples[('default', 512, 'first')]['first_slice']),
                peak=max(int(t['max_srgb_delta']) for t in tests),
                hdr=max(float(t['max_hdr_delta']) for t in tests))


def write(folder, archived=False):
    data = report(folder, archived)
    payload = json.dumps(data, ensure_ascii=False, separators=(',', ':'), allow_nan=False)
    payload = payload.replace('<', r'\u003c').replace('>', r'\u003e').replace('&', r'\u0026')
    layout = ROOT / 'docs' / 'layers.html'
    if not layout.is_file():
        layout = ROOT / 'tools' / 'layers-template.txt'
    template = layout.read_text(encoding='utf-8')
    mark = '<script id="records" type="application/json">'
    head, rest = template.split(mark)
    _, tail = rest.split('</script>', 1)
    if not archived:
        head = re.sub(r'<nav id="docLinks">.*?</nav>', '', head, count=1)
    html = head + mark + payload + '</script>' + tail
    target = folder / ('layers.html' if archived else 'report.html')
    target.write_text(html, encoding='utf-8')
    print('Report written to', target)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    args = parser.parse_args()
    write(args.directory)
