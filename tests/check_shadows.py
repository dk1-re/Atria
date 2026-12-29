"""Verify the per-frame shadow records with Python's standard library."""
from collections import defaultdict
from math import ceil, isclose, isfinite
from pathlib import Path
import csv
import sys

def read(base, name):
    with (base / name).open(encoding='utf-8-sig', newline='') as src:
        return list(csv.DictReader(src))

def check(ok, message):
    if not ok:
        raise ValueError(message)

def percentile(values, fraction):
    return sorted(values)[ceil(len(values)*fraction)-1]

def verify_mask(row, field):
    masks=[int(row['mask_'+str(i)]) for i in range(1,5)]
    n=int(row['active'])
    check(0<=n<=4 and n<=int(row['budget']),'invalid active count')
    check(int(row['d24_bytes'])==n*6*384*384*3,'shadow payload')
    check(all(0<=m<64 for m in masks) and not any(masks[n:]),'face outside live cube')
    check(sum(bin(m).count('1') for m in masks)==int(row[field]),'mask disagrees with face count')
    for key in ('dxgi_local_bytes','dxgi_nonlocal_bytes'):
        if row[key]:
            check(int(row[key])>=0,'negative allocation')

def main(base):
    if (base/'shadow-checks.csv').exists():
        checks=read(base,'shadow-checks.csv')
        cases={s['operation']:s for s in checks}
        check(len(cases)==len(checks)==39,'incomplete shadow coverage')
        for row in checks:
            verify_mask(row,'faces')
            check(row['different_texels']==row['different_channels']=='0','stale shadow sample')
        for name,faces in {'budget0':0,'budget2':12,'budget4':24,'static':0,'camera':0,'radiance':0,
                         'lights512':0,'source':6,'radius':6,'disabled':0,'whole_motion':12,'inside':6}.items():
            check(int(cases[name]['faces'])==faces,'unexpected invalidation '+name)
        check(int(cases['offscreen_moved']['glass'])==0 and 0<int(cases['offscreen_moved']['faces'])<12,'offscreen')
        print('PASS',len(cases),'cache vs full redraw pairs, all depth texels and final color channels')
    if not (base/'shadow-samples.csv').exists():
        check((base/'shadow-checks.csv').exists(),'no shadow results')
        return
    raw=read(base,'shadow-samples.csv')
    summary=read(base,'shadow-benchmark.csv')
    key=lambda row:(row['case'],int(row['budget']),row['policy'])
    groups=defaultdict(list)
    for row in raw:
        groups[key(row)].append(row)
        verify_mask(row,'point_faces')
        times=[float(row[k]) for k in ('point_ms','shadow_ms','frame_ms')]
        check(all(isfinite(v) for v in times) and 0<=times[0]<=times[1]<=times[2],'shadow timing order')
        check(row['budget']==row['active'] and int(row['lights'])==30,'light or cube count')
        if row['case']=='static' or row['budget']=='0':
            check(int(row['point_faces'])==0,'cold frame leaked into static measurement')
        if row['case']=='offscreen':
            check(int(row['visible_lenses'])==0,'offscreen caster visible')
    matrix={(s,b,p) for s in ('static','moving','offscreen') for b in (0,2,4) for p in ('cube','faces')}
    check(set(groups)==set(map(key,summary))==matrix and len(summary)==18,'bad case matrix')
    fields=(('point_ms','point_ms',.5),('point_p95_ms','point_ms',.95),('shadow_ms','shadow_ms',.5),
            ('frame_ms','frame_ms',.5),('frame_p95_ms','frame_ms',.95))
    for row in summary:
        case,budget,policy=key(row)
        g=groups[key(row)]
        n=int(row['count'])
        check([int(v['iteration']) for v in g]==list(range(n)),'iteration sequence')
        check(int(row['comparisons'])==(n+7)//8,'endpoint comparisons')
        for field,raw_field,q in fields:
            value=percentile([float(v[raw_field]) for v in g],q)
            check(isclose(value,float(row[field]),rel_tol=1.e-6),field)
        for column,field in [('faces_mean','point_faces'),('draws_mean','point_draws')]:
            check(isclose(sum(int(v[field]) for v in g)/n,float(row[column]),rel_tol=1.e-6),column)
        check(all(v['d24_bytes']==row['d24_bytes'] for v in g),'D24 allocation size')
        if policy=='faces':
            other=groups[(case,budget,'cube')]
            check([v['time'] for v in g]==[v['time'] for v in other],'trajectory mismatch')
            check(all(int(a['point_faces'])<=int(b['point_faces']) for a,b in zip(g,other)),'extra cached draw')
    print('PASS',len(raw),'shadow samples in',len(groups),'groups, masks, paired trajectory, medians and P95')
    print('DXGI local segment readings:',sum(bool(r['dxgi_local_bytes']) for r in raw),'of',len(raw))

if __name__=='__main__':
    main(Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]/'docs')
