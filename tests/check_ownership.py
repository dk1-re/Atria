"""Verify the ownership fixture, independent coverage probes and camera regressions."""
from pathlib import Path
import sys
sys.dont_write_bytecode=True
from check_paths import check,read,unique
from itertools import product

def verify(root):
    paths=('forward','tiled','clustered')
    keys=set(product(paths,(1,4),(0,)))
    keys.update([('deferred',1,32),('deferred',1,16)])
    keys={(*k,'standard') for k in keys}
    keys.update(product(('deferred',),(4,),(16,32),('full','shared','adaptive')))
    index=unique(read(root,'ownership.csv'),lambda r:(r['path'],int(r['samples']),int(r['bytes_per_material']),r['lighting']),keys)
    for k,row in index.items():
        w,h,red,green,mixed,bad=(int(row[x]) for x in ('width','height','red','green','mixed','invalid'))
        check((w,h)==(129,81) and not bad and red+green+mixed==w*h, 'coverage',k)
        check(red>=w//2*h and green>=w//2*h and 0<=mixed<=h,'wrong halves',k)
        check(k[1]==4 or mixed==0,'single-sample mixture',k)
        check(int(row['samples_checked'])==(w*h*4 if k[1]==4 else 0) and int(row['bad_samples'])==0,'wrong lane',k)
        check(0<=float(row['center_red'])<=1,'channel',k)
    stable=read(root,'stability.csv')
    check(len(stable)==224 and all(r['pass']=='1' for r in stable),'camera regression')
    by_camera={(r['camera'],r['samples']) for r in stable}
    check(by_camera==set(product(('fixed','moving'),('1','4'))),'camera and sample coverage')
    reference=read(root,'path-coverage.csv')
    check(len(reference)==85,'pixel probes')
    after=next(r for r in reference if (r['view'],r['lights'],r['mode'])==('default','512','forward'))
    material=next(r for r in read(root.parent/'deferred/checks','attributes.csv') if r['scene']=='Afterglow')
    check(int(after['visible'])==int(material['covered'])==85072,'masked sample missing')
    print('PASS 14 ownership tests, 224 comparisons and 85 pixel audits')

if __name__=='__main__':
    verify(Path(__file__).resolve().parents[1]/'docs'/'ownership')
