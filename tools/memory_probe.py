"""Start a fresh process for each 1x or 4x still. Read DXGI process residency separately from attachment sizes."""
from pathlib import Path
import argparse
import csv
import hashlib
import re
import subprocess

BASE=Path(__file__).resolve().parents[1]
FORMATS={'clustered':0,'quality':32,'compact':16}
SIZES=[(1280,720),(1920,1080)]


def main():
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--exe',type=Path,default=BASE/'bin/Atria.exe')
    cli.add_argument('--out',type=Path)
    cli.add_argument('--msaa',action='store_true',help='4x MSAA, 1024 lights, including both optimization stages')
    args=cli.parse_args()
    directory=(args.out or BASE/'captures'/('msaa/memory' if args.msaa else 'memory')).resolve()
    samples=4 if args.msaa else 1
    modes=list(FORMATS)
    if args.msaa:
        modes=['clustered']+[fmt+'_'+rate for fmt in ('quality','compact') for rate in ('full','shared','adaptive')]
    directory.mkdir(exist_ok=True,parents=True)
    images={}
    with (directory/'memory.csv').open('w',encoding='utf-8',newline='') as file:
        output=csv.writer(file)
        extra=['samples','classification_bytes','hdr_bytes','resolved_hdr_and_depth_bytes'] if args.msaa else []
        output.writerow(['width','height','trial','order','mode','color_bytes','depth_stencil_bytes','owner_bytes','dxgi_process_local_bytes','png_sha256']+extra)
        for w,h in SIZES:
            for trial in range(3):
                for order in range(len(modes)):
                    name=modes[((3 if args.msaa else 1)*trial+order)%len(modes)]
                    fmt,_,rate=name.partition('_')
                    folder=directory/str(h)/name/str(trial+1)
                    flags=['--path','clustered'] if name=='clustered' else ['--path','deferred','--gbuffer',fmt]
                    if rate:flags+=['--msaa-lighting',rate]
                    subprocess.run([str(args.exe.resolve()),'--root',str(BASE),'--out',str(folder),
                        '--config',str(BASE/'scenes/night.json'),'--pose','default','--no-markers',
                        '--time','1.25','--lights','1024' if args.msaa else '512',
                        '--width',str(w),'--height',str(h),'--samples',str(samples),'--capture',*flags],
                        creationflags=subprocess.CREATE_NO_WINDOW,check=True)
                    log=(folder/'atria.log').read_text(encoding='utf-8-sig')
                    if 'GL errors: 0' not in log:
                        raise ValueError('GL errors in '+str(folder))
                    match=re.search(r'DXGI local process bytes: (\d+)',log)
                    resident=int(match.group(1)) if match else ''
                    color=w*h*FORMATS[fmt]*samples
                    stencil=0
                    if rate:
                        match=re.search(r'MSAA 4x [|] lighting (\w+) [|] classification bytes (\d+)',log)
                        if not match or match.group(1)!=rate:
                            raise ValueError('Wrong sample policy')
                        stencil=int(match.group(2))
                        if stencil not in ((0,) if rate=='full' else (4*w*h,16*w*h)):
                            raise ValueError('Unexpected stencil size')
                    if color and ('| bytes '+str(color)) not in log:
                        raise ValueError('Unexpected G-buffer payload')
                    digest=hashlib.sha256((folder/'frame.png').read_bytes()).hexdigest()
                    if images.setdefault((w,h,name),digest)!=digest:
                        raise ValueError('Repeated frame changed: '+name)
                    channel=w*h*4*samples
                    other=[samples,stencil,channel*2,w*h*12] if args.msaa else []
                    output.writerow([w,h,trial+1,order,name,color,channel,channel,resident,digest]+other)
                    file.flush()
                    print(h,name,trial+1,resident if resident!='' else 'DXGI unavailable',flush=True)
    print(f'PASS {len(images)*3} fresh processes and {len(images)} deterministic renders')


if __name__=='__main__':
    main()
