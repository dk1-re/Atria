"""Render the Atria 2.0 feature reel. Full Windows distribution, FFmpeg with libass and libx264.
The temporary raw streams require approximately 13 GiB. No interpolation or remote assets.
"""
import argparse, csv, re, shutil, subprocess
from pathlib import Path

root=Path(__file__).resolve().parents[1]
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('--folder',type=Path,default=root/'captures'/'reel')
parser.add_argument('--ffmpeg',default='ffmpeg')
parser.add_argument('--encode-only',action='store_true')
parser.add_argument('--render-only',action='store_true')
options=parser.parse_args()
d=options.folder.resolve()
d.mkdir(parents=True,exist_ok=True)
ff=shutil.which(options.ffmpeg) or str(Path(options.ffmpeg).resolve())
ff=str(Path(ff).resolve())
flags=getattr(subprocess,'CREATE_NO_WINDOW',0)
clips={
  "gallery": [
    "aurora",
    6,
    "--draw hiz --sun-shadow pcss --contact --reflections hybrid"
  ],
  "sources": [
    "aurora",
    6,
    "--draw hiz --sun-shadow pcss --contact --reflections hybrid --inspect hits"
  ],
  "light": [
    "day",
    5.5,
    "--draw hiz --sun-shadow pcss --contact"
  ],
  "splits": [
    "day",
    5.5,
    "--draw hiz --sun-shadow pcss --contact --inspect cascades"
  ],
  "city": [
    "harbor",
    8,
    "--draw hiz --visibility-map"
  ],
  "motion": [
    "parallax",
    6,
    "--draw mdi"
  ],
  "velocity": [
    "parallax",
    6,
    "--draw mdi --inspect velocity"
  ],
  "night": [
    "embers",
    8,
    "--draw mdi --reflections hybrid --sun-shadow pcss --contact"
  ]
}
for name,(scene,seconds,args) in clips.items():
    folder=d/name
    if not options.encode_only:
        command=[str(root/'bin'/'Atria.exe'),'--config',str(root/'scenes'/(scene+'.json')),
                 '--path','deferred','--gbuffer','compact','--taa','--tour-frames','--fps','30',
                 '--width','1920','--height','1080','--out',str(folder),*args.split()]
        subprocess.run(command,check=True,cwd=root,creationflags=flags)
    n=int(seconds*30)
    if (folder/'tour.rgba').stat().st_size!=n*1920*1080*4:
        raise ValueError('Wrong frame count for '+name)
    if 'GL errors: 0' not in (folder/'atria.log').read_text(encoding='utf-8-sig'):
        raise ValueError('Incomplete capture '+name)
    with (folder/'tour.csv').open(encoding='utf-8',newline='') as stream:
        records=list(csv.DictReader(stream))
    if len(records)!=n or any(int(row['frame'])!=i or abs(float(row['seconds'])-i/30)>.00001 for i,row in enumerate(records)):
        raise ValueError('Missing frame for '+name)
for normal,diagnostic in [('gallery','sources'),('motion','velocity'),('light','splits')]:
    if (d/normal/'tour.csv').read_bytes()!=(d/diagnostic/'tour.csv').read_bytes():
        raise ValueError('Unmatched tracks: '+normal)
if options.render_only:
    raise SystemExit
a='''[Script Info]
Title: Atria 2.0
PlayResX: 1920
PlayResY: 1080
ScriptType: v4.00+
ScaledBorderAndShadow: yes
WrapStyle: 2
YCbCr Matrix: TV.709

[V4+ Styles]
Format: Name, Fontname, Fontsize, PrimaryColour, SecondaryColour, OutlineColour, BackColour, Bold, Italic, Underline, StrikeOut, ScaleX, ScaleY, Spacing, Angle, BorderStyle, Outline, Shadow, Alignment, MarginL, MarginR, MarginV, Encoding
Style: CN,Microsoft YaHei,44,&H00FFFFFF,&H00FFFFFF,&H40140E09,&H60140907,0,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1
Style: Latin,Segoe UI,42,&H00FFFFFF,&H00FFFFFF,&H40140E09,&H60140907,-1,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1
Style: Mono,Consolas,32,&H00FFFFFF,&H00FFFFFF,&H40140E09,&H60140907,-1,0,0,0,100,100,0,0,1,0,0,7,0,0,0,1

[Events]
Format: Layer, Start, End, Style, Name, MarginL, MarginR, MarginV, Effect, Text
'''
events=[]
def stamp(t):
    n=int(t*100+.00001)
    return f'{n//360000}:{n//6000%60:02}:{n//100%60:02}.{n%100:02}'
