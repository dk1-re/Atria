"""Check each layout against itself with a different cluster allocation."""
import sys
sys.dont_write_bytecode=True
from pathlib import Path
from itertools import product
from check_paths import timings, read, check, unique
from check_tuning import stages

ROOT=Path(__file__).resolve().parents[1]/'docs'/'combined'
PATHS=('forward','quality','packed')
VIEWS=('default','overhead')
LIGHTS=(128,1024)
MODES=tuple(m+'_'+p for m in PATHS for p in ('box','fine'))


def verify(d,size=None):
    data=unique(read(d,'combined.csv'),lambda r:(r['view'],int(r['lights']),r['base']),
                set(product(VIEWS,LIGHTS,[m+'_box' for m in PATHS])))
    dims={(int(row['width']),int(row['height'])) for row in data.values()}
    check(len(dims)==1 and (not size or size in dims),'dimensions')
    for k,row in data.items():
        check(row['fine']==k[2].replace('_box','_fine'),'wrong comparison',k)
        check(0 < int(row['active']) <= 92160 and 0 <= int(row['overflow']) <= 12960,'grid',k)
        check(0<=int(row['max_srgb_delta'])<=1 and 0<=float(row['mean_srgb_delta'])<=.0001 and
              0<=float(row['max_hdr_delta'])<=.005,'changed illumination',k)
        check(bool(int(row['changed']))==bool(int(row['max_srgb_delta'])),'changed count',k)
    summary=timings(d,MODES,12 if size else None,VIEWS,LIGHTS)
    stages(d,summary,dims.pop())
    print('PASS 12 like-for-like cluster allocation comparisons')


if __name__=='__main__':
    if len(sys.argv)>1:
        verify(Path(sys.argv[1]))
    else:
        for size in ((1280,720),(1920,1080)):
            verify(ROOT/str(size[1]),size)
