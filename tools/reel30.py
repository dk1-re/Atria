"""Render or encode the Atria 3.0 motion reel from deterministic camera paths.

Python 3.10+, Windows. Capturing requires only the built renderer. Encoding uses
NumPy, Pillow, FFmpeg (libx264), and the Windows UI fonts. A half-second preroll
is rendered but not shown. No interpolated output frames.
"""
import argparse, csv, json, subprocess
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
W,H,FPS,LEAD=1920,1080,30,15
# Each cubic Bezier control is [camera x,y,z, target x,y,z, vertical FOV].
# Interpolate in world space and render every step through Atria.
PATHS={
'orbit':[
    [-2.57,1.72,6.45, 0,1.52,.14,35.6],
    [-1.23,2.13,7.54, 0,1.42,.03,36.5],
    [ .89,3.06,7.86, 0,1.34,.04,36.9],
    [2.23,2.64,6.57, 0,1.35,.12,34.3]],
'aurora':[
    [7.08,1.59,2.14, 1.86,.73,-.22,38.7],
    [7.38,1.47,.87, 1.73,.69,-.24,39.2],
    [7.4,1.3,-.82, 1.67,.65,-.28,39.6],
    [6.65,1.46,-2.51, 1.56,.66,-.28,40.6]],
'sundial':[
    [2.82,4.14,4.21, .20,1.34,.26,41.3],
    [1.26,4.95,4.9, .09,1.34,.25,41.2],
    [-.36,4.93,5.32, -.12,1.42,.20,40.5],
    [-2.55,3.28,5.5, -.22,1.44,.16,38.8]],
'harbor':[
    [-.95,3.55,22.83, .42,4,-2,54.4],
    [-.32,4.44,20.45, -.1,4,-4,56.5],
    [.33,5.95,16.6, -.87,4.45,-6,57.5],
    [1.02,7.94,12.82, -1.5,4.7,-8.05,57.5]],
'studio-duet':[
    [5.9,1.94,1.26, 1.8,1.56,-.17,33.6],
    [6.34,1.85,.73, 1.72,1.50,-.26,33.9],
    [6.61,1.79,-.75, 1.68,1.53,-.31,33.3],
    [5.84,1.96,-1.58, 1.79,1.54,-.31,32.2]],
'alloy':[
    [-3.12,3.47,6.04, .08,.26,.42,42.8],
    [-1.98,4.82,6.34, .1,.29,.39,41.3],
    [.62,5.8,6.67, .1,.33,.34,39.6],
    [2.12,5.12,6.32, .0,.32,.32,39.1]],
'day':[
    [8.25,1.31,.18, -2.15,2.14,-.44,59.3],
    [6.93,1.51,-.13, -2.04,2.42,-.27,60],
    [5.18,2.06,-.45, -2.09,3.97,-.21,62.1],
    [3.8,2.64,-.59, -2.13,4.52,-.1,65]],
'embers':[
    [6.62,1.34,.15, 2.32,1.08,-.16,47.5],
    [5.8,1.37,-.06, 2.22,1.07,-.26,46.6],
    [5.29,1.43,-.51, 2.08,1.07,-.32,46.3],
    [4.87,1.52,-.73, 1.99,1.24,-.4,47.4]]
}
# We compare synchronized streams. The ray debug pass only affects final output.
BASE='--taa --rt neural --rt-stride 1 --rt-angle 6 --reflections bvh'
CLIPS=[
    ('orbit',6,{'main':BASE+' --rt-spp 2'}),
    ('aurora',6,{'main':BASE, 'hits':BASE+' --inspect hits'}),
    ('sundial',7,{k:BASE.replace('angle 6','angle 9')+suffix for k,suffix in
                   (('main',''),('sample',' --rt-view sample'),('filtered',' --rt-view filtered'))}),
    ('harbor',6,{'main':'--aa none --upscale neural','linear':'--aa none --upscale linear'}),
    ('studio-duet',6,{'main':BASE+' --upscale neural'}),
    ('alloy',5,{'main':BASE+' --rt-spp 2'}),
    ('day',6,{'main':'--taa --rt neural --rt-stride 2 --rt-angle 3.8 --rt-spp 2'}),
    ('embers',6,{'main':'--taa --rt neural --rt-stride 2 --rt-angle 4 --reflections bvh'})
]

