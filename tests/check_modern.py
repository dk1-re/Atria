"""Independent checks for native Atria captures and percentile calculations. Python 3.9+."""
import argparse
from collections import Counter
import csv
from hashlib import sha256
from math import ceil, isclose, isfinite
from pathlib import Path
import struct
import zlib

ROOT = Path(__file__).resolve().parents[1]
DOC = ROOT / 'docs'


def check(ok, message):
    if not ok:
        raise ValueError(str(message))


def table(path):
    with path.open(newline='', encoding='utf-8-sig') as source:
        rows = list(csv.DictReader(source))
    check(rows and all(None not in r and None not in r.values() for r in rows), path)
    return rows


def success(folder):
    log = (folder / 'atria.log').read_text(encoding='utf-8-sig')
    check('ERROR:' not in log and log.strip().endswith('GL errors: 0'), folder)
    return log


def png(path, w, h):
    data = path.read_bytes()
    check(data[:8] == b'\x89PNG\r\n\x1a\n' and len(data) > 100, path)
    check(struct.unpack_from('>II', data, 16) == (w, h), path)
    offset = 8
    while offset < len(data):
        n = int.from_bytes(data[offset:offset+4], 'big')
        end = offset + n + 12
        check(end <= len(data), path)
        check(zlib.crc32(data[offset+4:end-4]) == int.from_bytes(data[end-4:end], 'big'), path)
        offset = end
    check(data[-8:-4] == b'IEND', path)
    return sha256(data).hexdigest()


def recalc(summary, samples, keys, index='frame', columns=('cpu_ms', 'gpu_ms')):
    def key(r):
        return tuple(r[k] for k in keys)

    check(len({key(r) for r in summary}) == len(summary), 'Duplicate summary')
    check({key(r) for r in summary} == {key(r) for r in samples}, 'Unknown sample set')
    for r in summary:
        batch = [v for v in samples if key(v) == key(r)]
        check(sorted(int(v[index]) for v in batch) == list(range(int(r['frames']))), key(r))
        for col in (*columns, 'gpu_p95_ms'):
            column = 'gpu_ms' if col == 'gpu_p95_ms' else col
            ordered = sorted(float(v[column]) for v in batch)
            check(all(isfinite(x) and x >= 0 for x in ordered), col)
            q = .95 if col == 'gpu_p95_ms' else .5
            value = ordered[ceil(q * len(ordered))-1]
            check(isclose(value, float(r[col]), rel_tol=2e-5, abs_tol=1e-6),
                  f'{key(r)} {col}: {value} versus {r[col]}')


