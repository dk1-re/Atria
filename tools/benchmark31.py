"""Capture reproducible Atria 3.1 measurements. Python 3.10+, standard library only.

Run from any directory. Give each batch its own directory. A fresh process is
used for each workload and GPU workloads are always sequential. The 3.0 binary
is optional and must come with its own shaders, scenes and assets.
"""
import argparse
import csv
import hashlib
import json
import math
import subprocess
import time
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
SCENES={1:'Orbit',3:'Aurora',7:'Aurelia'}
COMMON='--width 1280 --height 720 --no-markers --draw mdi --time 1.25 --path deferred --gbuffer compact'.split()
FIXED='--taa --rt neural --rt-stride 2 --rt-angle 6 --reflections bvh --perf-bench'.split()
DUAL='--taa --rt neural --rt-stride 1 --rt-angle 6 --reflections bvh --upscale neural --perf-bench'.split()
REFERENCE='--classic-ml --classic-bvh --classic-taa'.split()
CASES={
    'timing':('fixed','adaptive'),
    'detail':('reference','fixed','adaptive','dual-reference','dual'),
    'quality':('reference','fixed','adaptive'),
    'still':('fixed','adaptive'),
    'long':('fixed','adaptive'),
    'pair':('reference','fixed'),
    'stress':('ms25','ms16','seven-eighths','half'),
    'original':('v30',),
    'match':('v30','v31')
}

def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()

def percentile(values,p):
    a=sorted(float(x) for x in values)
    if not a or not all(math.isfinite(x) and x>=0 for x in a):
        raise ValueError('Bad sample set')
    return a[math.ceil(len(a)*p)-1]

def read(path):
    with path.open('r',encoding='utf-8-sig',newline='') as file:
        return list(csv.DictReader(file))

def verify(dest,case,n,raw,detail):
    if case in ('v30','v31'):
        full=read(dest/'frame-samples.csv')
        if len(full)!=12*n or len(read(dest/'frames.csv'))!=12:raise ValueError('Incomplete preset sweep')
        rows=[r for r in full if r['method']=='balanced' and r['track']=='moving']
        if not (dest/'moving-balanced.png').is_file():raise ValueError('Missing balanced snapshot')
    else:
        frames=read(dest/'samples.csv')
        if len(frames)!=16+n or any(int(r['index'])!=i-16 or int(r['serial'])!=i+1 for i,r in enumerate(frames)):
            raise ValueError('Warm-up, sequence or timestamp mismatch')
        rows=frames[16:]
        cuts=[k for k in frames[0] if k.startswith('step_')]
        if len(cuts)!=(19 if detail else 0):raise ValueError('Missing pass timestamps')
        for r in frames:
            if cuts and abs(sum(float(r[k]) for k in cuts)-float(r['gpu_ms']))>1e-4:
                raise ValueError('Pass sum mismatch')
            for axis in ['w','h']:
                extent=int(r['input_'+axis])
                if int(r['ray_'+axis])!=math.ceil(extent/int(r['stride'])):raise ValueError('Ray extent mismatch')
        summary=read(dest/'summary.csv')[0]
        for column,q in [('gpu_p50_ms',.5),('gpu_p95_ms',.95)]:
            if abs(float(summary[column])-percentile((r['gpu_ms'] for r in rows),q))>1e-5:
                raise ValueError('Incorrect percentile')
        if int(summary['frames'])!=n or not (dest/'frame.png').is_file():raise ValueError('Missing frame')
        if raw and (dest/'frames.rgba').stat().st_size!=1280*720*4*n:
            raise ValueError('Incomplete sequence')
    if len(rows)!=n:raise ValueError('Incorrect frame count')
    if 'GL errors: 0' not in (dest/'atria.log').read_text('utf-8',errors='replace'):
        raise ValueError('OpenGL validation failed')
    return rows

def flags(suite,case,n):
    if case in ('v30','v31'):return COMMON+['--frame-bench','--repeats',str(n)]
    params=COMMON+(DUAL if case.startswith('dual') else FIXED)+['--repeats',str(n)]
    if 'reference' in case:params+=REFERENCE
    if case in ('adaptive','ms16','ms25','seven-eighths','half'):
        params+=['--adaptive','--gpu-budget',{'ms16':'16.7','ms25':'25.0'}.get(case,'33.3')]
    if case in ('seven-eighths','half'):params+=['--perf-level','3' if case=='seven-eighths' else '6']
    if suite in ('timing','still','long','pair'):params+=['--perf-lite']
    if suite=='quality':params+=['--perf-raw']
    if suite=='still':params+=['--perf-track','static']
    return params

