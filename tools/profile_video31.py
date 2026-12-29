"""Record the native F12 HUD in motion. This is a demonstration, not a timing pass.
Requires FFmpeg with libx264 for --encode. Capture data is bottom-up 720p RGBA.
"""
from pathlib import Path
import argparse,csv,subprocess,shutil

ROOT=Path(__file__).resolve().parents[1]
SCENES=[(1,'Orbit'),(3,'Aurora'),(7,'Aurelia')]
SIZE=1280*720*4

def capture(out,exe,frames,scenes):
    gallery='studio-next' if not (ROOT/'assets/Sponza/Sponza.gltf').exists() else 'next'
    needed=len(scenes)*frames*SIZE+64*1024**2
    if shutil.disk_usage(out).free<needed:raise OSError('Insufficient space for uncompressed capture')
    for i,name in scenes:
        path=out/name
        if path.exists() and any(path.iterdir()):raise FileExistsError(path)
        print('Recording',name,flush=True)
        flags='--width 1280 --height 720 --no-markers --time 1.25 --draw mdi --path deferred --gbuffer compact --taa --rt neural --rt-angle 6 --rt-stride 2 --reflections bvh --adaptive'
        subprocess.run([str(exe),'--root',str(ROOT),'--config',f'scenes/{gallery}.json','--scene',str(i),
                        '--out',str(path),'--profile-frames',str(frames),*flags.split()],cwd=ROOT,check=True,
                        creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        if (path/'profile.rgba').stat().st_size!=SIZE*frames:raise ValueError('Incorrect raw length')
        with (path/'performance.csv').open() as f:
            rows=list(csv.DictReader(f))
        assert len(rows)>=60 and all(int(r['scene'])==i for r in rows)
        assert 'GL errors: 0' in (path/'atria.log').read_text('utf-8',errors='replace')

def encode(out,app,scenes,frames,studio):
    name='Studio-Performance.mp4' if studio else 'Performance.mp4'
    cmd=[app,'-nostdin','-v','error','-n','-f','rawvideo','-pixel_format','rgba','-video_size','1280x720',
         '-framerate','30','-i','pipe:0','-an','-vf','vflip,scale=out_color_matrix=bt709,format=yuv420p',
         '-c:v','libx264','-crf','16','-preset','fast','-threads','4','-colorspace','bt709',
         '-color_trc','bt709','-color_primaries','bt709','-movflags','+faststart',str(out/name)]
    for i,scene in scenes:
        if (out/scene/'profile.rgba').stat().st_size!=SIZE*frames:raise ValueError('Wrong clip length')
    with subprocess.Popen(cmd,stdin=subprocess.PIPE) as process:
        for i,scene in scenes:
            with (out/scene/'profile.rgba').open('rb') as f:shutil.copyfileobj(f,process.stdin,1024**2)
        process.stdin.close()
        if process.wait()!=0:raise RuntimeError('FFmpeg encoding failed')
    subprocess.run([app,'-v','error','-xerror','-i',str(out/name),'-f','null','-'],check=True)
    print(out/name,'frames',len(scenes)*frames,flush=True)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('folder',type=Path)
    p.add_argument('--capture',action='store_true')
    p.add_argument('--encode',action='store_true')
    p.add_argument('--studio',action='store_true')
    p.add_argument('--frames',type=int,default=150)
    p.add_argument('--ffmpeg',default='ffmpeg')
    p.add_argument('--exe',type=Path,default=ROOT/'bin/Atria.exe')
    a=p.parse_args()
    if not a.capture and not a.encode:p.error('Use --capture and/or --encode')
    if not 1<=a.frames<=480:p.error('Expected 1..480 frames for each scene')
    out=a.folder.resolve();out.mkdir(exist_ok=True,parents=True)
    studio=a.studio or not (ROOT/'assets/Sponza/Sponza.gltf').exists()
    scenes=SCENES[:2] if studio else SCENES
    if a.capture:capture(out,a.exe.resolve(),a.frames,scenes)
    if a.encode:encode(out,a.ffmpeg,scenes,a.frames,studio)

if __name__=='__main__':main()
