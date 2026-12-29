"""Validate --msaa-check or a single --msaa-bench run. No arguments verifies the release."""
from pathlib import Path
import argparse
import hashlib
import json
import sys
from itertools import product
from math import isfinite
sys.dont_write_bytecode=True
from check_paths import read, unique, check, VIEWS, timings
from check_tuning import stages
from check_deferred import verify_png
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from msaa_data import dataset

FORMATS=('quality','compact')
RATES=('full','shared','adaptive')
MODES=('clustered',)+tuple('_'.join(p) for p in product(FORMATS,RATES))
SIZES=((1280,720),(1920,1080))


def scenarios(quick,studio):
    cases={('studio',4,'box')}
    if quick:
        cases.add(('sky',0,'box'))
    if not studio:
        cases.update(product(VIEWS,(128,1024),('box',)))
        cases.add(('glass',128,'box'))
        if quick:
            cases.update([('stress',2048,'box'),('unlit',0,'box'),('embers',30,'box'),('limited',128,'compact')])
            for policy in ('frustum','visible','compact'):
                cases.update([('variant',512,policy),('lens',128,policy)])
    return cases


def key(r):
    return r['view'],int(r['lights']),r['pruning']


def verify(d,quick=False,studio=False,archive=None,images=True):
    cases=scenarios(quick,studio)
    cover=unique(read(d,'coverage.csv'),key,cases)
    results=unique(read(d,'msaa.csv'),lambda r:(*key(r),r['mode']),{(*c,m) for c in cases for m in MODES[1:]})
    sizes={(int(r['width']),int(r['height'])) for r in list(cover.values())+list(results.values())}
    check(len(sizes)==1,'mixed resolutions')
    size=w,h=sizes.pop()
    n=w*h
    check(not quick or size==(389,223),'check resolution')
    check(not archive or size==archive,'archived resolution')
    for k,c in cover.items():
        sky,uniform,partial,edges,total,guarded,shared,adaptive,glass=(int(c[x]) for x in
            ('sky','uniform','silhouettes','intersections','covered_samples','guarded','shared_evaluations','adaptive_evaluations','glass_draws'))
        check(sky+uniform+partial+edges==n==int(c['pixels']) and min(sky,uniform,partial,edges)>=0,'coverage partition',k)
        check(partial<=total-4*(uniform+edges)<=3*partial,'missing samples',k)
        check((k[0]=='sky')==(sky==n),'sky coverage',k)
        check(0<=guarded<=uniform and shared==total-3*uniform and adaptive==shared+3*guarded,'evaluation counts',k)
        if k[0] in ('glass','studio','lens'):
            check(glass>=2,'missing glass draws',k)
        if k[1]==0:
            check(guarded==0,'shadow coverage without lights',k)
        for mode in MODES[1:]:
            row=results[(*k,mode)]
            fmt,rate=mode.split('_')
            check(int(row['samples'])==4 and int(row['glass_draws'])==glass,'sampling or glass',mode)
            check(int(row['material_bytes'])==n*4*(32 if fmt=='quality' else 16),'MRT size',mode)
            check(int(row['stencil_bytes']) in ((0,) if rate=='full' else (n*4,n*16)),'stencil size',mode)
            for field in ('depth_id_errors','mixed_changed','sky_changed','guarded_changed'):
                check(int(row[field])==0,field,k)
            for field in ('list_changed_samples','list_changed_pixels','list_rgb_peak','list_hdr_peak'):
                check(float(row[field])==0 if quick else row[field]=='',field,k)
            limits={'full':0,'shared':uniform,'adaptive':uniform-guarded}
            check(0<=int(row['changed_samples'])<=limits[rate]*4,'protected samples changed',k)
            if k[0]=='stress':
                check(int(row['overflow'])>0,'overflow path untested')
            if k[0]=='limited':
                check(int(row['active'])>int(row['slots'])==3,'fallback path untested')
            for kind in ('forward','full'):
                changed,mean,p95,p99,peak,over,rmse,hdr=values=[float(row[kind+'_'+x]) for x in
                    ('changed','mean','p95','p99','peak','over4','rmse','hdr')]
                check(all(isfinite(v) and v>=0 for v in values),'invalid errors',k)
                check(over<=changed<=n and p95<=p99<=peak<=255 and mean<=peak and rmse<=hdr+1e-7,'error range',k)
                if k[0]=='sky' or (kind=='full' and rate=='full'):
                    check(not any(values),'self reference or sky changed',k)
                if kind=='full' and rate=='adaptive':
                    # Validate the foreground error budget separately from the protected samples.
                    check(p99<=4 and mean<=.25,'large sharing error',k)
    print(f'PASS {len(cover)} coverage partitions, {len(results)} 4x comparisons, '+('all-light samples' if quick else 'per-sample preservation'))
    if quick:
        return
    summary=timings(d,MODES,21 if archive else None,cases={(v,l) for v,l,p in cases})
    stages(d,summary,size)
    for k,r in summary.items():
        check(float(r['opaque_ms'])>0 and (k[2]=='clustered' or float(r['geometry_ms'])>0),'incomplete timing',k)
    if not images:
        return
    photos=['studio-4'] if studio else ['studio-4','glass-128','default-1024']
    for prefix in photos:
        for name in (*MODES,'coverage'):
            verify_png(d/f'{prefix}-{name}.png',size)
        for fmt,rate in product(FORMATS,RATES[1:]):
            verify_png(d/f'{prefix}-{fmt}_{rate}-delta.png',size)
    print(f'PASS {len(photos)*12} full-size images')