def batch(folder,root,exe,suite,case,scene,round_id,n,resume):
    name=SCENES[scene]
    dest=folder/suite/name/f'r{round_id:02d}'/case
    gallery='next' if (root/'assets/Sponza/Sponza.gltf').is_file() else 'studio-next'
    if scene>6 and gallery=='studio-next':raise ValueError('Aurelia requires the complete asset pack')
    params=['--config',f'scenes/{gallery}.json','--scene',str(scene)]+flags(suite,case,n)
    timeline=None
    if suite=='quality' and case=='adaptive':
        timeline=folder/'timing'/name/f'r{round_id:02d}'/case/'samples.csv'
        if not timeline.is_file():raise ValueError('Run timing for the same frames, scenes and rounds before quality')
    command=[str(exe),'--root',str(root),'--out',str(dest),*params]
    sources=sorted((root/'shaders').glob('*'))+sorted((root/'models').glob('*.mlp'))+[root/params[1]]
    content=hashlib.sha256(''.join(sha(p) for p in sources if p.is_file()).encode()).hexdigest()
    key=dict(binary_sha256=sha(exe),inputs_sha256=content,options=params)
    if timeline:
        key['timing_sha256']=sha(timeline)
        command+=['--perf-replay',str(timeline.resolve())]
    status=dest/'run.json'
    raw=suite=='quality'
    detail='--perf-lite' not in params
    if status.is_file() and resume:
        old=json.loads(status.read_text('utf-8'))
        if old['key']!=key:raise ValueError(f'Changed inputs in {dest}. Use a new folder.')
        return verify(dest,case,n,raw,detail)
    if dest.exists() and any(dest.iterdir()):
        raise FileExistsError(f'Output exists in {dest}. Choose a new folder or resume successful cases.')
    dest.mkdir(parents=True,exist_ok=True)
    print(f'{suite} / {name} / {case} / run {round_id}',flush=True)
    start=time.monotonic()
    result=subprocess.run(command,cwd=root,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
    if result.returncode:raise RuntimeError(f'Exit {result.returncode}. See {dest / "atria.log"}')
    rows=verify(dest,case,n,raw,detail)
    status.write_text(json.dumps(dict(key=key,seconds=round(time.monotonic()-start,3)),indent=2)+'\n','utf-8')
    return rows

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output',type=Path)
    parser.add_argument('--suite',choices=CASES,nargs='+',default=['timing'])
    parser.add_argument('--only',type=int,choices=SCENES,nargs='+')
    parser.add_argument('--frames',type=int,default=120)
    parser.add_argument('--rounds',type=int,default=1)
    parser.add_argument('--exe',type=Path,default=ROOT/'bin/Atria.exe')
    parser.add_argument('--original',type=Path,help='Atria 3.0 directory, only for the original suite')
    parser.add_argument('--resume',action='store_true')
    args=parser.parse_args()
    if not 4<=args.frames<=500 or args.rounds<1:parser.error('Use 4..500 frames and at least one round')
    if {'original','match'}.intersection(args.suite) and not args.original:
        parser.error('Supply --original with the original or match suite')
    folder=args.output.resolve()
    ids=args.only or [i for i in SCENES if i<7 or (ROOT/'assets/Sponza/Sponza.gltf').is_file()]
    summaries=[]
    for run in range(1,args.rounds+1):
        # Rotate scene and case order between rounds. No concurrent GPU jobs.
        order=ids[(run-1)%len(ids):]+ids[:(run-1)%len(ids)]
        for i in order:
            for suite in args.suite:
                cases=CASES[suite]
                order2=cases if run%2 else cases[::-1]
                for method in order2:
                    before=method=='v30'
                    root=args.original.resolve() if before else ROOT
                    exe=root/'bin/Atria.exe' if before else args.exe.resolve()
                    rows=batch(folder,root,exe,suite,method,i,run,args.frames,args.resume)
                    def q(column,p):return round(percentile((row[column] for row in rows),p),6)
                    row=dict(suite=suite,scene=SCENES[i],run=run,method=method,frames=len(rows),
                             gpu_p50_ms=q('gpu_ms',.5),gpu_p95_ms=q('gpu_ms',.95),
                             cpu_p50_ms=q('cpu_submit_ms',.5),host_p95_ms=q('host_wait_inclusive_ms',.95),
                             native_frames=sum(int(r.get('input_w',1280))==1280 for r in rows),
                             final_level=int(rows[-1].get('level',0)))
                    print('   GPU {gpu_p50_ms:.2f} / P95 {gpu_p95_ms:.2f} ms   {native_frames} native'.format(**row),flush=True)
                    summaries.append(row)
    path=folder/('-'.join(args.suite)+'.csv')
    with path.open('w',encoding='utf-8',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=summaries[0])
        writer.writeheader();writer.writerows(summaries)
    print('Saved',path)
if __name__=='__main__':main()
