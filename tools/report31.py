"""Build the self-contained 3.1 performance viewer from verified local captures."""
from pathlib import Path
import argparse,base64,csv,json,math
from collections import Counter

ROOT=Path(__file__).resolve().parents[1]
SCENES=['Orbit','Aurora','Aurelia']
PASSES='maps depth lists atmosphere sky gbuffer sun_ray denoise sun_resolve lighting copy_mips mirror_ray gloss composite glass resolve taa grade upscale'.split()
LABELS='阴影贴图 深度与可见性 光源列表 遮蔽与雾 天空 G-buffer 日光求交 神经降噪 日影上采样 不透明光照 反射输入 镜面求交 粗糙度滤波 镜面合成 透明 标记与解析 TAA 泛光与调色 输出重建'.split()

def read(file):
    with file.open('r',encoding='utf-8-sig',newline='') as f:return list(csv.DictReader(f))
def pct(rows,key='gpu_ms',p=.95):
    x=sorted(float(r[key]) for r in rows)
    return round(x[math.ceil(p*len(x))-1],6)
def line(r,k='gpu_ms'):return [round(float(x[k]),3) for x in r]
def png(file):
    data=file.read_bytes()
    assert data.startswith(b'\x89PNG')
    return 'data:image/png;base64,'+base64.b64encode(data).decode()
def frames(path):return [r for r in read(path/'samples.csv') if int(r['index'])>=0]
def stages(path):
    rows=frames(path)
    return {key:pct(rows,'step_'+key+'_ms',.5) for key in PASSES}
def summarize(rows):
    count=len(rows)
    native=sum(int(r.get('input_w',1280))==1280 for r in rows)
    coverage=Counter(int(r.get('level',0)) for r in rows)
    levels={str(k):n for k,n in sorted(coverage.items())}
    textures=[int(r.get('texture_bytes',0)) for r in rows]
    buffers=[int(r.get('buffer_bytes',0)) for r in rows]
    slowest=max(range(count),key=lambda i:float(rows[i]['gpu_ms']))
    return dict(n=count,gpu=pct(rows,p=.5),p95=pct(rows),p99=pct(rows,p=.99),
        slowest=slowest,maximum=float(rows[slowest]['gpu_ms']),cpu=pct(rows,'cpu_submit_ms',.5),
        host=pct(rows,'host_wait_inclusive_ms'),over=sum(float(r['gpu_ms'])>33.3 for r in rows),
        native=native,levels=levels,bytes=max(a+b for a,b in zip(textures,buffers)))

def supplements(folder,name):
    pairs=[];reference=[];optimized=[]
    for item in sorted((folder/'pair'/name).glob('r*')):
        before,after=frames(item/'reference'),frames(item/'fixed')
        assert len(before)==len(after)>0
        assert all(all(a[k]==b[k] for k in ['index','time_s','level','input_w','input_h','ray_w','ray_h','stride','spp'])
                   for a,b in zip(before,after,strict=True))
        assert all(r['level']=='0' for r in before)
        pairs.append(dict(original=summarize(before),optimized=summarize(after)))
        reference.extend(before);optimized.extend(after)
    results={}
    if pairs:
        results['pair']=dict(runs=pairs,original=summarize(reference),optimized=summarize(optimized))
    def profile(dest):
        header=read(dest/'summary.csv')[0]
        run=frames(dest)
        budget=float(header['budget_ms'])
        details=summarize(run)
        assert len(run)==int(header['frames'])
        details.update(target=budget,changes=int(header['changes']),
                       over=sum(float(x['gpu_ms'])>budget for x in run),
                       final=int(run[-1]['level']))
        assert details['over']==int(header['over_budget'])
        return details
    long_runs=sorted((folder/'long'/name).glob('r*'))
    for item in long_runs:
        results.setdefault('long',[]).append({mode:profile(item/mode) for mode in ('fixed','adaptive')})
    if long_runs:
        results['longPooled']={mode:summarize([r for item in long_runs for r in frames(item/mode)])
                               for mode in ('fixed','adaptive')}
    for group,methods in [('still',['fixed','adaptive']),('stress',['ms25','ms16','seven-eighths','half'])]:
        for method in methods:
            dest=folder/group/name/'r01'/method
            if not (dest/'samples.csv').is_file():continue
            results.setdefault(group,{})[method]=profile(dest)
    # Independent of both the original baseline and performance sweeps.
    experiments=[]
    methods=['raster','shadows','balanced','quality','linear2x','neural2x']
    for item in sorted((folder/'match'/name).glob('r*')):
        rows={}
        for tag in ('v30','v31'):
            data=read(item/tag/'frame-samples.csv')
            rows[tag]={(track,key):[r for r in data if r['method']==key and r['track']==track]
                       for key in methods for track in ('static','moving')}
        for key in rows['v30']:
            a,b=rows['v30'][key],rows['v31'][key]
            assert len(a)==len(b)>0
            assert all(x['index']==y['index'] and x['time_s']==y['time_s'] for x,y in zip(a,b,strict=True))
        experiments.append(rows)
    if experiments:
        def stats(data):
            return dict(n=len(data),gpu=pct(data,p=.5),p95=pct(data),cpu=pct(data,'cpu_submit_ms',.5),
                        host=pct(data,'host_wait_inclusive_ms'))
        results['matched']={track:{key:{
            tag:stats([x for r in experiments for x in r[tag][track,key]]) for tag in ('v30','v31')
        } for key in methods} for track in ('static','moving')}
        results['order']=[{tag:stats(r[tag]['moving','balanced']) for tag in ('v30','v31')} for r in experiments]
    return results

