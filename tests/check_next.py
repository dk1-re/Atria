"""Validate Atria 3.0 model, render and timing evidence using only the standard library."""
import argparse, csv, hashlib, json, math, statistics, sys
from collections import Counter
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
DOC=ROOT/'docs'/'next'
sys.path.insert(0,str(ROOT/'tools'))
from benchmark30 import SUITES, experiments

def require(value,msg):
    if not value:raise ValueError(msg)

def records(p):
    with p.open(encoding='utf-8-sig',newline='') as f:
        items=list(csv.DictReader(f))
    require(items and all(None not in r and None not in r.values() for r in items),f'Bad CSV {p}')
    for row in items:
        for k,v in row.items():
            require(v.strip().lower() not in ('nan','-nan','inf','-inf','infinity','-infinity'),f'{p} {k}')
    return items

def near(actual,expected,where):
    require(math.isclose(float(actual),float(expected),rel_tol=3.e-6,abs_tol=1.e-6),
            f'{where} value {actual} expected {expected}')

def q(rows,col,x=.5,interpolate=False):
    v=sorted(float(r[col]) for r in rows)
    if not interpolate:return v[math.ceil(len(v)*x)-1]
    i=x*(len(v)-1)
    return v[int(i)]+(v[math.ceil(i)]-v[int(i)])*(i-int(i))

def models():
    hashes={r['path']:r['sha256'] for r in records(ROOT/'tools'/'assets.csv')}
    for name,kind,shape,n,counts,epochs in [
        ('sr','sr',[25,32,16,4],1428,(168,24,50),48),
        ('visibility','visibility-residual',[16,16,8,1],417,(258,42,78),84)]:
        d=DOC/'learning'/name
        model=ROOT/'models'/(name+'.mlp')
        require(hashlib.sha256(model.read_bytes()).hexdigest().upper()==hashes[model.relative_to(ROOT).as_posix()],name+' checksum')
        w=model.read_text(encoding='ascii').split()
        require(w[:3]==['ATRIA_MLP','1',kind] and list(map(int,w[3:7]))==shape,name+' model header')
        require(len(w)-7==n==sum((x+1)*y for x,y in zip(shape,shape[1:])),name+' parameter count')
        require(all(math.isfinite(float(x)) and abs(float(x))<=64 for x in w[7:]),name+' malformed weights')
        split=records(d/'split.csv')
        by_group=Counter(v['split'] for v in split)
        require(by_group==dict(zip(('train','validation','test'),counts)),name+' split count')
        require(len({(r['scene'],r['index']) for r in split})==len(split),name+' repeated frame ID')
        for row in split:
            require((row['split']=='test')==(row['scene'].removesuffix('-still') in {'night','studio','duet'}),
                    name+' held-out layouts')
            for key,value in row.items():
                if key.endswith('sha256'):require(len(value)==64 and int(value,16)>0,'Bad image hash')
        train=records(d/'history.csv')
        require([int(r['epoch']) for r in train]==list(range(1,epochs+1)),name+' training log')
        best=max(train,key=lambda r:float(r['val_psnr_db']))
        results=records(d/'scores.csv')
        require([r['split'] for r in results]==['validation','test'],name+' evaluation splits')
        require(all(r['selected_epoch']==best['epoch'] for r in results),name+' best checkpoint')
        near(results[0]['psnr_db'],best['val_psnr_db'],name+' validation score')
        for entry in results:
            size=4096 if name=='sr' else 8192
            require(int(entry['samples'])==by_group[entry['split']]*size,name+' sample count')
            require(float(entry['psnr_db'])>float(entry['base_psnr_db']),name+' patch metric')
        print(f"PASS {kind}   {n} weights, {len(split)} source pairs, epoch {best['epoch']}")