def submission(folder, images):
    folder = Path(folder)
    audit = folder / 'tests'
    log = success(audit)
    checks = table(audit / 'gpu-check.csv')
    full = any(r['case'] == 'cutout' for r in checks)
    expected = 76 if full else 72
    check(len(checks) == expected and 'no lost winners' in log, log[-400:])
    check({r['path'] for r in checks} == {'forward','tiled','clustered','deferred'}, 'Missing GPU pipeline')
    total = 0
    cases = Counter()
    for r in checks:
        key = (r['case'], r['path'], r['samples'], r['frame'])
        cases[key + (r['mode'],)] += 1
        n = int(r['checked_samples'])
        check(n == 387*219*int(r['samples']), r)
        total += n
        check(int(r['rgb_peak']) <= 1 and float(r['hdr_peak']) <= .005, r)
        check(int(r['candidates']) == sum(int(r[k]) for k in ('frustum','occluded','retained')), r)
        if r['mode'] == 'mdi':
            check(int(r['occluded']) == 0, r)
        if r['case'] == 'glass':
            check(int(r['glass_calls']) >= 2, r)
    check(all(count == 1 and cases[key[:-1]+('mdi',)] == cases[key[:-1]+('hiz',)] for key, count in cases.items()), cases)
    check(f'{total} samples' in log, 'Different sample count')
    if full:
        check('PASS direct GPU topology transitions' in log, 'Missing topology test')
    if 'camera and rigid motion replays' in log:
        runs=table(audit/'motion-runs.csv')
        count=len(runs)//18
        expected={(i,j,m) for i in range(count) for j in range(9) for m in ('mdi','hiz')}
        check(1<count<=500 and len(runs)==len(expected), 'Incomplete replay set')
        check({(int(v['run']),int(v['frame']),v['mode']) for v in runs}==expected, 'Missing motion step')
        for v in runs:
            check(int(v['locations'])==387*219 and int(v['different_vectors'])==0, v)
            check(0<=int(v['rgb_peak'])<=1 and 0<=float(v['hdr_peak'])<=.005, v)
            check(0<=int(v['changed_pixels'])<=int(v['locations']), v)
        check(f'PASS {count} camera and rigid motion replays' in log, 'Missing motion replay completion')
        print(f'Motion: {count} runs, {len(runs):,} frame pairs, '
              f'{sum(int(v["changed_pixels"]) for v in runs):,} changed RGB pixels')
    if 'edge replays of ' in log:
        edges=table(audit/'edge-runs.csv')
        cameras=('day','night') if full else ('studio',)
        positions=table(audit/'sample-positions.csv')
        check(len(positions)==4*len(cameras), '4x sample positions')
        for name in cameras:
            pts=[v for v in positions if v['case']==name]
            check([int(v['lane']) for v in pts]==list(range(4)), pts)
            check(all(0<=float(v[k])<=1 for k in ('x','y') for v in pts), pts)
            if images:
                png(audit/f'edge-{name}.png',*( (389,223) if name=='night' else (387,219) ))
        count=len(edges)//(3*len(cameras))
        modes=('cpu','mdi','hiz')
        expected=Counter((c,i,k) for c in cameras for i in range(count) for k in modes)
        check(0<count<=500 and all(f'PASS {count} edge replays of {c} ' in log for c in cameras), 'Missing edge tests')
        check(Counter((r['case'],int(r['run']),r['mode']) for r in edges)==expected, 'Duplicate or missing edge frame')
        for r in edges:
            night=r['case']=='night'
            w,h=(389,223) if night else (387,219)
            check((int(r['width']),int(r['height']),int(r['locations']))==(w,h,w*h*4), r)
            check(int(r['all_lights'])==int(night and (3*int(r['run'])+modes.index(r['mode']))%2==1), r)
            check(0<=int(r['changed_pixels'])<=w*h and 0<=int(r['rgb_peak'])<=1 and 0<=float(r['hdr_peak'])<=.005, r)
        print(f'4x edges: {len(edges):,} frame pairs, {sum(int(v["locations"]) for v in edges):,} samples')
    print(f'Geometry: {len(checks)} comparisons, {total:,} sample locations, '
          f'{sum(int(r["changed_pixels"]) for r in checks):,} changed RGB pixels')
    for size in ('tests','720','1080'):
        group = folder / size
        if not group.is_dir() and size != 'tests':
            continue
        success(group)
        rows, raw = table(group / 'submission.csv'), table(group / 'submission-samples.csv')
        w,h = {'tests':(387,219),'720':(1280,720),'1080':(1920,1080)}[size]
        recalc(rows, raw, ('scene','track','preset','mode'), columns=('cpu_ms','gpu_ms','sync_ms','shadow_ms','depth_ms','shade_ms','post_ms'))
        check(len(rows) == (6 if size == 'tests' else 12 if full else 9), 'Quality matrix')
        for r in raw:
            cost = sum(float(r[k+'_ms']) for k in ('shadow','depth','cull','atmosphere','shade','post'))
            check(isclose(cost, float(r['gpu_ms']), rel_tol=1e-7, abs_tol=1e-6), r)
        for r in rows:
            check((int(r['width']),int(r['height'])) == (w,h), r)
            check(all(isfinite(float(r[k])) and float(r[k]) > 0 for k in ('cpu_ms','gpu_ms','sync_ms','queued_ms')), r)
            check(int(r['candidates']) == sum(int(r[k]) for k in ('frustum','occluded','retained')), r)
            check((r['mode']=='hiz') == (int(r['depth_chain_bytes']) > 0), r)
            if r['scene'] == 'Harbor':
                check(r['preset']=='street' and int(r['candidates'])==953, r)
                calls = int(r['retained']) if r['mode']=='cpu' else 2
                check(int(r['depth_calls']) == int(r['color_calls']) == calls, r)
                check((int(r['occluded']) > 0) == (r['mode']=='hiz'), r)
            else:
                check(r['scene'] in ('Aurora','Aurelia') and r['preset'] in ('base','balanced','high'), r)
            if images and (r['scene'] != 'Harbor' or r['track']=='0'):
                png(group / f"{r['scene']}-{r['preset']}-{r['mode']}.png", w, h)
        street = [r for r in rows if r['preset']=='street']
        for track in ('0','1'):
            trio = {r['mode']:r for r in street if r['track']==track}
            check(set(trio)=={'cpu','mdi','hiz'}, trio)
            check(trio['cpu']['retained']==trio['mdi']['retained'], 'Frustum changed')
            check(len({r['frustum'] for r in trio.values()})==1, 'Frustum mismatch')
        if images:
            maps = [png(group / f'map-{k}.png',640,640) for k in ('mdi','hiz')]
            check(maps[0] != maps[1], 'Identical maps')
            if all(int(r['changed_pixels']) == 0 for r in street):
                hashes = {png(group / f'Harbor-street-{k}.png',w,h) for k in ('cpu','mdi','hiz')}
                check(len(hashes)==1, 'City PNGs disagree')
        print(f'{w}x{h}: {len(rows)} modes, {len(raw)} raw timings and all percentiles matched')