def add(t,end,z,style,content):
    events.append(f'Dialogue: {z},{stamp(t)},{stamp(end)},{style},,0,0,0,,{content}\n')
cream='F2F5F9';gold='FFC074';teal='68E2CD';grey='B4C5D2';dark='08101A'
def col(rgb):return '&H'+rgb[4:]+rgb[2:4]+rgb[:2]+'&'
def box(t,end,x,y,w,h,color=dark,alpha=33,r=10,z=1,fade=''):
    path=f'm {r} 0 l {w-r} 0 b {w} 0 {w} 0 {w} {r} l {w} {h-r} b {w} {h} {w} {h} {w-r} {h} l {r} {h} b 0 {h} 0 {h} 0 {h-r} l 0 {r} b 0 0 0 0 {r} 0'
    add(t,end,z,'CN',r'{\an7\pos(%d,%d)\bord0\shad0\p1\c%s\alpha&H%02X&%s}'%(x,y,col(color),alpha,fade)+path+r'{\p0}')
def txt(t,end,x,y,text,size=36,color=cream,bold=True,style='CN',z=4,extra=''):
    add(t,end,z,style,r'{\an7\pos(%d,%d)\fs%d\c%s\b%d%s}'%(x,y,size,col(color),int(bold),extra)+text)
def badge(t,end,num,label):
    box(t,end,70,58,430,63,dark,34,12)
    txt(t,end,92,72,'ATRIA',32,cream,style='Latin',extra=r'\fsp3')
    box(t,end,224,75,2,29,'6D7E88',60,0,2)
    txt(t,end,246,73,num,31,gold,style='Mono')
    txt(t,end,305,73,label,28,cream)
def caption(t,end,title,note,width=1030):
    f=r'\fad(150,120)'
    box(t,end,70,829,width,169,dark,31,15,1,f)
    box(t,end,70,851,5,122,gold,0,2,2,f)
    txt(t,end,105,851,title,49,cream,True,extra=f)
    txt(t,end,107,925,note,32,'C1D3E0',False,extra=f)

def sign(t,end,x,y,text,width,color):
    box(t,end,x,y,width,60,dark,25,10)
    box(t,end,x+17,y+19,9,22,color,0,4,2)
    txt(t,end,x+43,y+11,text,29,cream)

def split(t,finish,title):
    box(t,finish,959,0,2,1080,'F4F9FD',49,0,0)
    sign(t,finish,752,60,'合成画面',182,teal)
    sign(t,finish,986,60,title,210,gold)
badge(0,6,'01','镜面展厅')
caption(.18,2.48,'Atria 2.0   /   实时渲染','C++20    ·    OpenGL 4.5    ·    Intel UHD 770 实机逐帧导出',990)
split(2.78,4.98,'反射命中')
caption(2.74,5.86,'屏幕反射与局部探针','青色标出反射线命中的位置，画外由探针补充。',929)
badge(6,12,'02','旋转展台')
split(7.96,10.65,'运动矢量')
caption(6.19,8.90,'时间抗锯齿','同时记录相机位移和每个头盔的旋转。',785)
caption(9.04,11.86,'重投影上一帧的颜色','深度不吻合时拒绝历史，减少轮廓拖影。',815)
badge(12,17.5,'03','日光中庭')
split(13.54,15.91,'级联范围')
caption(12.15,14.87,'四级日光阴影','不同颜色标出四个距离区间，近处保留更多细节。',944)
caption(14.98,17.42,'软阴影与接触阴影','遮挡物离地越高，半影通常越宽。',716)
badge(17.5,25.5,'04','临港夜航')
caption(17.62,21.15,'GPU 决定哪些批次参与着色','953 个候选批次，按视锥和当前帧深度筛选。',905)
caption(21.29,25.38,'同一条街道，两个绘制组','楼体和道路各提交一次不透明着色调用。',846)
with (d/'city/visibility.csv').open(newline='',encoding='utf-8') as stream:
    poses=list(csv.DictReader(stream))
if len(poses)!=240 or (d/'city/visibility.rgba').stat().st_size!=240*640*640*4:
    raise ValueError('Incomplete map sequence')
box(17.5,25.5,1427,57,424,455,dark,27,13,1)
box(17.5,25.5,1438,68,402,402,'637988',0,1,2)
# The actual map is composited last, inside the border.
for j,(label,tint) in enumerate([('着色','6CE4CA'),('遮挡','FF965A'),('视野外','BFCDDC')]):
    txt(17.5,25.5,1445+j*133,475,label,23,tint,True)
