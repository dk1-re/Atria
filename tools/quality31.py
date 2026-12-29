"""Compare 720p RGB8 captures in lockstep. Requires NumPy and Pillow.

The timing pass runs without readbacks. The quality pass replays its exact
level schedule, including warm-up. Compare the new fixed path to the old one,
then isolate the additional effect of the adaptive controller.
"""
import argparse
import csv
import math
from pathlib import Path
import numpy as np
from PIL import Image

def csv_rows(file):
    with file.open('r',encoding='utf-8-sig',newline='') as f:return list(csv.DictReader(f))

def write(file,rows):
    with file.open('w',encoding='utf-8',newline='') as f:
        log=csv.DictWriter(f,fieldnames=rows[0])
        log.writeheader();log.writerows(rows)

def sequence(case,n):
    raw=np.memmap(case/'frames.rgba',mode='r',dtype=np.uint8,shape=(n,720,1280,4))
    rgb=raw[:,::-1,:,:3]
    assert np.array_equal(rgb[-1],np.asarray(Image.open(case/'frame.png').convert('RGB'))),case
    return rgb

def luma_blocks(rgb):
    # Nonoverlapping 8x8 blocks in display RGB, BT.709 luma.
    y=rgb[:,:,0]*.2126+rgb[:,:,1]*.7152+rgb[:,:,2]*.0722
    return y.reshape(90,8,160,8).transpose(0,2,1,3).reshape(-1,64)

def block_ssim(a,b):
    x,y=luma_blocks(a),luma_blocks(b)
    mx=x.mean(1);my=y.mean(1)
    x-=mx[:,None];y-=my[:,None]
    vx=(x*x).mean(1);vy=(y*y).mean(1);cov=(x*y).mean(1)
    c1=(.01*255)**2;c2=(.03*255)**2
    s=(2*mx*my+c1)*(2*cov+c2)/((mx*mx+my*my+c1)*(vx+vy+c2))
    return float(s.mean(dtype=np.float64))

def psnr(mse):
    return 10*math.log10(255**2/mse) if mse>0 else 'inf'

def compare(a,b,levels,scene,run,label):
    data=[]
    previous=None
    for i,(one,two) in enumerate(zip(a,b,strict=True)):
        diff=two.astype(np.int16)-one
        absolute=np.abs(diff)
        delta=np.abs(diff-previous).mean() if i else ''
        previous=diff
        mse=float(np.mean(np.square(diff,dtype=np.int32),dtype=np.float64))
        entry=dict(scene=scene,run=run,comparison=label,index=i,level=levels[i]['level'],mae=float(absolute.mean()),
                   mse=mse,psnr_db=psnr(mse),max_error=int(absolute.max()),
                   above8_pixels=int(np.count_nonzero(np.any(absolute>8,axis=2))),
                   block_ssim_y=block_ssim(one,two),temporal_mae=delta)
        data.append(entry)
    return data

def summary(rows):
    def avg(name):return float(np.mean([float(r[name]) for r in rows if r[name]!='']))
    first=rows[0]
    return dict(scene=first['scene'],run=first['run'],comparison=first['comparison'],frames=len(rows),
                mae=avg('mae'),psnr_db=psnr(avg('mse')),block_ssim_y=avg('block_ssim_y'),
                temporal_mae=avg('temporal_mae'),above8_percent=avg('above8_pixels')*100/(1280*720),
                max_error=max(int(r['max_error']) for r in rows))

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('folder',type=Path)
    args=p.parse_args()
    folder=args.folder.resolve()
    data=[];summaries=[]
    for path in sorted((folder/'quality').glob('*/r*/adaptive/samples.csv')):
        current=path.parent.parent
        name,run=current.parent.name,current.name
        timing=csv_rows(folder/'timing'/name/run/'adaptive/samples.csv')
        plan=csv_rows(path)
        assert len(plan)==len(timing) and len(plan)>19
        for x,y in zip(plan,timing,strict=True):
            for col in ('index','time_s','level','input_w','input_h','ray_w','ray_h','stride','spp'):
                assert x[col]==y[col],(name,run,x['index'],col)
        assert csv_rows(current/'adaptive/summary.csv')[0]['replayed']=='1'
        n=len(plan)-16
        old=sequence(current/'reference',n)
        fixed=sequence(current/'fixed',n)
        adaptive=sequence(current/'adaptive',n)
        original=folder/'original'/name/run/'v30/moving-balanced.png'
        if original.exists():
            rows=csv_rows(original.parent/'frame-samples.csv')
            if sum(r['method']=='balanced' and r['track']=='moving' for r in rows)==n:
                assert np.array_equal(old[-1],np.asarray(Image.open(original).convert('RGB'))),name
        for label,a,b,levels in [('fixed-vs-reference',old,fixed,csv_rows(current/'fixed/samples.csv')[16:]),
                                 ('adaptive-vs-fixed',fixed,adaptive,plan[16:])]:
            rows=compare(a,b,levels,name,run,label)
            data+=rows;summaries.append(summary(rows))
            print(name,run,label,'MAE',round(summaries[-1]['mae'],4),'PSNR',summaries[-1]['psnr_db'],flush=True)
    if not data:raise FileNotFoundError('Run benchmark31.py --suite timing quality before comparing')
    write(folder/'pixel-samples.csv',data)
    write(folder/'pixel-summary.csv',summaries)

if __name__=='__main__':main()