def series(root=DOC / 'submission'):
    import sys
    sys.path.insert(0,str(ROOT/'tools'))
    from merge_submissions import merged
    for d in ('B','C'):
        for h in ('720','1080'):
            folder = root/'retests'/d/h
            success(folder)
            recalc(table(folder/'submission.csv'),table(folder/'submission-samples.csv'),
                   ('scene','track','preset','mode'),columns=('cpu_ms','gpu_ms','sync_ms','shadow_ms','depth_ms','shade_ms','post_ms'))
    expected = [{k:str(v) for k,v in row.items()} for row in merged(root)]
    if root == DOC / 'submission':
        actual = table(root/'series.csv')
        check(actual==expected and len(actual)==24, 'Combined timing discrepancy')
    if (root/'pooled').is_dir():
        check(table(root/'pooled/series.csv')==expected, 'Invalid pooled results')
        for height in ('720','1080'):
            result = table(root/'pooled'/f'submission-{height}.csv')
            check(result==[r for r in expected if r['height']==height], 'Invalid display export')
    print(f'PASS three rounds, {len(expected)*72:,} frame records and {len(expected)} combined summaries')


def regressions():
    data=DOC/'submission'
    original=table(data/'motion-before.csv')
    bad=sum(int(r['different_vectors']) for r in original)
    check(bad==8 and len(original)==41 and sum(int(r['changed_pixels']) for r in original)==92,
          'Incomplete early reprojection record')
    current=table(data/'motion-final.csv')+table(data/'motion-ranges.csv')
    check([r['case'] for r in current]==['first','static','rigid','camera','separated','stopped'], current)
    for r in current:
        check(0<=float(r['max_px'])<.06 and 0<=float(r['max_depth_m'])<.12, r)
        check(0<=float(r['mean_px'])<.006 and float(r['mean_px'])<=float(r['max_px']), r)
        check(0<=int(r['moving'])<=int(r['visible']), r)
        if r['case'] in ('separated','rigid','camera'):
            check(int(r['moving'])>1000 and int(r['rejected'])>100, r)
        else:
            check(int(r['moving'])==0, r)
    log=success(data/'tests')
    check('PASS 300 camera and rigid motion replays' in log, 'Missing long motion test')
    replays=table(data/'tests'/'motion-runs.csv')
    check(len(replays)==5400 and all(int(r['changed_pixels'])==int(r['different_vectors'])==0
                                  and float(r['hdr_peak'])==0 for r in replays), 'Motion stability')
    color=table(data/'single-event.csv')
    check(len(color)==1 and int(color[0]['different_vectors'])==0 and int(color[0]['rgb_peak'])==52, color)
    for case in table(data/'single.csv'):
        label=case['version']
        logs=table(data/'interpolation'/('single-'+label+'.csv'))
        check(len(logs)==int(case['frames'])==13500, 'Missing fixed-reference run')
        check(all(int(v['frame'])==i%9 and int(v['mode'])==i//9%3 and int(v['run'])==i//27
                  and int(v['owners'])==0 for i,v in enumerate(logs)), 'Fixed-reference order or ownership')
        check(sum(int(v['rgb'])>0 for v in logs)==int(case['changed_frames']),case)
        for key,field in [('rgb','rgb_pixels'),('material','material_pixels'),('colors','color_pixels'),('velocity','changed_vectors')]:
            check(sum(int(v[key]) for v in logs)==int(case[field]),case)
        for key,field in [('peak','peak_rgb'),('hdr','peak_hdr')]:
            check(max(float(v[key]) for v in logs)==float(case[field]),case)
    single=table(data/'single.csv')
    check([r['version'] for r in single]==['before','after'] and int(single[0]['material_pixels'])==2, single)
    check(all(float(v)==0 for k,v in single[1].items() if k not in ('version','frames')), single[1])
    cases=table(data/'interpolation'/'single-material.csv')
    check({int(r['owner0']) for r in cases}=={40881,52020} and all(r['owner0']==r['owner1']
          and r['z0']==r['z1'] and r['material0']!=r['material1'] for r in cases), cases)
    def point(v):
        return (float(v['offset_x']),float(v['offset_y']))
    figure=table(data/'pixel.csv')
    tri=[point(v) for v in figure if v['type']=='vertex']
    def area(a,b,c):
        return (a[0]-c[0])*(b[1]-c[1])-(a[1]-c[1])*(b[0]-c[0])
    signed=area(*tri)
    check(.058<.5*abs(signed)<.059, 'Projected triangle')
    samples=table(data/'tests'/'sample-positions.csv')
    for v in figure:
        if v['type']=='vertex':
            continue
        covered=all(area(tri[i],tri[(i+1)%3],point(v))*signed>=0 for i in range(3))
        check(covered==bool(int(v['covered'])),v)
        if v['type']=='sample':
            [raw]=[r for r in samples if r['case']=='day' and r['lane']==v['index']]
            check(point(v)==(float(raw['x']),float(raw['y'])) and covered==(v['index']=='0'),v)
        else:
            check(point(v)==(.5,.5) and not covered,v)
    failed=table(data/'cutout-before.csv')
    check(len(failed)==1 and failed[0]['case']=='cutout-msaa' and failed[0]['changed_pixels']=='1', failed)
    edges=table(data/'tests'/'edge-runs.csv')
    check(len(edges)==3000 and all(int(r['changed_pixels'])==0 and float(r['hdr_peak'])==0 for r in edges),
          'Missing full edge stability result')
    methods=table(data/'interpolation.csv')
    check(len(methods)==12 and len({(r['method'],r['mode']) for r in methods})==12, 'Interpolation cases')
    for method,errors in (('pixel_center',4),('centroid',3),('sample',1),('mesh',0)):
        raw=table(data/'interpolation'/(method+'.csv'))
        check(len(raw)==1500 and [int(v['index']) for v in raw]==list(range(1500)), method)
        check(sum(int(v['color']) for v in raw)==errors and all(v['surface']=='0' for v in raw), method)
        for k,mode in enumerate(('cpu','mdi','hiz')):
            subset=raw[k::3]
            check(all(int(v['mode'])==k for v in subset), method)
            [row]=[r for r in methods if r['method']==method and r['mode']==mode]
            check(len(subset)==int(row['frames'])==500, row)
            for name,field in [('surface','different_surfaces'),('material','different_materials'),
                               ('color','different_sample_colors'),('rgb','different_rgb_pixels')]:
                check(sum(int(v[name]) for v in subset)==int(row[field]), row)
            for name in ('rgb','hdr'):
                check(max(float(v['peak' if name=='rgb' else 'hdr']) for v in subset)==float(row[name+'_peak']),row)
        if errors:
            detail=table(data/'interpolation'/(method+'-diff.csv'))
            check(len(detail)==errors, method)
            for v in detail:
                check(v['owner']==v['ref_owner']=='131079' and v['z0']==v['z1'], v)
                ref=list(map(float,v['reference_material'].split()))
                actual=list(map(float,v['current_material'].split()))
                check(len(ref)==len(actual)==16 and sum(x!=y for x,y in zip(ref,actual))==int(v['material_changes'])>0,v)
    def key(row):
        return tuple(row[k] for k in ('view','lights','mode','pruning','width','height'))
    previous=table(data/'msaa-before.csv')
    check(len(previous)==1 and int(previous[0]['list_changed_samples'])==1 and
          int(previous[0]['list_rgb_peak'])==7, 'Early MSAA observation')
    direct=table(data/'msaa.csv')
    reuse=table(data/'lighting-replay.csv')
    fields=('list_changed_samples','list_changed_pixels','list_rgb_peak','list_hdr_peak')
    cases=Counter(map(key,direct))
    check(len(direct)==126 and all(n==1 for n in cases.values()) and cases==Counter(map(key,reuse)),
          'Expected 126 corresponding 4x cases')
    check(key(previous[0]) in cases, 'Missing 4x rerun')
    for r in direct:
        check(all(float(r[k])==0 for k in (*fields,'depth_id_errors','mixed_changed','sky_changed','guarded_changed')), r)
    for r in reuse:
        check(int(r['locations'])==4*int(r['width'])*int(r['height']), r)
        check(all(float(r[k])==0 for k in ('depth_id_errors','changed_samples','changed_pixels','rgb_peak','hdr_peak')), r)
    again=table(data/'msaa-retests.csv')
    check(Counter((int(r['run']),key(r)) for r in again)==Counter((i,k) for i in range(1,7) for k in cases),
          'Incomplete full 4x reruns')
    for r in again:
        check(int(r['samples'])==4 and all(float(r[k])==0 for k in fields), r)
    import sys
    sys.path.insert(0,str(ROOT/'tools'))
    from preset_memory import summarize
    snapshots = summarize(data/'residency')
    check(len(snapshots)==10 and all(r['valid']==3 and r['min_bytes']>0 for r in snapshots),
          'Incomplete process memory measurements')
    check(all(r['distinct_png']==1 for r in snapshots), 'Fresh-process frame changed across trials')
    check([{k:str(v) for k,v in r.items()} for r in snapshots]==table(data/'residency'/'summary.csv'),
          'Process memory summary disagrees with DXGI logs')
    print('Memory: 30 fresh process captures checked against driver reports')
    from edge_cost import measure
    cost=[{k:str(v) for k,v in row.items()} for row in measure(data/'cost')]
    check(cost==table(data/'cost'/'edge-cost.csv'), 'Edge cost statistics')
    print('1x: 13,500 fixed-reference frame pairs per version. 4x: verified 1,344 timed frames')
    print(f'4x: {len(again)} reruns, {len(direct)} new frame pairs and {len(reuse)} fixed G-buffer pairs verified')


