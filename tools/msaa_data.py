"""Create an offline data bundle for docs/msaa.html from the packaged CSV files."""
import argparse
import csv
import json
import math
from pathlib import Path

def value(item):
    if item=='':
        return None
    try:
        number=int(item) if item.isdigit() else float(item)
    except ValueError:
        return item
    if not math.isfinite(number):
        raise ValueError('Invalid measurement')
    return number

def table(path):
    with path.open(encoding='utf-8-sig',newline='') as handle:
        return [{k:value(v) for k,v in row.items()} for row in csv.DictReader(handle)]

def dataset(base):
    out={}
    for label in ('720','1080'):
        root=base/label
        out[label]=dict(timings=table(root/'path-timings.csv'),images=table(root/'msaa.csv'),
                        coverage=table(root/'coverage.csv'))
    out['memory']=table(base/'memory.csv')
    out['motion']=table(base/'motion.csv')
    return out

if __name__=='__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('root',nargs='?',type=Path,default=Path(__file__).resolve().parents[1]/'docs/msaa')
    root=cli.parse_args().root
    data=dataset(root)
    (root/'measurements.js').write_text('window.atriaMS='+json.dumps(data,separators=(',',':'))+';\n',encoding='utf-8')
