"""Independent pixel checks on 3.0 captures. Requires NumPy and Pillow.

Usage: python tests/check_images30.py captures/release30 [--streams]
The optional --streams mode checks all raw motion frames. Without it the
exported PNGs are sufficient. No GL, Vulkan, or trained model is called.
"""
from pathlib import Path
import argparse,csv,math,sys
import numpy as np
from PIL import Image
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from benchmark30 import experiments,SUITES

def check(ok,msg):
    if not ok:raise ValueError(str(msg))

def near(actual,expected,label,eps=1.e-6):
    check(math.isclose(float(actual),float(expected),abs_tol=eps,rel_tol=2.e-7),
          f'{label}: pixel result {actual} vs recorded {expected}')

def rows(p):
    with p.open(encoding='utf-8-sig',newline='') as f:return list(csv.DictReader(f))

def image(p,name):
    with Image.open(p/(name+'.png')) as f:
        check(f.format=='PNG',name)
        return np.asarray(f.convert('RGB'),dtype=np.int16)

def block_ssim(a,b):
    def luma(im):
        h,w,_=im.shape
        check(w%8==h%8==0,'The release SSIM grid is 8 x 8')
        y=(im[...,0]*.2126+im[...,1]*.7152+im[...,2]*.0722)/255.
        return y.reshape(h//8,8,w//8,8).transpose(0,2,1,3).reshape(-1,64)
    x,y=luma(a),luma(b)
    mx,my=x.mean(1),y.mean(1)
    c=((x-mx[:,None])*(y-my[:,None])).mean(1)
    return (((2*mx*my+1.e-4)*(2*c+9.e-4))/((mx**2+my**2+1.e-4)*(x.var(1)+y.var(1)+9.e-4))).mean()

def rgb(a,b,r):
    check(a.shape==b.shape==(720,1280,3),r)
    d=np.abs(a-b)
    mse=np.square(d,dtype=np.int32).mean()
    near(d.mean(),r['mae'],'MAE')
    if 'rmse' in r:near(np.sqrt(mse),r['rmse'],'RMSE')
    if 'over8_pct' in r:near((d.max(2)>8).mean()*100,r['over8_pct'],'peak > 8')
    if 'psnr_db' in r:
        near(10.*np.log10(255.*255./mse),r['psnr_db'],'PSNR')
        near(block_ssim(a,b),r['ssim_blocks'],'SSIM',1.e-8)

def compare_full(p,kind):
    ref=image(p,'reference')
    records=rows(p/(kind+'.csv'))
    for r in records:
        key=r['method'] if kind=='sr' else r['track']+'-'+r['aa']
        rgb(image(p,key),ref,r)
    return len(records)

def motion(p,streams):
    records=rows(p/'motion-track.csv')
    def stream(key):
        path=p/(key+'.rgba')
        check(path.stat().st_size==24*720*1280*4,path)
        return np.memmap(path,mode='r',dtype='u1',shape=(24,720,1280,4))[:,::-1,:,:3]
    ref=stream('reference') if streams else None
    keys={7:'turn',15:'stop',23:'settled'}
    if streams:
        check(np.array_equal(ref[7],image(p,'turn-reference')),p)
        check(np.array_equal(ref[15],image(p,'stop-reference')),p)
        check(np.all(ref[16:]==ref[15]),'hold reference')
    total=0
    for key in ('legacy','adaptive','fxaa'):
        clip=stream(key) if streams else None
        previous=last=None
        for r in records:
            if r['method']!=key:continue
            i=int(r['frame'])
            if not streams and i not in keys:continue
            if streams:
                a=clip[i].astype(np.int16)
                b=ref[i].astype(np.int16)
                if i in keys:check(np.array_equal(a,image(p,keys[i]+'-'+key)),f'{key} {i} PNG')
                # The pre-roll frame is not part of the raw stream.
                if i:
                    m=b-last
                    mask=np.abs(m).max(2)>8
                    check(mask.sum()==int(r['changed_pixels']),f'{key} {i} changed pixels')
                    near(np.abs(a-b)[mask].sum()/(3*max(1,mask.sum())),r['changed_mae'],'masked MAE')
                    near(np.abs((a-previous)-m).mean(),r['temporal_residual'],'motion residual')
                previous,last=a,b
            else:
                a=image(p,keys[i]+'-'+key)
                b=image(p,'turn-reference' if i==7 else 'stop-reference')
            rgb(a,b,r);total+=1
    return total

def visibility(p,track):
    records=rows(p/('ray-track.csv' if track else 'ray.csv'))
    last_ref=last_valid=ref=valid=None
    previous={}
    for n,r in enumerate(records):
        prefix=r['frame'].zfill(4)+'-' if track else ''
        if n%5==0:
            last_ref,last_valid=ref,valid
            target=image(p,prefix+'reference')
            valid=target[...,0]==target[...,1]
            ref=target[...,0]
            # Non-receivers use RGB (11,15,19), valid points are grey.
            check(np.all(target[~valid]==[11,15,19]),p)
            partial=valid&(ref>0)&(ref<255)
        check(valid.sum()==int(r['receivers']),p)
        check(partial.sum()==int(r['partial' if track else 'penumbra']),p)
        name=r['filter']
        img=image(p,prefix+name)
        check(np.array_equal(img[...,0]==img[...,1],valid),p)
        v=img[...,0]
        d=np.abs(v-ref)
        # One 8-bit code value bounds the difference of two rounded scalars.
        # Check in linear MAE/RMSE, not decibels, to bound quantization error.
        def rms(delta):return np.sqrt(np.square(delta[valid],dtype=np.int32).mean())/255
        near(rms(d),10**(-float(r['psnr_db'])/20),'visibility RMSE',1/255)
        near(d[valid].mean()/255,r['mae'],'visibility MAE',1/255)
        near(d[partial].sum()/(255*max(1,partial.sum())),r['penumbra_mae'],'penumbra MAE',1/255)
        if track:
            if last_ref is not None:
                good=valid&last_valid
                dt=(v-previous[name])-(ref-last_ref)
                near(np.abs(dt[good]).mean()/255,r['temporal_residual'],'visibility residual',2/255)
            previous[name]=v
        else:
            first=image(p,name+'-first')[...,0]
            near(rms(first-ref),10**(-float(r['first_psnr_db'])/20),'first RMSE',1/255)
    return len(records)

def mirrors(p):
    base=image(p,'off')
    data=rows(p/'mirrors.csv')
    for r in data:
        near(np.abs(base-image(p,r['method'])).mean(),r['delta_off'],'reflection change')
    return len(data)

def vk(p):
    data=rows(p/'subpasses.csv')
    for fmt in ('rgba8','rgba16f'):
        d=np.abs(image(p,fmt+'-split')-image(p,fmt+'-subpasses'))
        for row in data:
            if row['layout']==fmt:
                near(d.max(),row['max_rgb_difference'],'Vulkan maximum')
                near(d.mean(),row['mae'],'Vulkan MAE')
    return 2

def fixture(p):
    if not (p/'offscreen.csv').exists():
        check(p.name=='Aurora',p)
        return 0
    r=rows(p/'offscreen.csv')[0]
    for name,empty in [('ssr','empty'),('ray','ray-empty')]:
        d=np.abs(image(p,'mirror-'+name)-image(p,'mirror-'+empty))
        near(d.mean(),r[name+'_change'],name+' change',.00001)
    return 2

def frames(p):
    data=rows(p/'frames.csv')
    for r in data:
        v=image(p,r['track']+'-'+r['method'])
        check(v.shape==(720,1280,3) and v.std()>1.,p)
    return len(data)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('folder',type=Path)
    parser.add_argument('--streams',action='store_true')
    parser.add_argument('--suite',nargs='+',choices=SUITES,default=SUITES)
    parser.add_argument('--studio',action='store_true')
    args=parser.parse_args()
    studio=args.studio or not (args.folder/'aa/Aurelia/aa.csv').is_file()
    count=n=0
    for kind,name,_ in experiments(studio,False):
        if kind not in args.suite:continue
        p=args.folder/kind/name
        try:
            if kind in ('aa','sr'):total=compare_full(p,kind)
            elif kind=='motion':total=motion(p,args.streams)
            elif kind in ('rt','track'):total=visibility(p,kind=='track')
            else:total={'mirrors':mirrors,'frames':frames,'checks':fixture,'vk':vk}[kind](p)
        except Exception as exc:
            raise RuntimeError(f'Pixel checks failed in {p}: {exc}') from exc
        if total:
            count+=total;n+=1
            print('PASS',kind,name,total,flush=True)
    check(count>0,'No image data')
    print(f'PASS {count} result rows or image pairs across {n} captures')
    print('Visibility checked within 8-bit PNG rounding. Frame presets checked for size and non-empty output.')
if __name__=='__main__':main()
