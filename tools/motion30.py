"""Encode the synchronized 15-second AA comparison from benchmark30.py --streams.

Python 3.10+, Pillow, NumPy and FFmpeg, using the full Windows distribution.
The graph and MAE labels always refer to the entire original image.
"""
from pathlib import Path
from PIL import Image,ImageDraw
import numpy as np
import argparse,csv,math
from reel30_compose import W,H,WHITE,INK,CYAN,GOLD,ICE,Video,mark,title

VIEWS=[
    ('Harbor','临港夜航','窗格、灯列和桥梁边缘',520,252),
    ('Aurora','镜面展厅','透明镜片和金属轮廓',338,26),
    ('Aurelia','中庭','拱顶、立柱与栏杆',620,220)]
LABELS=[('legacy','2.0  TAA',GOLD),('adaptive','3.0  自适应 TAA',CYAN),('reference','16 次采样参考图',ICE)]
MUTED=(137,159,177)
EDGE=(42,64,78)

def load(folder):
    with (folder/'motion-track.csv').open(encoding='utf-8-sig',newline='') as f:rows=list(csv.DictReader(f))
    metrics={}
    for key in ('legacy','adaptive'):
        values=[v for v in rows if v['method']==key]
        if [int(r['frame']) for r in values]!=list(range(24)):raise ValueError('Expected 24 frames')
        metrics[key]=values
    streams={}
    for label,_,__ in LABELS:
        raw=folder/(label+'.rgba')
        if raw.stat().st_size!=1280*720*4*24:raise ValueError(f'{label} stream incomplete')
        streams[label]=np.memmap(raw,dtype='u1',mode='r',shape=(24,720,1280,4))
    return streams,metrics

def draw(scope,video_index,idx,clips,rows):
    scene,cn,detail,x,y=scope
    frame=Image.new('RGB',(W,H),(8,15,23))
    d=ImageDraw.Draw(frame)
    mark(d,79,62,22)
    title(d,(120,62),'ATRIA   3.0','e',37,WHITE)
    title(d,(358,65),'运动抗锯齿对照','b',32,WHITE)
    title(d,(1862,62),f'0{video_index+1}    /    03      ·      {cn}','b',31,ICE,'rm')
    d.line((58,118,1862,118),fill=EDGE,width=2)
    for k,(key,label,ink) in enumerate(LABELS):
        origin=58+614*k
        title(d,(origin,165),label,'b',32,ink)
        metric=f"MAE   {float(rows[key][idx]['mae']):.3f}" if k<2 else '1280 × 720'
        title(d,(origin+576,167),metric,'m',24,WHITE,'rm')
        patch=clips[key][idx,720-y-240:720-y,x:x+288,:3][::-1]
        frame.paste(Image.fromarray(np.ascontiguousarray(patch)).resize((576,480),Image.Resampling.NEAREST),(origin,208))
        d.line((origin,689,origin+575,689),fill=ink,width=3)
    # An overview of this exact frame identifies the comparison region.
    thumb=Image.fromarray(np.ascontiguousarray(clips['reference'][idx,::-1,:,:3]))
    d2=ImageDraw.Draw(thumb)
    d2.rectangle((x-3,y-3,x+291,y+243),outline='#071419',width=12)
    d2.rectangle((x-3,y-3,x+291,y+243),outline=CYAN,width=6)
    frame.paste(thumb.resize((448,252),Image.Resampling.LANCZOS),(58,749))
    phase=['横移','反向','停稳'][idx//8]
    title(d,(550,775),phase,'b',38,WHITE)
    title(d,(682,777),f'{idx+1:02} / 24','m',28,CYAN)
    title(d,(549,843),detail,'c',26,ICE)
    title(d,(549,900),'同步裁切 · 局部放大 2×','c',24,MUTED)
    title(d,(549,949),'每个原始帧停留 0.2 秒','c',24,MUTED)
    title(d,(1075,759),'全图平均绝对误差   /   越低越好','c',24,ICE)
    maximum=math.ceil(max(float(r['mae']) for a in rows.values() for r in a)*1.10*2)/2
    def xy(i,v):return (round(1130+i*730/23),round(980-v*155/maximum))
    for v in (0,maximum/2,maximum):
        line_y=xy(0,v)[1]
        d.line((1130,line_y,1860,line_y),fill=EDGE,width=1)
        title(d,(1114,line_y),f'{v:g}','m',20,MUTED,'rm')
    for i in (7.5,15.5):
        xg=xy(i,0)[0]
        d.line((xg,815,xg,987),fill=EDGE,width=1)
    for i,l in enumerate(('横移','反向','停稳')):
        title(d,(xy(3.5+8*i,0)[0],1011),l,'c',21,WHITE if i==idx//8 else MUTED,'mm')
    d.line((xy(idx,0),xy(idx,maximum)),fill=(144,161,169),width=2)
    for key,_,col in LABELS[:2]:
        line=[xy(i,float(row['mae'])) for i,row in enumerate(rows[key])]
        d.line(line,fill=col,width=4,joint='curve')
        a,b=line[idx]
        d.ellipse((a-8,b-8,a+8,b+8),outline=INK,fill=col,width=2)
    return frame

def encode(folder,out,ff,frames_only):
    out.mkdir(exist_ok=True,parents=True)
    if frames_only:
        for k,view in enumerate(VIEWS):
            stream,rows=load(folder/view[0])
            draw(view,k,7,stream,rows).save(out/(view[0]+'-taa.png'))
        return
    with Video(out/'Motion.mp4',ff,input_fps=5) as video:
        for k,view in enumerate(VIEWS):
            stream,rows=load(folder/view[0])
            for idx in range(24):
                frame=draw(view,k,idx,stream,rows)
                if idx==7:frame.save(out/(view[0]+'-taa.png'))
                # 24 source frames at six ticks each, plus a six-tick hold.
                video.frame(frame)
                if idx==23:video.frame(frame)
            print(view[0],150,'frames',flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('folder',type=Path,help='Folder containing the three motion/Scene directories')
    p.add_argument('--out',type=Path)
    p.add_argument('--ffmpeg',default='ffmpeg')
    p.add_argument('--frames-only',action='store_true')
    args=p.parse_args()
    encode(args.folder/'motion',args.out or args.folder,args.ffmpeg,args.frames_only)
