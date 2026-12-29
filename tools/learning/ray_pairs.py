"""Prepare visibility features and independent high-sample targets from Atria.

--capture renders the native dataset first (requires the complete gallery).
Input layout is the exact shader vec4[4] followed by the target and noisy
baseline. A batch contains only receivers, never empty sky pixels.
"""
from pathlib import Path
import argparse, csv, hashlib, subprocess
import numpy as np
ROOT=Path(__file__).resolve().parents[2]
GROUPS=[('alloy','studio-modern',4,36),('aurora','modern',1,36),('atrium','modern',2,36),
        ('harbor','modern',3,30),('embers','modern',4,24),('helmet','gallery',3,30),
        ('duet','modern',5,18),('night','modern',6,18),('studio','studio-modern',3,18)]
HOLDOUT={'duet','night','studio'}
SETS=[(g,p,i,n,False) for g,p,i,n in GROUPS]+[
        (g+'-still',p,i,8 if g in HOLDOUT else 18,True) for g,p,i,n in GROUPS]


def capture(folder):
    exe=ROOT/'bin'/'Atria.exe'
    if not exe.exists() or not (ROOT/'assets'/'Sponza'/'Sponza.gltf').exists():
        raise SystemExit('Use a built, complete package for training.')
    folder.mkdir(exist_ok=False,parents=True)
    for name,gallery,i,frames,steady in SETS:
        w,h,refs=(512,288,160) if steady else (320,180,96)
        subprocess.run([str(exe),'--root',str(ROOT),'--out',str(folder/name),
               '--config',str(ROOT/'scenes'/(gallery+'.json')),'--scene',str(i),
               '--width',str(w),'--height',str(h),'--path','deferred','--gbuffer','compact',
               '--draw','mdi','--no-markers','--rt-still-pairs' if steady else '--rt-pairs','--rt-stride','1','--repeats',str(frames),
               '--rt-reference',str(refs)],check=True,cwd=ROOT,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))


def prepare(folder,cache):
    rows=[]
    for group,_,_,count,steady in SETS:
        path=folder/group
        with (path/'rays.csv').open(encoding='utf-8-sig') as f: meta=list(csv.DictReader(f))
        assert [int(r['frame']) for r in meta]==list(range(count))
        assert 'GL errors: 0' in (path/'atria.log').read_text(encoding='utf-8-sig')
        for i,r in enumerate(meta):
            assert int(r['refs'])==(160 if steady else 96) and r['filename']==f'{i:04}.f32'
            split='test' if group.removesuffix('-still') in HOLDOUT else 'validation' if i>=count-(3 if steady else 4) else 'train'
            rows.append((group,split,r))
    rng=np.random.default_rng(40819)
    cache.mkdir(exist_ok=True,parents=True)
    with (cache/'split.csv').open('w',encoding='utf8',newline='') as f:
        wr=csv.writer(f)
        wr.writerow(['scene','index','split','history','angle','receivers','partial','sha256'])
        for split,n in [('train',12288),('validation',8192),('test',8192)]:
            subset=[(group,r) for group,k,r in rows if k==split]
            data=np.lib.format.open_memmap(cache/(split+'.npy'),mode='w+',dtype='float32',shape=(len(subset)*n,18))
            for j,(group,r) in enumerate(subset):
                file=folder/group/r['filename']
                values=np.fromfile(file,dtype='<f4').reshape(-1,18)
                assert np.isfinite(values).all() and len(values)==int(r['valid'])
                assert np.array_equal(values[:,0],values[:,17])
                partial=np.flatnonzero((values[:,16]>0)&(values[:,16]<1))
                assert len(partial)==int(r['partial'])
                # Bias a subset of training samples toward penumbrae. Selection
                # for validation/test is uniform and independent of the target.
                selected=rng.integers(0,len(values),n)
                if split=='train' and len(partial):
                    m=min(n//2,len(partial)*3)
                    selected[:m]=rng.choice(partial,m,replace=True)
                data[j*n:(j+1)*n]=values[selected]
                wr.writerow([group,r['frame'],split,r['history'],r['angle'],r['valid'],r['partial'],
                             hashlib.sha256(file.read_bytes()).hexdigest()])
            data.flush()
            print(split,len(subset),'images',len(data),'receiver samples',flush=True)
            del data


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('folder',type=Path)
    p.add_argument('--capture',action='store_true')
    p.add_argument('--cache',type=Path)
    args=p.parse_args()
    folder=args.folder.resolve()
    if args.capture:capture(folder)
    prepare(folder,args.cache or folder/'patches')
