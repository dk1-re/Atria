from pathlib import Path
import csv,sys,argparse
from statistics import median
import re
def device(d):
    match=re.search(r'^(.+? / [0-9].*?)$',(d/'atria.log').read_text(encoding='utf-8-sig').replace('\r',''),re.M)
    return match.group(1) if match else 'unknown'
def rows(d):
    with (d/'path-timings.csv').open(encoding='utf-8-sig',newline='') as f:
        return {(r['view'],int(r['lights']),r['mode']):r for r in csv.DictReader(f)}
def main():
    parser=argparse.ArgumentParser(description="Compare a local Atria deferred run to the packaged machine, after validating both CSV sets.")
    parser.add_argument('directory',type=Path,help="Folder containing 720 and 1080 runs")
    parser.add_argument('--out',type=Path,help="Optional CSV output, must be a new file")
    parser.add_argument('--msaa',action='store_true',help='Compare 4x results only')
    args=parser.parse_args()
    base=Path(__file__).resolve().parents[1]
    sys.path.insert(0,str(base/'tests'));sys.dont_write_bytecode=True
    if args.msaa:
        from check_msaa import verify,MODES
    else:
        from check_deferred import verify,MODES
    records=[]
    for size in ((1280,720),(1920,1080)):
        label=str(size[1])
        a,b=base/'docs'/('msaa' if args.msaa else 'deferred')/label,args.directory/label
        if args.msaa:
            verify(a,archive=size,images=not (a.parent/'csv-only.txt').is_file())
        else:
            verify(a,False,size)
        verify(b)
        old,new=rows(a),rows(b)
        if old.keys()!=new.keys():raise ValueError('Missing runs')
        print(f'\n{label}p   {device(a)} -> {device(b)}')
        for key in old:
            x,y=old[key],new[key]
            if (int(y['width']),int(y['height']))!=size:raise ValueError('Resolution mismatch')
            r={'resolution':label,'view':key[0],'lights':key[1],'mode':key[2],
               'ref_device':device(a),'tested_device':device(b),'ref_frames':x['frames'],'tested_frames':y['frames']}
            for m in ('gpu_ms','gpu_p95_ms','cpu_ms','shading_ms'):
                ref,local=float(x[m]),float(y[m])
                r['ref_'+m]=ref;r['tested_'+m]=local
                r['change_pct_'+m]=round(100*(local/ref-1),5) if ref>0 else ''
            records.append(r)
        for mode in MODES:
            values=[r['change_pct_gpu_ms'] for r in records if r['resolution']==label and r['mode']==mode]
            print(f'{mode:12s} median of {len(values)} GPU time changes {median(values):+7.2f}%   range {min(values):+7.2f}% to {max(values):+7.2f}%')
    if args.out:
        with args.out.open('x',encoding='utf-8-sig',newline='') as f:
            writer=csv.DictWriter(f,fieldnames=list(records[0]))
            writer.writeheader();writer.writerows(records)
        print(f'Saved {len(records)} cases to {args.out}')
if __name__=='__main__':main()