def historical(images):
    for name, stem, keys, idx in (
        ('temporal','aa',('aa','track'),'index'),
        ('reflections','reflection',('layout','mode'),'frame'),
        ('sun','sun',('track','filter','contact'),'frame')):
        root = DOC / name
        success(root / 'tests')
        for height in (720,1080):
            path = root / str(height)
            success(path)
            rows = table(path / ('reflections.csv' if stem=='reflection' else stem+'.csv'))
            raw = table(path / (stem+'-samples.csv'))
            check(len(rows)==8, path)
            recalc(rows,raw,keys,idx)
            if images:
                count = 0
                for photo in path.glob('*.png'):
                    png(photo, height*16//9, height)
                    count += 1
                check(count >= {'aa':9,'reflection':8,'sun':7}[stem], path)
            print(f'{stem} {height}p: verified {len(raw)} samples')
    directions = table(DOC/'temporal/tests/motion.csv')
    check({r['case'] for r in directions} == {'first','static','rigid','camera'}, directions)
    check(max(float(r['max_px']) for r in directions) < .08, 'Reprojection error')
    intervals = table(DOC/'reflections/tests/depth.csv')
    check(sum(int(r['intervals']) for r in intervals)==294536, 'Pyramid coverage')
    check(max(float(r['max_error']) for r in intervals) < 1e-5, 'Depth error')
    trace = table(DOC/'reflections/tests/traversal.csv')[0]
    check(trace['hits']==trace['reference'] and float(trace['steps'])<float(trace['linear_steps']), trace)
    radii = [float(r['mean_radius_m']) for r in table(DOC/'sun/tests/penumbra-test.csv')]
    check(radii[0] < radii[2] < radii[1], radii)
    layers = table(DOC/'sun/tests/cascade-fit.csv')
    check(len(layers)==12 and max(float(r['max_abs_ndc']) for r in layers)<1, 'Cascade coverage')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder', type=Path, nargs='?', help='Folder written by benchmark-gpu.cmd')
    parser.add_argument('--data-only',action='store_true',help='Check a CSV-only archive')
    parser.add_argument('--history-only',action='store_true')
    args=parser.parse_args()
    if args.folder is None:
        historical(not args.data_only)
        if not args.history_only:
            regressions()
    if not args.history_only:
        target = args.folder or DOC/'submission'
        check(all((target / s / 'submission.csv').is_file() for s in ('720','1080')), 'Missing benchmark results')
        submission(target, not args.data_only)
        if args.folder is None or (target / 'retests').exists():
            series(target)
    print('PASS modern render checks')
