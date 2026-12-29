"""Pool the three independent runs of the same 24-frame camera track. No third-party packages."""
import argparse
from collections import defaultdict
import subprocess
import csv
from math import ceil, isclose, isfinite
from pathlib import Path
from statistics import mean

DEFAULT = Path(__file__).resolve().parents[1]/'docs'/'submission'
KEYS = ('scene','track','preset','mode')
COSTS = ('cpu_ms','gpu_ms','sync_ms','shadow_ms','depth_ms','shade_ms','post_ms')


def getdata(path):
    with path.open(encoding='utf-8-sig', newline='') as f:
        return list(csv.DictReader(f))


def key(row):
    return tuple(row[k] for k in KEYS)


def percentile(data, column, fraction=.5):
    values = sorted(float(row[column]) for row in data)
    return values[ceil(fraction*len(values))-1]


def merge(root, height, device):
    expected = {('Harbor',track,'street',mode) for track in ('0','1') for mode in ('cpu','mdi','hiz')}
    def gallery(scene):
        return {(scene,'1',preset,'hiz' if preset=='high' else 'mdi') for preset in ('base','balanced','high')}
    expected |= gallery('Aurora')
    summaries = defaultdict(list)
    all_frames = defaultdict(list)
    for trial in ('A','B','C'):
        path = (root if trial=='A' else root/'retests'/trial)/str(height)
        rows = getdata(path/'submission.csv')
        raw = getdata(path/'submission-samples.csv')
        log = (path/'atria.log').read_text(encoding='utf-8-sig').strip()
        modes = expected | (gallery('Aurelia') if len(rows)==12 else set())
        if not log.endswith('GL errors: 0') or 'ERROR:' in log or len(log.splitlines()) < 2:
            raise ValueError(f'Incomplete log in {path}')
        if (tuple(log.splitlines()[:2]), len(modes)) != device:
            raise ValueError(f'Device, build, driver or gallery changed at {path}')
        if (len(rows)!=len(modes) or set(map(key,rows))!=modes or len(raw)!=24*len(modes)
                or set(map(key,raw))!=modes):
            raise ValueError(f'Incomplete trial {trial} at {height}p')
        for row in rows:
            relevant = [s for s in raw if key(s)==key(row)]
            if (sorted(int(s['frame']) for s in relevant)!=list(range(24)) or int(row['frames'])!=24
                    or int(row['height'])!=height or int(row['width'])!=height*16//9):
                raise ValueError(row)
            for s in relevant:
                if any(not isfinite(float(s[k])) or float(s[k])<0 for k in COSTS+('atmosphere_ms','cull_ms')):
                    raise ValueError(f'Invalid timing in {path}')
                cost=sum(float(s[k+'_ms']) for k in ('shadow','depth','cull','atmosphere','shade','post'))
                if not isclose(cost,float(s['gpu_ms']),rel_tol=1e-7,abs_tol=1e-6):
                    raise ValueError(f'GPU timer mismatch in {path}')
            for col in COSTS+('gpu_p95_ms',):
                q = percentile(relevant,'gpu_ms',.95) if col=='gpu_p95_ms' else percentile(relevant,col)
                if not isclose(q,float(row[col]),rel_tol=2e-5,abs_tol=1e-6):
                    raise ValueError(f'Summary mismatch in {path}: {col}')
            if not isfinite(float(row['queued_ms'])) or float(row['queued_ms'])<=0:
                raise ValueError(f'Invalid queued timing in {path}')
            summaries[key(row)].append(row)
            all_frames[key(row)].extend(relevant)
    for id_, group in summaries.items():
        fields = [k for k in group[0] if k not in COSTS+('gpu_p95_ms','queued_ms')]
        if len(group)!=3 or any(len({r[k] for r in group})!=1 for k in fields):
            raise ValueError(f'Configuration or visibility changed across trials at {id_}')
        samples = all_frames[id_]
        out = group[0].copy()
        for col in COSTS:
            out[col] = percentile(samples,col)
        out['gpu_p95_ms'] = percentile(samples,'gpu_ms',.95)
        out['queued_ms'] = mean(float(row['queued_ms']) for row in group)
        out['frames'] = len(samples)
        for run,row in zip(('A','B','C'),group):
            out['gpu_'+run] = row['gpu_ms']
            out['queued_'+run] = row['queued_ms']
        yield out


def merged(root=DEFAULT):
    root=Path(root)
    device = (tuple((root/'720'/'atria.log').read_text(encoding='utf-8-sig').splitlines()[:2]),
              len(getdata(root/'720'/'submission.csv')))
    return [r for size in (720,1080) for r in merge(root,size,device)]


def capture(root):
    project = Path(__file__).resolve().parents[1]
    exe = project/'bin'/'Atria.exe'
    if not exe.is_file():
        raise SystemExit('Run build.cmd first.')
    if root.exists():
        raise SystemExit(f'Choose a new folder. Refusing to overwrite {root}.')
    root.mkdir(parents=True)
    def run(folder,*args):
        print('Capturing',folder,flush=True)
        subprocess.run([str(exe),'--root',str(project),'--out',str(folder),*args],
                       cwd=project,check=True,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
    run(root/'tests','--gpu-check')
    for base in (root,root/'retests'/'B',root/'retests'/'C'):
        for h in (720,1080):
            run(base/str(h),'--gpu-bench','--width',str(h*16//9),'--height',str(h),'--repeats','24')


def write(path,data):
    with path.open('w',encoding='utf-8',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=list(data[0]))
        writer.writeheader()
        writer.writerows(data)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',nargs='?',default=DEFAULT,type=Path,help='One folder with 720, 1080 and retests/B and retests/C')
    parser.add_argument('--capture',action='store_true',help='First run the engine in a NEW folder')
    parser.add_argument('--output',type=Path,help='Destination for CSVs. Defaults to FOLDER/pooled')
    args=parser.parse_args()
    folder=args.folder.resolve()
    if args.capture:
        capture(folder)
    data=merged(folder)
    target=args.output or folder/'pooled'
    target.mkdir(parents=True,exist_ok=True)
    write(target/'series.csv',data)
    for height in (720,1080):
        write(target/f'submission-{height}.csv',[r for r in data if int(r['height'])==height])
    print(f'PASS {sum(int(row["frames"]) for row in data):,} samples in {len(data)} groups')
    print('For the offline report, select both submission-*.csv files in',target)
