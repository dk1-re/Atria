"""Compare hardware and reconstructed 4x edge materials on the Studio pair.
Each variant uses the same executable and private copies of the Studio inputs.
Only the call at a mixed pixel is disabled in the control. No source files in
the project are changed. Python 3.9+, standard library only.
"""
from collections import Counter
from pathlib import Path
import argparse
import csv
import math
import shutil
import subprocess


def read(path):
    with path.open(encoding='utf-8-sig',newline='') as file:
        return list(csv.DictReader(file))


def write(path,records):
    with path.open('w',encoding='utf-8',newline='') as file:
        data=csv.DictWriter(file,fieldnames=list(records[0]))
        data.writeheader()
        data.writerows(records)


ORDER=('center-1','mesh-1','mesh-2','center-2')
MODES=('clustered','quality_full','quality_shared','quality_adaptive','compact_full','compact_shared','compact_adaptive')


def capture(project,base):
    exe=project/'bin'/'Atria.exe'
    if not exe.is_file():
        raise SystemExit('Build or extract bin/Atria.exe first.')
    if base.exists():
        raise SystemExit('Choose a new output directory.')
    base.mkdir(parents=True)
    common=base/'inputs'
    # Keep the asset selection identical across the full and Studio distributions.
    shutil.copytree(project/'assets',common/'assets',ignore=shutil.ignore_patterns('Sponza'))
    shutil.copytree(project/'scenes',common/'scenes')
    shutil.copytree(project/'shaders',common/'shaders')
    frag=common/'shaders'/'material.glsl'
    original=frag.read_text(encoding='utf-8-sig')
    needle='if(mask!=15)edgeMaterial(mask,token,world,vertexNormal,tangent,uv,dx,dy);'
    if original.count(needle)!=1:
        raise SystemExit('Expected the Atria 2.0 edge material implementation.')
    control=original.replace(needle,'// Control run. Retain the pixel-centre material.')
    for run in ORDER:
        print('Capturing',run,flush=True)
        frag.write_text(control if run.startswith('center') else original,encoding='utf-8')
        subprocess.run([str(exe),'--root',str(common),'--out',str(base/run),'--msaa-bench',
                        '--width','1280','--height','720','--repeats','24'],
                       check=True,cwd=project,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
    frag.write_text(original,encoding='utf-8')


def measure(base):
    records=[]
    previous=None
    for run in ORDER:
        folder=base/run
        log=(folder/'atria.log').read_text(encoding='utf-8-sig')
        if 'GL errors: 0' not in log or '336 timed frames' not in log or 'ERROR:' in log:
            raise ValueError(folder)
        criteria=(log.splitlines()[:2],(folder/'coverage.csv').read_bytes())
        if previous is not None and criteria!=previous:
            raise ValueError('Different GPU, driver or 4x sample coverage between processes')
        previous=criteria
        rows=read(folder/'path-samples.csv')
        keys=Counter((r['mode'],int(r['round']),int(r['iteration'])) for r in rows)
        if keys!=Counter((mode,r,i) for mode in MODES for r in (1,2) for i in range(24)):
            raise ValueError('Incomplete sample matrix')
        for r in rows:
            ms=sum(float(r[k+'_ms']) for k in ('shadow','depth','cull','ao_fog','shading','post'))
            if (r['view'],r['width'],r['height'])!=('studio','1280','720') or not math.isclose(ms,float(r['gpu_ms']),abs_tol=1e-6):
                raise ValueError(r)
            records.append({'run':run,**r})
    results=[]
    for mode in MODES:
        row={'mode':mode,'frame_count_each':96}
        for method in ('center','mesh'):
            data=[r for r in records if r['mode']==mode and r['run'].startswith(method)]
            for field,frac,name in (('gpu_ms',.5,'median_ms'),('gpu_ms',.95,'p95_ms'),('shading_ms',.5,'shading_ms')):
                values=sorted(float(r[field]) for r in data)
                if len(values)!=96 or not all(math.isfinite(x) and x>=0 for x in values):
                    raise ValueError(mode)
                row[method+'_'+name]=values[math.ceil(frac*len(values))-1]
        row['delta_ms']=round(row['mesh_median_ms']-row['center_median_ms'],7)
        results.append(row)
    return results


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('output',type=Path)
    parser.add_argument('--capture',action='store_true',help='Render four native processes into a new directory')
    args=parser.parse_args()
    root=Path(__file__).resolve().parents[1]
    directory=args.output.resolve()
    if args.capture:
        capture(root,directory)
    results=measure(directory)
    target=directory/'edge-cost.csv'
    write(target,results)
    print('PASS 1,344 samples across seven 4x configurations',target)
