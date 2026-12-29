"""Frame-accurate Atria 3.0 overlays. Requires Pillow, NumPy and FFmpeg."""
from pathlib import Path
from functools import lru_cache
import csv, os, subprocess, math
import numpy as np
from PIL import Image, ImageDraw, ImageFont

W,H,FPS,LEAD=1920,1080,30,15
WHITE=(246,249,251)
CYAN=(107,237,218)
GOLD=(255,187,84)
ICE=(194,211,221)
INK=(9,16,24)
FONTS={'c':'msyh.ttc','b':'msyhbd.ttc','e':'segoeuib.ttf','s':'segoeui.ttf','m':'consola.ttf'}
@lru_cache(maxsize=32)
def font(face,n):
    return ImageFont.truetype(str(Path(os.environ.get('WINDIR','C:/Windows'))/'Fonts'/FONTS[face]),n)

def title(d,xy,txt,face='b',n=30,col=WHITE,anchor='lm'):
    d.text(xy,txt,font=font(face,n),fill=col,anchor=anchor)

def label(d,x,y,text,accent=CYAN,n=27):
    length=math.ceil(d.textlength(text,font=font('b',n)))
    d.rounded_rectangle((x,y,x+length+58,y+n+31),radius=9,fill=(7,16,24,229))
    d.rounded_rectangle((x+16,y+15,x+20,y+n+15),radius=2,fill=accent)
    title(d,(x+34,y+(n+29)//2),text,'b',n)

def mark(d,x,y,r=28):
    pts=[(x-r,y+r*.86),(x,y-r),(x+r,y+r*.86),(x-r,y+r*.86)]
    d.line(pts,GOLD,max(3,int(r*.13)),joint='curve')
    d.ellipse((x-.18*r,y+.08*r,x+.18*r,y+.44*r),fill=GOLD)

@lru_cache(maxsize=3)
def shade(size,strength):
    values=(strength*np.linspace(0,1,size,dtype=np.float32)**1.25).astype(np.uint8)
    fill=Image.new('RGBA',(W,size),(2,8,15,255))
    fill.putalpha(Image.fromarray(values[:,None]).resize((W,size),Image.Resampling.NEAREST))
    return fill

def ramp(x,a,b):
    t=max(0.,min(1.,(x-a)/(b-a)))
    return t*t*(3-2*t)

def paste(back,layer,opacity=1.,pos=(0,0)):
    if opacity<=0:return
    alpha=layer.getchannel('A')
    if opacity<1:alpha=alpha.point([round(i*opacity) for i in range(256)])
    back.paste(layer,pos,alpha)

def read(stream,i):
    return Image.fromarray(np.ascontiguousarray(stream[i+LEAD,::-1,:,:3]))

def panel(frame,left,right,focus,crop):
    # Identical sensor-space crop on each side. Integer magnification uses
    # nearest sampling so a reconstruction comparison never adds sharpening.
    x,y=focus
    w,h=crop
    a,b=x-w//2,y-h//2
    if not (a>=0 and b>=0 and a+w<=W and b+h<=H):raise ValueError('Compare crop outside image')
    for start,image in ((0,left),(960,right)):
        part=image.crop((a,b,a+w,b+h)).resize((960,H),Image.Resampling.NEAREST)
        frame.paste(part,(start,0))
    d=ImageDraw.Draw(frame)
    d.rectangle((958,0,961,H),fill=(222,232,234))

CHAPTERS={
    'orbit':('01    /    ORBIT','混合渲染','三角形光追反射   /   软阴影   /   时间抗锯齿'),
    'aurora':('02    /    REFLECTIONS','镜头之外的倒影','橙色代表屏幕外命中，青色代表屏幕内命中'),
    'sundial':('03    /    VISIBILITY','单采样软阴影','每个采样点发出一条日光射线，再用历史帧和神经网络降噪'),
    'harbor':('04    /    SUPER RESOLUTION','细节重建','同一幅 960 × 540 输入，重建至 1920 × 1080'),
    'studio-duet':('05    /    STUDIO PAIR','两次神经推理','先重建日光可见度，再对最终画面做 2× 超分'),
    'alloy':('06    /    ALLOY','材质与反射','金属度和粗糙度共同影响高光与反射的表现'),
    'day':('07    /    AURELIA','镂空表面的投影','射线命中叶片时，按纹理透明度判断遮挡'),
    'embers':('08    /    EMBERS','火光回廊','动态局部灯光   /   体积雾   /   单次反射'),
}

@lru_cache(maxsize=16)
def caption(shot):
    layer=Image.new('RGBA',(W,382))
    if shot=='sundial':
        # Keep labels legible over the white portions of the visibility mask.
        grad=Image.new('RGBA',(W,382),(4,13,22,255))
        alpha=np.interp(np.arange(382),[0,136,264,381],[0,169,214,231]).astype(np.uint8)
        grad.putalpha(Image.fromarray(alpha[:,None]).resize((W,382),Image.Resampling.NEAREST))
        layer.alpha_composite(grad)
    else:layer.alpha_composite(shade(382,230))
    d=ImageDraw.Draw(layer)
    chapter,zh,desc=CHAPTERS[shot]
    title(d,(88,149),chapter,'m',24,GOLD)
    title(d,(85,217),zh,'b',52)
    title(d,(88,288),desc,'c',29,ICE)
    return layer

@lru_cache(maxsize=8)
def comparison(shot):
    layer=Image.new('RGBA',(W,137))
    d=ImageDraw.Draw(layer)
    if shot=='aurora':
        label(d,70,54,'单次光追反射',GOLD)
        label(d,1274,54,'橙色  屏幕外命中',GOLD,26)
        label(d,1578,54,'青色  屏幕内命中',CYAN,26)
    elif shot=='sundial':
        label(d,70,54,'原始可见度  /  1 SPP',GOLD)
        label(d,1030,54,'神经降噪  /  417 个参数',CYAN)
    elif shot=='harbor':
        label(d,70,54,'双线性  /  局部 2×',GOLD)
        label(d,1030,54,'神经超分  /  局部 2×',CYAN)
    return layer

@lru_cache(maxsize=1)
def intro():
    layer=Image.new('RGBA',(W,475))
    layer.alpha_composite(shade(475,226))
    d=ImageDraw.Draw(layer)
    mark(d,122,258,39)
    title(d,(196,252),'ATRIA','e',99)
    title(d,(525,255),'3.0','e',97,GOLD)
    title(d,(87,363),'实时混合渲染    /    C++  ·  OPENGL  ·  COMPUTE','b',30,WHITE)
    return layer

@lru_cache(maxsize=1)
def outro():
    layer=Image.new('RGBA',(W,335))
    layer.alpha_composite(shade(335,232))
    d=ImageDraw.Draw(layer)
    mark(d,114,162,29)
    title(d,(176,154),'ATRIA   3.0','e',57)
    title(d,(87,242),'Intel UHD Graphics 770   /   逐帧渲染   /   1920 × 1080   /   30 fps 播放','c',27,ICE)
    return layer

def compose(shot,streams,i,count,last):
    t=i/FPS
    src=read(streams['main'],i)
    frame=src
    if shot=='aurora':
        amount=ramp(t,.82,2.48)*(1-ramp(t,4.08,5.57))
        if amount>.001:
            boundary=int(W-.585*W*amount)
            right=read(streams['hits'],i)
            frame.paste(right.crop((boundary,0,W,H)),(boundary,0))
            ImageDraw.Draw(frame).rectangle((boundary-2,0,boundary+2,H),fill=WHITE)
            paste(frame,comparison(shot),ramp(t,1.15,1.57)*(1-ramp(t,4.1,4.53)))
    if shot in ('sundial','harbor'):
        strength=ramp(t,.6,1.02)*(1-ramp(t,4.42 if shot=='sundial' else 4.33,4.97))
        if strength>0:
            duo=Image.new('RGB',(W,H),INK)
            if shot=='sundial':
                panel(duo,read(streams['sample'],i),read(streams['filtered'],i),
                      (932,540),(960,1080))
            else:
                panel(duo,read(streams['linear'],i),src,(842,486),(480,540))
            paste(duo,comparison(shot))
            frame=Image.blend(src,duo,strength) if strength<1 else duo
    if shot=='orbit':
        paste(frame,intro(),ramp(t,.10,.66)*(1-ramp(t,2.68,3.48)),(0,H-475))
    else:
        start={'aurora':1.17,'harbor':.87,'sundial':.84}.get(shot,.20)
        end={'aurora':4.0,'harbor':3.65,'sundial':3.65,'alloy':2.8}.get(shot,3.83)
        if last:end=2.35
        alpha=ramp(t,start,start+.38)*(1-ramp(t,end,end+.48))
        if alpha>0:paste(frame,caption(shot),alpha,(0,H-382))
    if last:
        amount=ramp(t,count/FPS-2.0,count/FPS-1.50)
        if amount>0:paste(frame,outro(),amount,(0,H-335))
        level=1-ramp(i,count-12,count-1)
        if level<1:frame=Image.blend(Image.new('RGB',(W,H),(3,9,16)),frame,level)
    return frame

class Video:
    def __init__(self,file,ffmpeg,input_fps=FPS):
        self.input_fps=input_fps
        self.path=file
        self.ffmpeg=ffmpeg
    def __enter__(self):
        args=[self.ffmpeg,'-loglevel','error','-y','-f','rawvideo','-pix_fmt','rgb24',
              '-s',f'{W}x{H}','-framerate',str(self.input_fps),'-i','-','-an','-r',str(FPS),'-fps_mode','cfr',
              '-vf','scale=out_color_matrix=bt709:out_range=tv,format=yuv420p',
              '-c:v','libx264','-preset','medium','-crf','15','-threads','6','-g','30',
              '-colorspace','bt709','-color_trc','bt709','-color_primaries','bt709',
              '-movflags','+faststart',str(self.path)]
        self.proc=subprocess.Popen(args,stdin=subprocess.PIPE,creationflags=getattr(subprocess,'CREATE_NO_WINDOW',0))
        return self
    def frame(self,frame):
        if frame.size!=(W,H) or frame.mode!='RGB':raise ValueError('Invalid frame')
        self.proc.stdin.write(frame.tobytes())
    def __exit__(self,t,v,tb):
        try:self.proc.stdin.close()
        finally:rc=self.proc.wait()
        if not t and rc:raise RuntimeError(f'FFmpeg exited {rc}')

def encode(folder,clips,ffmpeg,studio):
    name='Studio' if studio else 'Showcase'
    output=folder/(name+'.mp4')
    with Video(output,ffmpeg) as video, (folder/(name+'-cuts.csv')).open('w',encoding='utf-8',newline='') as manifest:
        table=csv.writer(manifest)
        table.writerow(['shot','start_frame','shown_frames','warmup','source_frames','width','height','fps','tracks'])
        offset=0
        for shot,duration,tracks in clips:
            n=duration*FPS
            streams={k:np.memmap(folder/(shot+'-'+k)/'tour.rgba',mode='r',dtype='u1',
                                  shape=(n+LEAD,H,W,4)) for k in tracks}
            print('Encoding',shot,offset,n,flush=True)
            table.writerow([shot,offset,n,LEAD,n+LEAD,W,H,FPS,' '.join(tracks)])
            for i in range(n):
                frame=compose(shot,streams,i,n,shot==clips[-1][0])
                if i==FPS*2:frame.save(folder/(name+'-'+shot+'.png'))
                if i==FPS*4:read(streams['main'],i).save(folder/(shot+'-clean.png'))
                video.frame(frame)
            offset+=n
            del streams
    print(output,offset,'frames',output.stat().st_size,'bytes')
