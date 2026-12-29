"""Validate captured data without a GPU or external packages. Use --build for CTest artifacts."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
STAGES=['shadow','depth','cull','ao','shade','post']
PASSES='maps depth lists atmosphere sky gbuffer sun_ray denoise sun_resolve lighting copy_mips mirror_ray gloss composite glass resolve taa grade upscale'.split()
KEYS='index time_s level input_w input_h ray_w ray_h stride spp scale_mode'.split()

def read(path):
    with path.open('r',encoding='utf-8-sig',newline='') as f:return list(csv.DictReader(f))

def quantile(rows,k,q):
    return sorted(float(r[k]) for r in rows)[math.ceil(q*len(rows))-1]

def close(a,b,t=1e-4):
    assert abs(float(a)-float(b))<=t,(a,b)

def components(r,names,prefix=''):
    numbers=[float(r[prefix+k+'_ms']) for k in names]
    assert all(math.isfinite(x) and x>=0 for x in numbers)
    close(sum(numbers),r['gpu_ms'])

def replay(a,b):
    assert len(a)==len(b)
    for ra,rb in zip(a,b):
        for k in KEYS:
            assert ra[k]==rb[k],(k,ra[k],rb[k])

def samples(path):
    s=read(path/'summary.csv')[0]
    a=read(path/'samples.csv')
    assert len(a)==int(s['frames'])+16
    assert len([k for k in a[0] if k.startswith('step_')])==19*int(s['detailed'])
    for i,r in enumerate(a):
        assert int(r['index'])==i-16 and int(r['serial'])==i+1
        components(r,STAGES)
        if int(s['detailed']):components(r,PASSES,'step_')
        step=int(r['stride'])
        assert int(r['texture_bytes'])>0 and int(r['buffer_bytes'])>0
        for axis,k in zip(['w','h'],['width','height']):
            internal=int(r['input_'+axis]);external=int(s[k])
            assert internal>0 and internal<=external
            assert int(r['ray_'+axis])==(math.ceil(internal/step) if step else 0)
            if int(r['scale_mode'])==0:assert internal==external
            elif int(r['scale_mode'])==4:
                assert s['adaptive']=='1'
                assert any(internal==(external*units+7)//8 for units in range(4,8))
            else:assert internal==(external+1)//2
    measured=a[16:]
    for target,key,q in [('gpu_p50_ms','gpu_ms',.5),('gpu_p95_ms','gpu_ms',.95),('cpu_p50_ms','cpu_submit_ms',.5),
                         ('host_p50_ms','host_wait_inclusive_ms',.5),('host_p95_ms','host_wait_inclusive_ms',.95)]:
        close(quantile(measured,key,q),s[target])
    assert sum(r['level']!=t['level'] for r,t in zip(measured,measured[1:]))==int(s['changes'])
    assert sum(float(r['gpu_ms'])>float(s['budget_ms']) for r in measured)==int(s['over_budget'])
    assert max(int(r['texture_bytes'])+int(r['buffer_bytes']) for r in a)<=int(s['logical_peak_bytes'])
    return a

def storage(path):
    r=read(path/'memory.csv')
    assert len(r)==12 and int(r[-1]['reuses'])==10 and int(r[-1]['avoided_stores'])==70
    warm=r[1:]
    for key in ('texture_stores','buffer_stores','texture_bytes','buffer_bytes'):
        assert len({x[key] for x in warm})==1,(path,key)
    for x in warm:
        assert int(x['active_grid_bytes'])==7*int(x['aliased_bytes'])
        assert 0<int(x['spare_grid_bytes'])<=16*1024**2
    assert int(warm[-1]['buffer_updates'])>int(warm[0]['buffer_updates'])
    target=read(path/'target-switch.csv')
    off=[r for r in target if r['cache']=='0']
    on=[r for r in target if r['cache']=='1']
    assert len(off)==len(on)==8
    for i,(a,b) in enumerate(zip(off,on)):
        assert int(b['cache_hits'])==i and 0<int(b['cache_bytes'])<=48*1024**2
        assert int(a['cache_bytes'])==0
        assert (a['input_w'],a['input_h'])==(b['input_w'],b['input_h'])
        if i:assert int(a['stores'])>int(b['stores'])

def profile(path):
    rows=read(path)
    assert 4<=len(rows)<=120
    for r in rows:components(r,PASSES)
    assert len({r['serial'] for r in rows})==len(rows)
    assert all(int(x['serial'])<int(y['serial']) for x,y in zip(rows,rows[1:]))
    return rows

def builds(path):
    p=lambda name:path/('performance_'+name)
    for case in ['breakdown','legacy','raster','sr']:samples(p(case))
    a=samples(p('adaptive'));b=samples(p('replay'))
    replay(a,b)
    assert (p('replay')/'frames.rgba').read_bytes()==(p('adaptive')/'frames.rgba').read_bytes()
    for r in a:
        assert [int(r[k]) for k in ('input_w','input_h','stride','level')]==[343,192,4,3]
    storage(p('storage'))
    trace=read(p('control')/'controller.csv')
    assert len(trace)==240 and all(int(r['level'])==0 for r in trace[:48])
    assert max(int(r['level']) for r in trace[48:100])==6 and int(trace[-1]['level'])==0
    for name in ('performance','all-stages','compact'):
        profile(p('overlay')/(name+'.csv'))
    print('PASS exact replay, 19 stages, reconstruction, async HUD, storage, hysteresis test artifacts')

def combined(data,summary):
    assert len(data)==summary['n']
    for field,key,q in [('gpu_ms','gpu',.5),('gpu_ms','p95',.95),('cpu_submit_ms','cpu',.5),
                        ('host_wait_inclusive_ms','host',.95)]:
        close(quantile(data,field,q),summary[key],1e-5)
    assert sum(float(x['gpu_ms'])>float(summary.get('target',33.3)) for x in data)==summary['over']
    close(quantile(data,'gpu_ms',.99),summary['p99'],1.e-5)
    longest=max(range(len(data)),key=lambda i:float(data[i]['gpu_ms']))
    assert summary['slowest']==longest
    close(data[longest]['gpu_ms'],summary['maximum'])
    if 'level' in data[0]:
        assert sum(int(x['input_w'])==1280 and int(x['input_h'])==720 for x in data)==summary['native']
        actual={k:sum(r['level']==k for r in data) for k in set(r['level'] for r in data)}
        assert actual==summary['levels']

def release_data(path):
    """Check the published evidence, independently of the report generator."""
    metadata=path.parent
    docs=json.loads((metadata/'measurements.json').read_text('utf-8'))
    assert list(docs) in (['Orbit','Aurora'],['Orbit','Aurora','Aurelia'])
    builds=json.loads((metadata/'tests/binaries.json').read_text('utf-8'))
    exe=builds['full']['Atria.exe']
    for mode in ('full','studio'):
        folder=path/'checks'/('' if mode=='full' else mode)
        storage(folder)
        for name in ('performance','compact','all-stages'):profile(folder/(name+'.csv'))
        trace=read(folder/'controller.csv')
        assert len(trace)==240 and trace[-1]['level']=='0'
        assert max(int(x['level']) for x in trace[48:100])==6
    for scene,obj in docs.items():
        def source(suite,run,kind):return path/suite/scene/f'r{run:02d}'/kind
        def rows(suite,run,kind):
            folder=source(suite,run,kind)
            meta=json.loads((folder/'run.json').read_text('utf-8'))['key']
            assert meta['binary_sha256']==exe,folder
            assert 'GL errors: 0' in (folder/'atria.log').read_text('utf-8',errors='replace')
            a=read(folder/'samples.csv')[16:]
            assert len(a)==(500 if suite=='long' else 120)
            return a
        all_rows={'before':[],'fixed':[],'auto':[]}
        assert obj['name']==scene and obj['rounds']==obj['baselineRounds']==3
        for i in range(1,4):
            old=source('original',i,'v30')
            original=[x for x in read(old/'frame-samples.csv') if x['track']=='moving' and x['method']=='balanced']
            assert len(original)==120
            a=rows('timing',i,'fixed');b=rows('timing',i,'adaptive')
            for reference,fixed,adaptive in zip(original,a,b,strict=True):
                assert reference['index']==fixed['index']==adaptive['index']
                close(reference['time_s'],fixed['time_s'],1e-6)
                close(reference['time_s'],adaptive['time_s'],1e-6)
            for key,section in zip(all_rows,(original,a,b),strict=True):
                all_rows[key]+=section
                combined(section,obj['perRun'][i-1][key])
        for key,items in all_rows.items():combined(items,obj[key])
        assert source('original',1,'v30').joinpath('moving-balanced.png').read_bytes()==source('quality',1,'reference').joinpath('frame.png').read_bytes()
        for name in ('reference','fixed','adaptive'):rows('quality',1,name)
        for score in [s for s in read(path/'pixel-summary.csv') if s['scene']==scene]:
            assert obj['pixels'][score['comparison']]==score
        assert len(obj['pixels'])==2
        for name,version in [('reference','old'),('fixed','new')]:
            data=rows('detail',1,name)
            assert [p['key'] for p in obj['passes']]==PASSES
            for p in obj['passes']:
                close(p[version],quantile(data,'step_'+p['key']+'_ms',.5),1e-5)
        for name,sr in zip(('dual-reference','dual'),obj['sr'],strict=True):
            close(sr,quantile(rows('detail',1,name),'step_upscale_ms',.5),1e-5)
        ext=obj['extra']
        assert len(ext['order'])==2
        # Identical CLI switches and camera path with the 3.0 sweep harness.
        matching={}
        for i in (1,2):
            before,after=source('match',i,'v30'),source('match',i,'v31')
            config=[json.loads((p/'run.json').read_text('utf-8'))['key'] for p in (before,after)]
            original=json.loads((source('original',1,'v30')/'run.json').read_text('utf-8'))['key']
            assert config[0]==original
            assert config[1]['binary_sha256']==exe
            assert config[0]['options']==config[1]['options']
            a,b=[read(x/'frame-samples.csv') for x in (before,after)]
            assert len(a)==len(b)==1440
            for x,y in zip(a,b,strict=True):
                assert all(x[k]==y[k] for k in ('track','method','time_s','index'))
            for version,data in [('v30',a),('v31',b)]:
                for row in data:
                    key=(row['track'],row['method'],version)
                    matching.setdefault(key,[]).append(row)
                motion=[r for r in data if r['track']=='moving' and r['method']=='balanced']
                check=ext['order'][i-1][version]
                assert len(motion)==check['n']==120
                close(check['gpu'],quantile(motion,'gpu_ms',.5))
                close(check['p95'],quantile(motion,'gpu_ms',.95))
        diffs=read(path/'match'/scene/'image-diff.csv')
        assert len(diffs)==24
        assert {(row['run'],row['track'],row['preset']) for row in diffs}=={
            (run,track,preset) for run in ('r01','r02') for track,preset,_ in matching}
        for row in diffs:
            assert row['scene']==scene
            assert [int(row[k]) for k in ('width','height')]==[1280,720]
            diff,peak,total,over=(int(row[k]) for k in ('changed','peak','abs_sum','over8'))
            assert 0<=over<=diff<=1280*720 and 0<=peak<=255
            assert diff<=total<=diff*3*peak and (peak==0)==(diff==0)
            assert (peak>8)==(over>0)
            close(float(row['mae_rgb']),total/(3*1280*720),1.e-9)
            for version in ('v30','v31'):
                png=path/'match'/scene/row['run']/version/(row['track']+'-'+row['preset']+'.png')
                if png.exists() or png.name=='moving-balanced.png' and (path/'quality'/scene/'r01'/'reference'/'frame.png').exists():
                    assert hashlib.sha256(png.read_bytes()).hexdigest()==row['sha256_'+version],png
        assert len(matching)==24
        for (track,mode,version),data in matching.items():
            check=ext['matched'][track][mode][version]
            assert len(data)==check['n']==240
            for entry,key,part in [('gpu','gpu_ms',.5),('p95','gpu_ms',.95),('cpu','cpu_submit_ms',.5),('host','host_wait_inclusive_ms',.95)]:
                close(check[entry],quantile(data,key,part),1.e-5)
        pairs=ext['pair']
        assert len(pairs['runs'])==4
        for side,method in [('original','reference'),('optimized','fixed')]:
            group=[]
            for idx,entry in enumerate(pairs['runs'],1):
                dest=source('pair',idx,method)
                params=json.loads((dest/'run.json').read_text('utf-8'))['key']['options']
                assert '--perf-lite' in params and '--adaptive' not in params
                for flag in ('--classic-bvh','--classic-taa','--classic-ml'):
                    assert (flag in params)==(method=='reference')
                a=rows('pair',idx,method)
                assert all((x['level'],x['input_w'],x['input_h'],x['ray_w'],x['ray_h'])==('0','1280','720','640','360') for x in a)
                combined(a,entry[side])
                group+=a
            combined(group,pairs[side])
        assert len(ext['long'])==3
        for method in ('fixed','adaptive'):
            combined([x for i in (1,2,3) for x in rows('long',i,method)],ext['longPooled'][method])
        for number,trial in enumerate(ext['long'],1):
            for method in ('fixed','adaptive'):
                data=rows('long',number,method)
                stats=trial[method]
                combined(data,stats)
                assert stats['target']==33.3 and stats['final']==int(data[-1]['level'])
                assert stats['changes']==sum(x['level']!=y['level'] for x,y in zip(data,data[1:]))
        for suite,methods in [('still',['fixed','adaptive']),
                              ('stress',['ms25','ms16','seven-eighths','half'])]:
            for method in methods:
                samples=rows(suite,1,method)
                info=ext[suite][method]
                combined(samples,info)
                assert info['target']=={'ms25':25.,'ms16':16.7}.get(method,33.3)
                assert info['final']==int(samples[-1]['level'])
                assert info['changes']==sum(x['level']!=y['level'] for x,y in zip(samples,samples[1:]))
                if method in ('seven-eighths','half'):
                    assert {x['level'] for x in samples}==({'3'} if method=='seven-eighths' else {'6'})
        assert len(profile(path/'hud'/scene/'performance.csv'))==120
    print('PASS release metadata, original PNG, HUD, quality, isolated pairs, long run, stricter budgets and reported percentiles')

def evidence(path):
    timed=0;checks=0
    for dest in sorted(path.glob('*/*/r*/*/samples.csv')):
        a=samples(dest.parent);checks+=len(a)-16
    runs=sorted((path/'timing').glob('*/r*/adaptive'))
    assert runs
    for run in runs:
        folder=run.parent
        scene=folder.parent.name
        for method in ['fixed','adaptive']:
            directory=folder/method
            header=read(directory/'summary.csv')[0]
            assert header['scene']==scene and header['track']=='moving'
            assert header['adaptive']==str(int(method=='adaptive'))
            assert header['detailed']==header['readback']==header['replayed']=='0'
            timed+=int(header['frames'])
        capture=path/'quality'/scene/folder.name/'adaptive'
        if capture.is_dir():
            assert read(capture/'summary.csv')[0]['replayed']=='1'
            replay(read(run/'samples.csv'),read(capture/'samples.csv'))
            key=json.loads((capture/'run.json').read_text('utf-8'))['key']
            assert key['timing_sha256']==hashlib.sha256((run/'samples.csv').read_bytes()).hexdigest()
    for dest in sorted([*path.glob('original/*/r*/v30/frames.csv'),*path.glob('match/*/r*/v*/frames.csv')]):
        raw=read(dest.parent/'frame-samples.csv')
        for r in read(dest):
            rows=[x for x in raw if x['track']==r['track'] and x['method']==r['method']]
            assert len(rows)==int(r['frames'])
            for x in rows:components(x,STAGES)
            close(r['gpu_ms'],quantile(rows,'gpu_ms',.5));close(r['p95_ms'],quantile(rows,'gpu_ms',.95))
    if (path/'pixel-summary.csv').is_file():
        raw=read(path/'pixel-samples.csv')
        for r in read(path/'pixel-summary.csv'):
            rows=[x for x in raw if all(x[k]==r[k] for k in ('scene','run','comparison'))]
            assert len(rows)==int(r['frames'])
            assert [int(x['index']) for x in rows]==list(range(len(rows)))
            for key in ('mae','block_ssim_y','temporal_mae'):
                values=[float(x[key]) for x in rows if x[key]!='']
                close(r[key],sum(values)/len(values),1e-6)
            mse=sum(float(x['mse']) for x in rows)/len(rows)
            if mse:close(r['psnr_db'],10*math.log10(255**2/mse))
            else:assert r['psnr_db']=='inf'
            assert int(r['max_error'])==max(int(x['max_error']) for x in rows)
            above=sum(int(x['above8_pixels']) for x in rows)
            close(r['above8_percent'],100.*above/(len(rows)*1280*720),1.e-7)
    if (path/'checks/memory.csv').is_file():storage(path/'checks')
    print('PASS',len(runs),'paired runs,',timed,'timed moving frames,',checks,'total measured 3.1 samples')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--build',type=Path)
    p.add_argument('--release',action='store_true',help='Additionally recheck all bundled summaries and supporting release experiments')
    p.add_argument('--data',type=Path,default=ROOT/'docs/performance/data')
    opts=p.parse_args()
    if opts.build:builds(opts.build)
    else:
        evidence(opts.data)
        if opts.release:release_data(opts.data)
