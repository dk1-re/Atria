"""Run exported Atria weights without PyTorch and compare the held-out metrics.

Use the cached .npy tables produced by sr_pairs.py or ray_pairs.py. The optional
--verify switch checks the original release's selected checkpoint using the
original pair set. New renders may produce slightly different data.
"""
from pathlib import Path
import argparse, csv, math
import numpy as np
ROOT=Path(__file__).resolve().parents[2]

def load(file,task):
    data=file.read_text(encoding='ascii').split()
    label='sr' if task=='sr' else 'visibility-residual'
    spec=[25,32,16,4] if task=='sr' else [16,16,8,1]
    if data[:3]!=['ATRIA_MLP','1',label] or list(map(int,data[3:7]))!=spec:
        raise ValueError('Unexpected network header')
    p=np.asarray(data[7:],dtype=np.float32)
    if not (np.isfinite(p).all() and (np.abs(p)<=64).all()):raise ValueError('Bad weights')
    layers=[]
    for m,n in zip(spec,spec[1:]):
        layer=p[:(m+1)*n].reshape(m+1,n)
        layers.append((layer[:-1],layer[-1]))
        p=p[(m+1)*n:]
    if p.size:raise ValueError('Trailing data')
    return layers

def evaluate(layers,file,task):
    data=np.load(file,mmap_mode='r',allow_pickle=False)
    n=layers[0][0].shape[0]
    m=layers[-1][0].shape[1]
    if data.dtype!=np.float32 or data.ndim!=2 or data.shape[1]!=n+m+1 or len(data)==0:
        raise ValueError('Unexpected input table')
    totals=np.zeros(3,dtype=np.float64)
    for i in range(0,len(data),8192):
        batch=data[i:i+8192]
        x=batch[:,:n]
        target=batch[:,n:n+m]
        y=x
        for j,(mat,bias) in enumerate(layers):
            y=y@mat+bias
            if j<len(layers)-1:y=np.maximum(y,y*.125)
        if task=='sr':
            center=.5+.5*x[:,12:13]
            scale=batch[:,n+m:]
            ref=center+target*scale
            estimate=center+y*scale
            base=center
        else:
            ref=target
            age=np.clip(x[:,8:9]*16,1,16)
            estimate=.62*x[:,1:2]+.38*x[:,3:4]+y/np.sqrt(age)
            base=batch[:,n+m:]
        error=np.clip(estimate,0,1)-ref
        totals += np.array([np.abs(error).sum(dtype=np.float64),(error**2).sum(dtype=np.float64),
                            ((base-ref)**2).sum(dtype=np.float64)])
    mae,mse,base=totals/(len(data)*m)
    db=lambda e:-10*math.log10(max(e,1.e-12))
    return [len(data),mae*255,db(mse),db(base)]

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('task',choices=('sr','visibility'))
    p.add_argument('cache',type=Path)
    p.add_argument('--weights',type=Path)
    p.add_argument('--verify',action='store_true')
    args=p.parse_args()
    model=load(args.weights or ROOT/'models'/(args.task+'.mlp'),args.task)
    if args.verify:
        with (ROOT/'docs/next/learning'/args.task/'scores.csv').open(newline='',encoding='utf-8-sig') as f:
            original={r['split']:r for r in csv.DictReader(f)}
    for split in ('validation','test'):
        row=evaluate(model,args.cache/(split+'.npy'),args.task)
        print(args.task,split,*row)
        if args.verify:
            for v,key in zip(row,('samples','mae_255','psnr_db','base_psnr_db')):
                if not math.isclose(float(original[split][key]),float(v),abs_tol=2.e-5):
                    raise RuntimeError(f'{split} metric mismatch: {key}')
    if args.verify:print('PASS exported weights on both splits')

if __name__=='__main__':main()
