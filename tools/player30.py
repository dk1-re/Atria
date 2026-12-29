"""Make a chaptered offline player and a 720p preview after tools/reel30.py."""
from pathlib import Path
import argparse,base64,csv,io,subprocess
from PIL import Image
ROOT=Path(__file__).resolve().parents[1]
CHAPTERS=[
    ('orbit','环廊旋结','环廊旋结 · 混合渲染'),
    ('aurora','离屏反射','离屏反射 · 光线命中范围'),
    ('sundial','阴影降噪','阴影降噪 · 单采样与神经滤波'),
    ('harbor','2× 超分','临港夜航 · 双线性与神经超分'),
    ('studio-duet','双网络','双盔展台 · 两次神经推理'),
    ('alloy','材质球','材质球 · 粗糙度与反射'),
    ('day','镂空投影','中庭 · 叶片透明遮罩'),
    ('embers','火光回廊','火光回廊 · 动态局部光'),
]

def uri(file,width):
    out=io.BytesIO()
    with Image.open(file) as im:
        im.convert('RGB').resize((width,width*9//16),Image.Resampling.LANCZOS).save(out,format='JPEG',quality=91,optimize=True)
    return 'data:image/jpeg;base64,'+base64.b64encode(out.getvalue()).decode('ascii')

def player(folder,studio,ffmpeg,skip):
    n=6 if studio else 8
    title='Studio' if studio else 'Showcase'
    video=folder/(title+'.mp4')
    preview=folder/(title+'-720p.mp4')
    with (folder/(title+'-cuts.csv')).open(encoding='utf-8-sig',newline='') as f:rows=list(csv.DictReader(f))
    if len(rows)!=n:raise ValueError('Player needs a complete capture')
    offset=0
    parts=[]
    for i,(shot,name,description) in enumerate(CHAPTERS[:n]):
        r=rows[i]
        if r['shot']!=shot or int(r['start_frame'])!=offset:raise ValueError('Chapter order mismatch')
        t=offset//30
        offset+=int(r['shown_frames'])
        image=uri(folder/(shot+'-clean.png'),352)
        parts.append(f'<button type="button" aria-current="{str(i==0).lower()}" data-at="{t}" data-name="{description}"><span class="thumb"><img alt="" src="{image}"><time datetime="PT{t}S">00:{t:02}</time></span><b>{name}</b></button>')
    if offset!=(1080 if studio else 1440):raise ValueError('Frame count mismatch')
    if not skip:
        cmd=[ffmpeg,'-y','-loglevel','error','-i',str(video),'-an','-vf','scale=1280:720:flags=lanczos',
             '-threads','6','-c:v','libx264','-preset','fast','-crf','21','-pix_fmt','yuv420p',
             '-g','30','-movflags','+faststart',str(preview)]
        subprocess.run(cmd,check=True,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
    content=(ROOT/'tools/player30-template.html').read_text(encoding='utf-8-sig')
    strings=dict(COUNT=str(n),HALF=str(n//2),SECONDS=str(offset//30),CHAPTERS=''.join(parts),TITLE=title,
                 POSTER=uri(folder/(title+'-orbit.png'),1280),
                 VIDEO='data:video/mp4;base64,'+base64.b64encode(preview.read_bytes()).decode('ascii'))
    for key,value in strings.items():content=content.replace('@@'+key+'@@',value)
    if '@@' in content or content.count('data-at=')!=n:raise ValueError('Unresolved player markup')
    saved=folder/(title+'.html')
    saved.write_text(content,encoding='utf-8')
    print(saved,saved.stat().st_size,'bytes,',n,'chapters,',offset//30,'seconds')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--folder',type=Path,default=ROOT/'captures'/'reel30')
    p.add_argument('--ffmpeg',default='ffmpeg')
    p.add_argument('--studio',action='store_true')
    p.add_argument('--reuse-preview',action='store_true')
    args=p.parse_args()
    player(args.folder.resolve(),args.studio,args.ffmpeg,args.reuse_preview)