def benchmark(folder,group):
    configs={
      'aa':('aa.csv','aa-samples.csv',('aa','track'),8,32),
      'motion':('motion-summary.csv','motion-track.csv',('method','track'),9,8),
      'sr':('sr.csv','sr-samples.csv',('method',),4,32),
      'rt':('ray.csv','ray-samples.csv',('filter',),5,24),
      'mirrors':('mirrors.csv','mirror-samples.csv',('method',),6,32),
      'frames':('frames.csv','frame-samples.csv',('track','method'),12,48),
      'vk':('subpasses.csv','samples.csv',('layout','mode'),4,96)}
    summary,details,identity,groups,size=configs[group]
    stats,raw=records(folder/summary),records(folder/details)
    key=lambda r:tuple(r[col] for col in identity)
    require(len(set(map(key,stats)))==len(stats)==groups,folder)
    require(Counter(map(key,raw))=={key(r):size for r in stats},str(folder)+' sample groups')
    vk=group=='vk'
    for stat in stats:
        where=f'{folder}/{key(stat)}'
        samples=[r for r in raw if key(r)==key(stat)]
        require(int(stat['frames'])==size,where)
        if not vk:require(stat['scene']==folder.name,where+' scene')
        idx='round' if vk else 'frame' if group=='motion' else 'index'
        start={'pan':0,'reverse':8,'hold':16}[stat['track']] if group=='motion' else 0
        require([int(r[idx]) for r in samples]==list(range(start,start+size)),where+' frame order')
        if not vk or stat['gpu_median_ms']:
            require(all(float(r['gpu_ms'])>0 for r in samples),where+' positive timers')
            near(stat['gpu_median_ms' if vk else 'gpu_ms'],q(samples,'gpu_ms',.5,vk),where)
            near(stat['gpu_p95_ms' if group=='aa' or vk else 'p95_ms'],q(samples,'gpu_ms',.95,vk),where)
        if vk:
            split=stat['mode']=='split'
            stride=16 if stat['layout']=='rgba8' else 32
            n=int(stat['width'])*int(stat['height'])
            require(int(stat['triangles'])==77232 and float(stat['output_stddev'])>12,where+' geometry')
            require(int(stat['logical_store_reload_bytes'])==(n*stride if split else 0),where+' traffic')
            require(int(stat['transient_g_buffers'])==(0 if split else 2),where+' transient')
            require(int(stat['max_rgb_difference'])<=1 and float(stat['mae'])<=.002,where+' pixel equivalence')
            require(all(int(r['order'])==((0 if split else 1)^(i&1)) for i,r in enumerate(samples)),where+' order')
            near(stat['cpu_submit_wait_median_ms'],q(samples,'cpu_submit_wait_ms',.5,True),where)
        if group=='motion':
            for field in ('mae','rmse','temporal_residual','over8_pct'):
                near(stat[field],statistics.mean(float(v[field]) for v in samples),where+' '+field)
            if stat['method']!='fxaa':require(all(int(r['history_age'])==int(r['frame'])+17 for r in samples),where+' history')
        if group=='frames':
            method=stat['method']
            factor=2 if method in ('linear2x','neural2x') else 1
            for axis in ('width','height'):
                dim=int(stat[axis])
                require(int(stat['input_'+axis])*factor==dim,where+' SR grid')
                expected=0 if method=='raster' else dim if method=='quality' else dim//2
                require(int(stat['ray_'+axis])==expected,where+' ray grid')
            near(stat['host_wait_inclusive_ms'],q(samples,'host_wait_inclusive_ms'),where)
            near(stat['host_p95_ms'],q(samples,'host_wait_inclusive_ms',.95),where)
            for r in samples:
                stages=('shadow_ms','depth_ms','cull_ms','ao_ms','shade_ms','post_ms')
                near(r['gpu_ms'],sum(float(r[k]) for k in stages),where+' GPU sum')
                require(float(r['cpu_submit_ms'])<=float(r['host_wait_inclusive_ms'])+.0001,where+' host timing')
        if group=='mirrors' and stat['method'].startswith('bvh'):
            require(0<=int(stat['offscreen_hits'])<=int(stat['hit_rays'])<=int(stat['ray_width'])*int(stat['ray_height']),where)
        if group=='rt':
            require(int(stat['spp'])==1 and int(stat['reference_spp'])==128,where+' sample budgets')
            require(0<=int(stat['penumbra'])<=int(stat['receivers']),where+' mask')
            for field in ('trace_ms','filter_ms','upsample_ms'):
                near(stat[field],statistics.median(float(r[field]) for r in samples),where+' '+field)
        if group=='sr':require(0<float(stat['ssim_blocks'])<=1.000001,where+' SSIM')
    return len(raw)