for i,row in enumerate(poses):
    if i!=int(row['frame']) or sum(int(row[k]) for k in ['occluded','retained','frustum'])!=953:
        raise ValueError('Corrupt visibility record')
    t=17.5+i/30
    for j,key in enumerate(['retained','occluded','frustum']):
        txt(t,t+1/30,1502+j*133+(17 if j==2 else 0),475,row[key],26,cream,True,'Mono')
badge(25.5,33.5,'05','火光回廊')
caption(25.77,28.68,'在同一帧中组合新效果','时间抗锯齿、混合反射、四级软阴影和接触阴影。',957)
fade=r'\fad(190,160)'
box(28.88,33.37,70,694,861,308,dark,23,17,1,fade)
txt(28.88,33.37,102,719,'Atria 2.0    /    图像验证',43,cream,True,extra=fade)
for i,(label,value) in enumerate([('回归测试通过','36 / 36'),('CPU 与 GPU 核对的采样点','12,034,926'),('76 组画面中的 RGB 差异像素','0')]):
    y=789+i*60
    txt(28.88,33.37,104,y,label,32,'C5D4E0',False,extra=fade)
    txt(28.88,33.37,887-20*len(value),y,value,39,teal if i!=1 else gold,True,'Mono',extra=fade)
(d/'captions.ass').write_text(a+''.join(events),encoding='utf-8-sig')
cmd=[ff,'-hide_banner','-loglevel','info','-y','-filter_complex_threads','5']
chain=[]
sources=['gallery','sources','motion','velocity','light','splits','city','night','map']
for i,name in enumerate(sources):
    is_map=name=='map'
    src=d/'city'/'visibility.rgba' if is_map else d/name/'tour.rgba'
    cmd.extend(['-f','rawvideo','-pixel_format','rgba','-video_size','640x640' if is_map else '1920x1080','-framerate','30','-i',str(src)])
    if not is_map:
        chain.append(f'[{i}:v]vflip,format=gbrp,setpts=PTS-STARTPTS[v{i}]')
for i,(start,finish) in enumerate([(2.27,4.99),(1.45,4.67),(1.0,3.93)]):
    # A half-second cosine wipe reveals the matching diagnostic pass on the right.
    split_x=f'(0.75+0.25*cos(PI*clip((T-{start})*2,0,1))+0.25*(1-cos(PI*clip((T-{finish})*2,0,1))))'
    chain.append(f"[v{2*i}][v{2*i+1}]blend=all_expr='if(lt(X,W*{split_x}),A,B)':shortest=1[p{i}]")
chain.append('[p0][p1][p2][v6][v7]concat=n=5:v=1:a=0,scale=out_color_matrix=bt709,format=yuv420p,ass=captions.ass[captioned]')
chain.append('[8:v]vflip,scale=398:398:flags=lanczos:out_color_matrix=bt709,format=yuv420p,setpts=PTS-STARTPTS+17.5/TB[map]')
chain.append("[captioned][map]overlay=1440:70:eof_action=pass:enable='gte(t,17.5)*lt(t,25.5)',fade=t=in:s=0:n=7,fade=t=out:s=994:n=11[out]")
dest=d/'Atria-2.0-Showcase.mp4'
cmd.extend(['-filter_complex',';'.join(chain),'-map','[out]','-an','-r','30','-c:v','libx264','-threads','8','-preset','fast',
            '-crf','17','-pix_fmt','yuv420p','-colorspace','bt709','-color_trc','bt709','-color_primaries','bt709','-movflags','+faststart',
            '-metadata','title=Atria 2.0 | Rendering and visibility',str(dest)])
with (d/'encode.log').open('w',encoding='utf-8') as log:
    subprocess.run(cmd,cwd=d,stderr=log,check=True,creationflags=flags)
p=subprocess.run([ff,'-xerror','-loglevel','error','-i',str(dest),'-progress','pipe:1','-f','null','-'],
                 stdout=subprocess.PIPE,text=True,check=True,creationflags=flags)
if int(re.findall(r'^frame=(\d+)$',p.stdout,re.M)[-1])!=1005 or 'out_time=00:00:33.500000' not in p.stdout:
    raise ValueError(p.stdout[-300:])
print('PASS 1,005 frames / 33.5 s',dest.stat().st_size)
