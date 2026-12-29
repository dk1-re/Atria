"""Check exported measurements independently using Python's standard library."""
import csv
from math import ceil, isclose, isfinite
from pathlib import Path
import sys

def read(base, name):
    with (base / name).open(encoding='utf-8', newline='') as f:
        return list(csv.DictReader(f))

def check(ok, message):
    if not ok:
        raise ValueError(message)

def quantile(items, fraction):
    return sorted(items)[ceil(fraction*len(items))-1]

def main(base):
    data = read(base, 'samples.csv')
    summary = read(base, 'benchmark.csv')
    keys = [(int(row['lights']),row['path']) for row in summary]
    check(sorted(keys) == [(n,p) for n in [32,128,256,512,1024] for p in ['clustered','reference']],
          'wrong path or light-count set')
    fields = ['shadow_ms','depth_ms','cluster_ms','ao_fog_ms','shading_ms','post_ms']
    check(len(data)==sum(int(row['samples']) for row in summary), 'unexpected sample count')
    for row in summary:
        label = row['lights']+' '+row['path']
        group = [a for a in data if all(a[k]==row[k] for k in ('lights','path'))]
        check(sorted(int(v['iteration']) for v in group)==list(range(int(row['samples']))),label+' indices')
        for v in group:
            times = [float(v[k]) for k in fields]
            check(all(isfinite(t) and t>=0 for t in times),label+' invalid timing')
            check(isclose(sum(times),float(v['gpu_ms']),rel_tol=2e-5,abs_tol=2e-5),label+' stage sum')
        for key, raw, q in [(k,k,.5) for k in fields]+[('gpu_median_ms','gpu_ms',.5),('gpu_p95_ms','gpu_ms',.95)]:
            result = quantile([float(v[raw]) for v in group],q)
            check(isclose(float(row[key]),result,rel_tol=1e-5),label+' '+key)
        check(float(row['max_rgb_error'])<=1,label+' color error')
    print('PASS',len(data),'samples,',len(summary),'groups, stage sums, medians and p95')
    if (base/'validation.csv').exists():
        pairs=read(base,'validation.csv')
        check(len(pairs)==9 and any(int(r['overflow'])>0 for r in pairs),'incomplete validation')
        for r in pairs:
            check(int(r['max_srgb_delta'])<=1 and float(r['mean_srgb_delta'])<=.0001 and
                  float(r['max_hdr_delta'])<=.005,'pixel mismatch')
        print('PASS',len(pairs),'image pairs, including overflow')
    if (base/'stability.csv').exists():
        rows=read(base,'stability.csv')
        modes=(0,7,6,3,5,4,8,2)
        expected={(aa,'fixed',mode,i,'clustered' if i%4 in (1,2) else 'reference')
                  for aa in (1,4) for mode in modes for i in range(12)}
        expected.update((aa,'moving',0,i,path) for aa in (1,4) for i in range(8)
                        for path in ('reference','clustered'))
        actual={(int(r['samples']),r['camera'],int(r['mode']),int(r['step']),r['path']) for r in rows}
        check(len(rows)==len(expected) and actual==expected,'incomplete camera sweep')
        for r in rows:
            check(r['pass']=='1' and int(r['max_srgb_delta'])<=1 and float(r['mean_srgb_delta'])<=.0001 and
                  float(r['max_hdr_delta'])<=.005,'unstable masked edge')
        stats=read(base,'stability-timing.csv')
        check(len(stats)==4,'incomplete stability timing')
        for r in stats:
            group=[float(t['gpu_ms']) for t in rows if t['samples']==r['samples'] and t['mode']=='0' and t['path']==r['path']]
            check(len(group)==int(r['frames'])==14,'stability timing sample count')
            for name,q in [('median_ms',.5),('p95_ms',.95)]:
                check(isclose(quantile(group,q),float(r[name]),rel_tol=1e-5),name+' camera timing')
        print('PASS',len(rows),'fixed and moving camera comparisons, 1x and 4x MSAA')
    for name in ('duet-validation.csv','transform-validation.csv','turntable-validation.csv','embers-validation.csv'):
        if not (base/name).exists():
            continue
        pairs=read(base,name)
        check([int(row['samples']) for row in pairs]==[1,4],name+' sample count')
        for r in pairs:
            check(int(r['max_srgb_delta'])<=1 and float(r['mean_srgb_delta'])<=.0001 and
                  float(r['max_hdr_delta'])<=.005,name+' mismatch')
        print('PASS',name,'single and multisample A/B')
    if (base/'instances.csv').exists():
        data=read(base,'instances.csv')
        entries={row['operation']:row for row in data}
        check(len(data)==len(entries)==20,'instance coverage')
        expected={'initial':12,'repeat':0,'radiance':0,'camera':0,'move_light':6,'radius':6,
                  'leave_light_and_view':12,'move_offscreen':6,'disable_casting':6,'move_non_caster':0,
                  'hide_one':0,'hide_both':12,'mirror_and_spin':12,'advance_spin':12,
                  'budget_zero':0,'budget_four':24,'reassign':12,'edited':12,
                  'reload_rejected':0,'export_reload':12}
        check(set(entries)==set(expected),'unexpected instance operations')
        for op,faces in expected.items():
            r=entries[op]
            check(int(r['redrawn_faces'])==faces,op+' shadow cache')
            check(0<=float(r['shadow_ms'])<=float(r['frame_ms'])+.0001,op+' times')
            visible=0 if op=='hide_both' else (1 if op in ('leave_light_and_view','move_offscreen','disable_casting','hide_one') else 2)
            check(int(r['transparent_draws'])==visible,op+' lens culling')
            check(int(r['resources'])==(3 if visible else 2) and int(r['textures'])==(84 if visible else 69),
                  op+' model sharing')
        print('PASS',len(data),'instance, cache, clipping and reload checks')
    if (base/'compatibility.csv').exists():
        rows=read(base,'compatibility.csv')
        check(len(rows)==10,'compatibility matrix')
        for row in rows:
            check(int(row['max_srgb'])<=1 and int(row['over_1'])==0,'preset mismatch')
            if row['variant']!='1.0.1':
                check(int(row['changed_pixels'])==0,'asset or configuration migration')
        print('PASS legacy JSON, v1.0.1 captures and packaged glTF/GLB variants')
if __name__=='__main__':
    main(Path(sys.argv[1]) if len(sys.argv)>1 else Path(__file__).resolve().parents[1]/'docs')