def track(folder):
    data=records(folder/'ray-track.csv')
    require(len(data)==48*5,folder)
    for i in range(48):
        block=[r for r in data if int(r['frame'])==i]
        require({r['filter'] for r in block}=={'raw','spatial','temporal','guided','neural'},folder)
        for field in ('receivers','partial','reference_spp','history_age','track'):
            require(len({v[field] for v in block})==1,(folder,field))
        for r in block:
            require(int(r['reference_spp'])==96 and int(r['history_age'])==i+1 and int(r['receivers'])>0,folder)
            require(r['track']==('pan' if i<18 else 'reverse' if i<36 else 'hold'),folder)
            require((not i and r['temporal_residual']=='') or (i and float(r['temporal_residual'])>=0),folder)
    return len(data)

def probes(folder):
    log=(folder/'atria.log').read_text(encoding='utf-8-sig')
    require('GL errors: 0' in log and 'PASS' in log,folder)
    if folder.name=='Aurora':
        require('2x neural CPU/GPU' in log and 'odd extent' in log,folder)
        return 0
    require('Shadow network' in log and 'moving TLAS' in log,folder)
    rows=records(folder/'traversal.csv')
    require([r['case'] for r in rows]==['static','moved','gallery'],folder)
    require(sum(int(r['rays']) for r in rows)==684,folder)
    require(all(int(r['mismatches'])==int(r['distance_mismatches'])==0 for r in rows),folder)
    if folder.name=='Aurelia':require(int(rows[-1]['cutout_triangles'])>0,folder)
    r=records(folder/'offscreen.csv')[0]
    require(int(r['direct_pixels'])==0 and int(r['reflected_pixels'])==int(r['outside_pixels'])>0,folder)
    require(float(r['ssr_change'])<.01 and float(r['ray_change'])>.1,folder)
    return 0

def published():
    for variant,count in [('full',53),('studio',41)]:
        log=(DOC/'tests'/(variant+'.txt')).read_text(encoding='utf-8')
        require(f'100% tests passed, 0 tests failed out of {count}' in log and log.count('   Passed')==count,variant)
    print('PASS release test records')

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',type=Path,nargs='?',help='Output folder from tools/benchmark30.py')
    parser.add_argument('--studio',action='store_true',help='Only validate portable scenes')
    parser.add_argument('--suite',nargs='+',choices=SUITES,default=SUITES)
    parser.add_argument('--models-only',action='store_true')
    args=parser.parse_args()
    models()
    if args.models_only:return
    d=args.folder or DOC/'data'
    if args.folder is None:published()
    runs=0
    samples=0
    studio=args.studio or (args.folder is not None and not (ROOT/'assets/Sponza/Sponza.gltf').is_file())
    for category,scene,flags in experiments(studio,False):
        if category not in args.suite:continue
        folder=d/category/scene
        meta=json.loads((folder/'run.json').read_text(encoding='utf-8'))
        require(len(meta['sha256'])==64,folder)
        actual=[v for v in meta['args'] if v!='--motion-frames']
        if studio:actual=[v.replace('scenes/next.json','scenes/studio-next.json') for v in actual]
        require(actual==flags,folder)
        if category=='track':samples+=track(folder)
        elif category=='checks':samples+=probes(folder)
        else:samples+=benchmark(folder,category)
        runs+=1
    print('PASS',runs,'runs,',samples,'timing or quality records, matching presets and independent checks')

if __name__=='__main__': main()
