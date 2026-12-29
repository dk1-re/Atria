"""Train a small display-space SR or visibility network on Atria's native pairs.

Requires PyTorch (CPU) and NumPy. The renderer only consumes a strict text format
with three affine layers; there is no runtime Python or executable model data.
"""
import argparse, csv, math, time
from pathlib import Path
import numpy as np
import torch
from torch import nn


def build(sizes):
    a,b,c,d=sizes
    return nn.Sequential(nn.Linear(a,b),nn.LeakyReLU(.125),nn.Linear(b,c),
                         nn.LeakyReLU(.125),nn.Linear(c,d))


def export(model,sizes,task,path):
    # Input-major [input][output] order so consecutive groups of 4 weights
    # can be used directly by vec4 multiply-add in the GLSL version.
    with path.open('w',encoding='ascii',newline='\n') as f:
        print('ATRIA_MLP',1,task,*sizes,file=f)
        for layer in model:
            if isinstance(layer,nn.Linear):
                for row in list(layer.weight.detach().T)+[layer.bias.detach()]:
                    assert torch.isfinite(row).all()
                    print(' '.join(format(v,'.9g') for v in row.tolist()),file=f)


def forward(net,x,task,objective):
    y=net(x)
    if task=='visibility' and objective=='residual':
        # A mature estimate needs a smaller correction. Predict residuals in
        # units of standard error above a joint temporal/spatial estimate.
        age=(16*x[:,8:9]).clamp(1,16)
        return .62*x[:,1:2]+.38*x[:,3:4]+y*age.rsqrt()
    return y


def score(net,data,n,m,task,objective):
    with torch.no_grad():
        sums=torch.zeros(3,dtype=torch.float64)
        for block in torch.split(data,16384):
            target=block[:,n:n+m]
            output=forward(net,block[:,:n],task,objective)
            if task=='sr':
                center=.5+.5*block[:,12:13]
                scale=block[:,n+m:n+m+1]
                diff=(center+output*scale).clamp(0,1)-(center+target*scale)
                baseline=target*scale
            else:
                diff=output.clamp(0,1)-target
                baseline=block[:,n+m:n+m+1]-target
            sums+=torch.stack([diff.abs().sum(),(diff*diff).sum(),(baseline*baseline).sum()]).double()
        mae,mse,base=(sums/(len(data)*m)).tolist()
        return [mae*255,-10*math.log10(max(mse,1e-12)),-10*math.log10(max(base,1e-12))]


def main(args):
    torch.set_num_threads(args.threads)
    torch.manual_seed(args.seed)
    torch.use_deterministic_algorithms(True)
    if args.task=='sr' and args.objective=='residual':raise ValueError('Use balanced for SR')
    sizes=(25,32,16,4) if args.task=='sr' else (16,16,8,1)
    n,_,_,m=sizes
    base=args.folder
    def read(name):
        t=torch.from_numpy(np.load(base/(name+'.npy'),allow_pickle=False))
        if t.dtype!=torch.float32 or t.ndim!=2 or t.size(1)!=n+m+1 or not len(t) or not torch.isfinite(t).all():
            raise ValueError('Invalid '+name+' patches')
        return t
    train,valid=read('train'),read('validation')
    print('PyTorch',torch.__version__,'CPU',args,'layers',sizes,'samples',train.shape,flush=True)
    net=build(sizes)
    opt=torch.optim.AdamW(net.parameters(),lr=.004,weight_decay=.0001,foreach=False)
    schedule=torch.optim.lr_scheduler.CosineAnnealingLR(opt,T_max=args.epochs,eta_min=.00015)
    best,chosen=-math.inf,-1
    path=args.output
    path.mkdir(exist_ok=True,parents=True)
    start=time.perf_counter()
    with (path/'history.csv').open('w',encoding='utf8',newline='') as f:
        out=csv.writer(f)
        out.writerow(['epoch','learning_rate','loss','val_mae_255','val_psnr_db','base_psnr_db','elapsed_s'])
        for epoch in range(1,args.epochs+1):
            losses=0.
            for ids in torch.randperm(len(train)).split(args.batch):
                part=train.index_select(0,ids)
                preds=forward(net,part[:,:n],args.task,args.objective)
                delta=preds-part[:,n:n+m]
                if args.task=='sr':
                    scale=part[:,n+m:n+m+1]
                    weight=.55+scale*6
                    loss=(weight*((delta.square()+.0001).sqrt()+.14*delta.square())).mean()
                    if args.objective=='balanced':
                        loss=.15*loss+18*(delta.square()*(scale.square()+.000625)).mean()
                else:
                    if args.objective=='residual':
                        age=(16*part[:,8:9]).clamp(1,16)
                        error=delta*age.sqrt()
                        loss=(error.square()+.10*(error.square()+.00001).sqrt()).mean()
                    else:
                        loss=(delta.square()+.08*(delta.square()+.00001).sqrt()).mean()
                opt.zero_grad(set_to_none=True)
                loss.backward()
                opt.step()
                losses+=loss.item()*len(ids)
            metrics=score(net,valid,n,m,args.task,args.objective)
            if metrics[1]>best:
                chosen,best=epoch,metrics[1]
                saved={k:v.clone() for k,v in net.state_dict().items()}
                export(net,sizes,'visibility-residual' if args.objective=='residual' else args.task,path/(args.task+'.mlp'))
            row=[epoch,schedule.get_last_lr()[0],losses/len(train),*metrics,time.perf_counter()-start]
            out.writerow(row)
            f.flush()
            print(' '.join(f'{v:.6g}' for v in row),flush=True)
            schedule.step()
    net.load_state_dict(saved)
    with (path/'scores.csv').open('w',encoding='utf8',newline='') as f:
        out=csv.writer(f)
        out.writerow(['selected_epoch','split','samples','mae_255','psnr_db','base_psnr_db'])
        for name,data in [('validation',valid),('test',read('test'))]:
            row=[chosen,name,len(data),*score(net,data,n,m,args.task,args.objective)]
            out.writerow(row)
            print(*row,flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('task',choices=('sr','visibility'))
    p.add_argument('folder',type=Path)
    p.add_argument('output',type=Path)
    p.add_argument('--threads',type=int,default=4)
    p.add_argument('--batch',type=int,default=4096)
    p.add_argument('--epochs',type=int,help='Defaults to 48 for SR or 84 for visibility')
    p.add_argument('--objective',choices=('absolute','balanced','residual'),help='Defaults to balanced for SR or residual for visibility')
    p.add_argument('--seed',type=int,default=37)
    args=p.parse_args()
    if args.epochs is None: args.epochs=48 if args.task=='sr' else 84
    if args.epochs<=0: p.error('Expected a positive epoch count')
    if args.objective is None: args.objective='balanced' if args.task=='sr' else 'residual'
    main(args)
