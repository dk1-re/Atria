"""Generate registered 2x pairs and extract deterministic training patches.
Use an empty folder with --capture. Python 3.10+, NumPy and Pillow.
"""
from pathlib import Path
import argparse, csv, hashlib, subprocess
import numpy as np
from PIL import Image

ROOT=Path(__file__).resolve().parents[2]
PLACES=[('aurora','modern',1,42),('atrium','modern',2,42),('harbor','modern',3,42),
        ('embers','modern',4,30),('duet','modern',5,16),('night','modern',6,14),
        ('helmet','gallery',3,24),('alloy','gallery',4,12),('studio','studio-modern',3,20)]
TEST={'duet','night','studio'}


def capture(out):
    exe=ROOT/'bin'/'Atria.exe'
    if not exe.is_file() or not (ROOT/'assets'/'Sponza'/'Sponza.gltf').is_file():
        raise SystemExit('Use a built, complete Atria package for the training gallery.')
    out.mkdir(parents=True,exist_ok=False)
    for group,gallery,scene,n in PLACES:
        subprocess.run([str(exe),'--root',str(ROOT),'--out',str(out/group),'--config',
                        str(ROOT/'scenes'/(gallery+'.json')),'--scene',str(scene),'--width','768',
                        '--height','432','--training-pairs','--repeats',str(n),'--path','deferred',
                        '--gbuffer','compact','--draw','mdi','--no-markers'],check=True,cwd=ROOT,
                       creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))


def lum(path):
    # Atria textures are bottom-up. Match them before defining subpixel phases.
    with Image.open(path) as img:
        rgb=np.asarray(img.convert('RGB'),dtype=np.float32)[::-1]
    return (rgb[:,:,0]+2*rgb[:,:,1]+rgb[:,:,2])/1020.


def patches(lo,hi,rng,n):
    h,w=lo.shape
    assert hi.shape==(2*h,2*w)
    y=rng.integers(0,h,n)
    x=rng.integers(0,w,n)
    values=np.lib.stride_tricks.sliding_window_view(np.pad(lo,2,mode='edge'),(5,5))[y,x].reshape(n,25)
    c=lo[y,x,None]
    values-=c
    scale=np.sqrt((values*values).mean(1,keepdims=True)+.000625)
    values/=scale
    values[:,12]=c[:,0]*2-1
    target=hi.reshape(h,2,w,2).transpose(0,2,1,3)[y,x].reshape(n,4)
    result=np.hstack([values,(target-c)/scale,scale])
    assert np.isfinite(result).all()
    return result


def prepare(out,cache):
    rng=np.random.default_rng(3091)
    records=[]
    for group,_,_,count in PLACES:
        path=out/group
        with (path/'pairs.csv').open(encoding='utf-8-sig') as f:
            rows=list(csv.DictReader(f))
        assert [int(r['frame']) for r in rows]==list(range(count))
        assert 'GL errors: 0' in (path/'atria.log').read_text(encoding='utf-8-sig')
        for i in range(count):
            split='test' if group in TEST else 'validation' if i>=count-4 else 'train'
            records.append((group,i,split))
    cache.mkdir(exist_ok=True,parents=True)
    with (cache/'split.csv').open('w',encoding='utf-8',newline='') as f:
        wr=csv.writer(f)
        wr.writerow(['scene','index','split','input_sha256','target_sha256'])
        for split,n in [('train',12288),('validation',4096),('test',4096)]:
            items=[(g,i) for g,i,s in records if s==split]
            mapped=np.lib.format.open_memmap(cache/(split+'.npy'),mode='w+',dtype='float32',shape=(n*len(items),30))
            for j,(group,i) in enumerate(items):
                files=[out/group/f'{i:04}-{name}.png' for name in ('input','target')]
                wr.writerow([group,i,split,*[hashlib.sha256(v.read_bytes()).hexdigest() for v in files]])
                mapped[j*n:(j+1)*n]=patches(lum(files[0]),lum(files[1]),rng,n)
            mapped.flush()
            print(split,len(items),'pairs',len(mapped),'patches',flush=True)
            del mapped


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('folder',type=Path)
    p.add_argument('--capture',action='store_true')
    p.add_argument('--cache',type=Path)
    args=p.parse_args()
    out=args.folder.resolve()
    if args.capture:capture(out)
    prepare(out,args.cache or out/'patches')