def collect(folder,name,images):
    baselines={}
    for file in sorted((folder/'original'/name).glob('r*/v30/frame-samples.csv')):
        baselines[file.parent.parent.name]=[r for r in read(file) if r['method']=='balanced' and r['track']=='moving']
    runs=[];old_runs=[]
    for item in sorted((folder/'timing'/name).glob('r*')):
        before=baselines['r01'] if len(baselines)==1 else baselines[item.name]
        fixed=frames(item/'fixed')
        adaptive=frames(item/'adaptive')
        assert len(before)==len(fixed)==len(adaptive)>0
        for old,a,b in zip(before,fixed,adaptive,strict=True):
            assert old['index']==a['index']==b['index']
            assert all(abs(float(old['time_s'])-float(t['time_s']))<1e-6 for t in (a,b))
        runs.append((fixed,adaptive));old_runs.append(before)
    assert runs and len(baselines) in (1,len(runs))
    original=[r for group in baselines.values() for r in group]
    fixed=[r for a,b in runs for r in a]
    adaptive=[r for a,b in runs for r in b]
    detail=folder/'detail'/name/'r01'
    ref=stages(detail/'reference')
    current=stages(detail/'fixed')
    sr=[stages(detail/m)['upscale'] for m in ('dual-reference','dual')]
    per_pass=[dict(key=k,title=label,old=ref[k],new=current[k]) for k,label in zip(PASSES,LABELS)]
    pixels=[r for r in read(folder/'pixel-summary.csv') if r['scene']==name and r['run']=='r01']
    assert len(pixels)==2
    footage=folder/'quality'/name/'r01'
    quality={r['comparison']:r for r in pixels}
    timeline=[dict(before=line(o),fixed=line(a),adaptive=line(b),level=[int(x['level']) for x in b])
              for o,(a,b) in zip(old_runs,runs,strict=True)]
    output=dict(name=name,before=summarize(original),fixed=summarize(fixed),auto=summarize(adaptive),
                passes=per_pass,sr=sr,baselineRounds=len(baselines),lines=timeline,rounds=len(runs),pixels=quality)
    output['extra']=supplements(folder,name)
    output['perRun']=[dict(before=summarize(o),fixed=summarize(a),auto=summarize(b))
                      for o,(a,b) in zip(old_runs,runs,strict=True)]
    if images:
        output['images']={m:png(footage/m/'frame.png') for m in ['reference','fixed','adaptive']}
    else:output['images']={}
    return output

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--data',type=Path,default=ROOT/'docs/performance/data')
    p.add_argument('--output',type=Path,default=ROOT/'docs/performance')
    p.add_argument('--studio',action='store_true',help='Restrict image comparisons to Orbit and Aurora')
    args=p.parse_args()
    out=args.output.resolve();out.mkdir(exist_ok=True,parents=True)
    records=[collect(args.data,name,True) for name in SCENES if not(args.studio and name=='Aurelia')]
    charts={r['name']:{k:v for k,v in r.items() if k not in ['images','lines']} for r in records}
    (out/'measurements.json').write_text(json.dumps(charts,ensure_ascii=False,indent=2,allow_nan=False)+'\n','utf-8')
    template=Path(__file__).with_name('performance-template.html').read_text('utf-8-sig')
    data=json.dumps(records,separators=(',',':'),ensure_ascii=False,allow_nan=False)
    page=template.replace('/*ATRIA_DATA*/',data)
    (out/'index.html').write_text(page,'utf-8')
    for r in records:
        print(r['name'],' | '.join(f"{r[k]['p95']:.2f}" for k in ('before','fixed','auto')),
              'native',r['auto']['native'],'/',r['auto']['n'])
    print('Saved',out/'index.html')

if __name__=='__main__':main()