def verify_memory(root,images):
    data=read(root,'memory.csv')
    rows=unique(data,lambda r:(int(r['height']),int(r['trial']),int(r['order'])),
                set(product((720,1080),range(1,4),range(7))))
    for w,h in SIZES:
        n=w*h
        for i in range(3):
            for j in range(7):
                r=rows[h,i+1,j]
                m=MODES[(i*3+j)%len(MODES)]
                check(int(r['width'])==w and r['mode']==m and int(r['samples'])==4,'process order',m)
                size=0 if m=='clustered' else 128 if m.startswith('quality') else 64
                check(int(r['color_bytes'])==n*size and int(r['owner_bytes'])==int(r['depth_stencil_bytes'])==n*16,'attachments',m)
                check(int(r['hdr_bytes'])==n*32 and int(r['resolved_hdr_and_depth_bytes'])==n*12,'HDR buffers',m)
                stencil=n*(4 if m.endswith(('adaptive','shared')) else 0)
                check(int(r['classification_bytes']) in (stencil,4*stencil),'classification size',m)
                check(r['dxgi_process_local_bytes']=='' or int(r['dxgi_process_local_bytes'])>0,'DXGI sample',m)
        for mode in MODES:
            hashes={r['png_sha256'] for r in data if r['mode']==mode and int(r['height'])==h}
            check(len(hashes)==1 and len(next(iter(hashes)))==64,'process mismatch',mode)
            if images:
                digest=hashlib.sha256((root/str(h)/f'default-1024-{mode}.png').read_bytes()).hexdigest()
                check(digest in hashes,'benchmark vs process image',mode)
    print('PASS 42 process measurements and 14 deterministic frames')


def archive():
    d=ROOT/'docs/msaa'
    images=not (d/'csv-only.txt').is_file()
    verify(d/'checks',quick=True)
    for size in SIZES:
        verify(d/str(size[1]),archive=size,images=images)
    verify_memory(d,images)
    for w,h,layout,rate,lights in ((1280,720,'quality','full',512),(1920,1080,'compact','adaptive',128)):
        rows=read(d/f'recheck{h}','sample-check.csv')
        check(len(rows)==1,'missing sample probe')
        r=rows[0]
        check((int(r['width']),int(r['height']),r['layout'],r['lighting'],int(r['lights']))==
              (w,h,layout,rate,lights),'sample probe options')
        check(0<int(r['covered_samples'])<=int(r['samples_checked'])==4*w*h,'sample coverage')
        check(int(r['surface_errors'])==int(r['light_errors'])==0,'per-sample error')
    if images:
        text=(d/'measurements.js').read_text(encoding='utf-8-sig').strip()
        prefix='window.atriaMS='
        check(text.startswith(prefix) and text.endswith(';'),'offline data file')
        check(json.loads(text[len(prefix):-1])==dataset(d),'report data vs CSV')
    print('PASS Atria 1.6.1 MSAA release data')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('directory',nargs='?',type=Path)
    p.add_argument('--quick',action='store_true',help='Verify --msaa-check instead of --msaa-bench')
    p.add_argument('--studio',action='store_true',help='Check a run without the optional Sponza model')
    args=p.parse_args()
    if args.directory:
        verify(args.directory,args.quick,args.studio)
    else:
        archive()