def camera(shot,duration):
    config=json.loads((ROOT/'scenes'/(shot+'.json')).read_text(encoding='utf-8-sig'))
    length=duration*FPS
    config['duration']=duration+LEAD/FPS
    config['tour']=[]
    for i in range(length+1):
        t=i/length
        a=1-t
        coeff=(a*a*a,3*t*a*a,3*t*t*a,t*t*t)
        values=[round(sum(b*c for b,c in zip(axis,coeff)),7) for axis in zip(*PATHS[shot])]
        config['tour'].append({'at':round((LEAD+i)/FPS,7),'eye':values[:3],'look':values[3:6],'fov':values[6]})
    return json.dumps(config,ensure_ascii=False,separators=(',',':'))+'\n'

def check(folder,duration):
    count=duration*FPS+LEAD
    if (folder/'tour.rgba').stat().st_size!=count*W*H*4:
        raise RuntimeError(f'{folder} incomplete frame stream')
    if 'GL errors: 0' not in (folder/'atria.log').read_text(encoding='utf-8-sig'):
        raise RuntimeError(f'{folder} GL failure')
    with (folder/'tour.csv').open(encoding='utf-8-sig',newline='') as f:rows=list(csv.DictReader(f))
    if len(rows)!=count or not all(int(row['frame'])==i and abs(float(row['seconds'])-i/FPS)<1e-5
             and row['path']=='deferred' and int(row['samples'])==1 for i,row in enumerate(rows)):
        raise RuntimeError(f'{folder} incorrect frame order or path')
    return rows

def capture(base,clip,preview,exe):
    shot,seconds,tracks=clip
    config=base/(shot+'.json')
    config.write_text(camera(shot,seconds),encoding='utf-8')
    first=None
    for track,mode in tracks.items():
        if preview and track!='main':continue
        folder=base/(shot+'-'+track)
        print('Rendering',folder.name,mode,flush=True)
        size=(768,432,1) if preview else (W,H,FPS)
        cmd=[str(exe),'--root',str(ROOT),'--out',str(folder),'--config',str(config),
             '--width',str(size[0]),'--height',str(size[1]),'--fps',str(size[2]),
             '--path','deferred','--gbuffer','compact','--draw','mdi','--no-markers',
             '--shots' if preview else '--tour-frames',*mode.split()]
        subprocess.run(cmd,check=True,cwd=ROOT,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        if not preview:
            rows=check(folder,seconds)
            if first is None:first=rows
            if first!=rows:raise RuntimeError('Mismatched frame metadata: '+shot)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--folder',type=Path,default=ROOT/'captures'/'reel30')
    p.add_argument('--ffmpeg',default='ffmpeg')
    p.add_argument('--exe',type=Path,default=ROOT/'bin'/'Atria.exe')
    p.add_argument('--studio',action='store_true',help='Only the six portable scenes')
    p.add_argument('--select',nargs='+',choices=list(PATHS))
    action=p.add_mutually_exclusive_group()
    action.add_argument('--preview',action='store_true',help='Only render 768x432 shot checks at 1 fps')
    action.add_argument('--render-only',action='store_true')
    action.add_argument('--encode-only',action='store_true')
    args=p.parse_args()
    studio=args.studio or not (ROOT/'assets/Sponza/Sponza.gltf').exists()
    folder=args.folder.resolve()
    if args.preview:folder=folder/'preview'
    folder.mkdir(exist_ok=True,parents=True)
    clips=CLIPS[:6] if studio else CLIPS
    if args.select:
        clips=[c for c in clips if c[0] in args.select]
        if len(clips)!=len(set(args.select)):p.error('Missing scene in this package')
    if not args.encode_only:
        for clip in clips:capture(folder,clip,args.preview,args.exe.resolve())
    if not args.preview and not args.render_only:
        from reel30_compose import encode
        for shot,duration,tracks in clips:
            rows=[check(folder/(shot+'-'+v),duration) for v in tracks]
            if any(row!=rows[0] for row in rows):raise RuntimeError('Out of sync: '+shot)
        encode(folder,clips,args.ffmpeg,studio)
if __name__=='__main__':main()
