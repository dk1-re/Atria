"""Sample DXGI local process usage after rendering the actual Atria presets.

The GPU may share system memory. These are per-process snapshots at a known
capture point, not memory limits, peak usage or a dedicated VRAM requirement.
The --capture option needs the Windows executable. CSV/log verification does not.
"""
import argparse
import csv
import hashlib
from pathlib import Path
import re
import subprocess

PROJECT = Path(__file__).resolve().parents[1]
CASES = (('lite', 540), ('balanced', 720), ('high', 720), ('balanced', 1080), ('high', 1080))
SETTINGS = {'lite': ['--aa','fxaa'],
            'balanced': ['--taa','--draw','mdi','--reflections','probes'],
            'high': ['--taa','--draw','hiz','--reflections','hybrid','--sun-shadow','pcss','--contact']}


def save(path, rows):
    with path.open('w', encoding='utf-8', newline='') as f:
        out = csv.DictWriter(f, fieldnames=list(rows[0]))
        out.writeheader()
        out.writerows(rows)


def layout(scenes):
    for trial in range(3):
        for pos in range(len(CASES)):
            tag, h = CASES[(pos+trial*2) % len(CASES)]
            for i, name in enumerate(scenes):
                yield dict(trial=trial+1, order=pos*len(scenes)+i+1, scene=name,
                           preset=tag, width=h*16//9, height=h)


def sample(log, r):
    if not log.strip().endswith('GL errors: 0') or 'ERROR:' in log:
        raise ValueError('Unsuccessful render')
    h, w, tag = r['height'], r['width'], r['preset']
    required = [f'Render target {w}x{h} samples=1', f"G-buffer compact | bytes {w*h*16}",
                'Render path: deferred', '\n'+r['scene']+': ', 'frame.png | ']
    if tag!='lite':
        required.extend(['Temporal AA | frames 16', 'GPU visibility | batches ',
                         'Reflections hybrid |' if tag=='high' else 'Reflections probes |'])
    if tag=='high':
        required.append('filter pcss | contacts 1')
    if tag=='lite' and any(k in log for k in ('Temporal AA |', 'GPU visibility |', 'Reflections ')):
        raise ValueError('Wrong lite flags')
    if any(k not in log for k in required):
        raise ValueError(f'Unexpected render settings for {r}')
    matches = re.findall(r'^DXGI local process bytes: (\d+)$', log, re.M)
    if len(matches)>1:
        raise ValueError('Expected a single sample')
    return dict(device=log.splitlines()[1], local_bytes=int(matches[0]) if matches else '')


def basename(r):
    return '{scene}-{preset}-{height}-{trial}'.format(**r)


def capture(folder):
    exe = PROJECT/'bin'/'Atria.exe'
    if not exe.exists():
        raise SystemExit('Compile or extract bin/Atria.exe first.')
    if folder.exists():
        raise SystemExit('Choose an unused folder.')
    folder.mkdir(parents=True)
    full = (PROJECT/'assets'/'Sponza'/'Sponza.gltf').is_file()
    gallery = PROJECT/'scenes'/('modern.json' if full else 'studio-modern.json')
    scenes = ['Aurora','Aurelia'] if full else ['Aurora']
    rows = []
    for r in layout(scenes):
        out = folder/basename(r)
        print('Rendering', out.name, flush=True)
        subprocess.run([str(exe), '--root', str(PROJECT), '--out', str(out), '--config', str(gallery),
                        '--scene', str(scenes.index(r['scene'])+1), '--path', 'deferred', '--gbuffer', 'compact',
                        '--width', str(r['width']), '--height', str(r['height']), '--capture',
                        *SETTINGS[r['preset']]], cwd=PROJECT, check=True,
                       creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        data = sample((out/'atria.log').read_text(encoding='utf-8-sig'), r)
        digest = hashlib.sha256((out/'frame.png').read_bytes()).hexdigest()
        rows.append(dict(**r, **data, png_sha256=digest))
    save(folder/'samples.csv', rows)


def summarize(folder):
    with (folder/'samples.csv').open(encoding='utf-8-sig', newline='') as f:
        rows = list(csv.DictReader(f))
    scenes = ['Aurora'] if len(rows)==15 else ['Aurora','Aurelia']
    if len(rows)!=len(scenes)*15 or len({v['device'] for v in rows})!=1:
        raise ValueError('Incomplete or mixed-device run')
    for expected, r in zip(layout(scenes), rows):
        base = folder/basename(expected)
        data = sample((base/'atria.log').read_text(encoding='utf-8-sig'), expected)
        if any(r[k]!=str(v) for k,v in {**expected,**data}.items()):
            raise ValueError(f'Row or DXGI log disagrees for {base.name}')
        img = base/'frame.png'
        if not re.fullmatch('[a-f0-9]{64}', r['png_sha256']) or (
           img.exists() and hashlib.sha256(img.read_bytes()).hexdigest()!=r['png_sha256']):
            raise ValueError(f'PNG digest disagrees for {base.name}')
    result = []
    for scene in scenes:
        for tag,h in CASES:
            group = [r for r in rows if (r['scene'],r['preset'],r['height'])==(scene,tag,str(h))]
            used = sorted(int(v['local_bytes']) for v in group if v['local_bytes'])
            complete = len(used)==3
            result.append(dict(scene=scene, preset=tag, width=h*16//9, height=h, valid=len(used),
                               min_bytes=used[0] if complete else '', median_bytes=used[1] if complete else '',
                               max_bytes=used[2] if complete else '', distinct_png=len({r['png_sha256'] for r in group})))
    return result


if __name__=='__main__':
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument('folder',type=Path)
    args.add_argument('--capture',action='store_true')
    cfg = args.parse_args()
    target = cfg.folder.resolve()
    if cfg.capture:
        capture(target)
    summary = summarize(target)
    save(target/'summary.csv', summary)
    for entry in summary:
        mb = entry['median_bytes']
        print(entry['scene'], entry['preset'], entry['height'], f'{mb/2**20:.1f} MiB' if mb!='' else 'DXGI unavailable',
              '| distinct renders', entry['distinct_png'])
    print('PASS verified',len(summary)*3,'process logs')
