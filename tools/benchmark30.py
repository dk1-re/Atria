"""Replay the Atria 3.0 release experiments. Uses the Python standard library.

The output retains original CSV files, reference images and optionally raw
bottom-up motion clips. Use a new output directory for independent measurements.
"""
from pathlib import Path
import argparse, json, subprocess, time, hashlib
ROOT=Path(__file__).resolve().parents[1]
SCENES=['Orbit','Sundial','Aurora','Harbor','StudioPair','Alloy','Aurelia','Duet','Embers','Afterglow']
SUITES=('aa','motion','sr','rt','track','mirrors','frames','checks','vk')

def experiments(studio=False,streams=False):
    common='--path deferred --gbuffer compact --no-markers --time 1.25'
    draw=common+' --draw mdi'
    gallery='studio-next' if studio else 'next'
    for category,ids,flags in [
        ('aa',[4,3,7],common+' --aa-bench --repeats 32'),
        ('motion',[4,3,7],common+' --motion-lab --repeats 24'+(' --motion-frames' if streams else '')),
        ('sr',[1,2,3,4,5,7,8,10],draw+' --sr-bench --repeats 32'),
        ('rt',[1,2,3,4,5,6,7],draw+' --rt-bench --rt-angle 7 --rt-stride 2 --rt-reference 128 --repeats 24'),
        ('track',[1,3],draw+' --rt-track --rt-angle 7 --rt-stride 1 --rt-reference 96 --repeats 48'),
        ('mirrors',[1,3,7],draw+' --mirror-bench --repeats 32'),
        ('frames',[1,3,7],draw+' --frame-bench --repeats 48'),
        ('checks',[1,7],draw+' --rt-check'),
        ('checks',[3],draw+' --sr-check'),
    ]:
        w,h=(960,540) if category=='track' else (1280,720)
        for scene in ids:
            if scene>6 and studio:continue
            yield category,SCENES[scene-1],['--config',f'scenes/{gallery}.json','--scene',str(scene),
                  '--width',str(w),'--height',str(h),*flags.split()]
    for name,w,h in [('odd',389,223),('720',1280,720),('1080',1920,1080)]:
        yield 'vk',name,['--width',str(w),'--height',str(h),'--frames','96','--wide']

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('folder',type=Path)
    p.add_argument('--suite',nargs='+',choices=SUITES,default=SUITES)
    p.add_argument('--only',nargs='+',help='Filter to one or more scene names, e.g. Orbit Harbor')
    p.add_argument('--studio',action='store_true')
    p.add_argument('--streams',action='store_true',help='Also save four raw motion streams per AA scene')
    p.add_argument('--resume',action='store_true',help='Skip successful runs of the same binary and options')
    p.add_argument('--bin',type=Path,default=ROOT/'bin')
    args=p.parse_args()
    folder=args.folder.resolve()
    bins=args.bin.resolve()
    studio=args.studio or not (ROOT/'assets/Sponza/Sponza.gltf').exists()
    jobs=[v for v in experiments(studio,args.streams) if v[0] in args.suite and (not args.only or v[1] in args.only)]
    if not jobs:p.error('No matching experiments')
    for index,(suite,scene,flags) in enumerate(jobs):
        name='AtriaVk.exe' if suite=='vk' else 'Atria.exe'
        file=bins/name
        data={'binary':name,'sha256':hashlib.sha256(file.read_bytes()).hexdigest(),'args':flags}
        dest=folder/suite/scene
        marker=dest/'run.json'
        print(f'[{index+1}/{len(jobs)}] {suite} / {scene}',flush=True)
        if args.resume and marker.is_file() and json.loads(marker.read_text(encoding='utf-8'))==data:
            continue
        if dest.exists() and any(dest.iterdir()) and not args.resume:
            p.error(f'Use a new directory or --resume. Existing output: {dest}')
        dest.mkdir(parents=True,exist_ok=True)
        if marker.exists():marker.unlink()
        command=[str(file),'--out',str(dest),*flags]
        if suite!='vk':command[1:1]=['--root',str(ROOT)]
        start=time.monotonic()
        result=subprocess.run(command,cwd=ROOT,capture_output=True,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        log=dest/'atria.log'
        if suite=='vk':log.write_bytes(result.stdout+result.stderr)
        text=log.read_text(encoding='utf-8-sig',errors='replace') if log.is_file() else ''
        if result.returncode!=0 or ('PASS Vulkan' if suite=='vk' else 'GL errors: 0') not in text:
            raise RuntimeError(f'Run failed, inspect {log}\n{text[-800:]}')
        marker.write_text(json.dumps(data,indent=2)+'\n',encoding='utf-8')
        print(f'  OK {time.monotonic()-start:.1f}s',flush=True)
    print(f'Completed {len(jobs)} runs in {folder}')
if __name__=='__main__':main()
