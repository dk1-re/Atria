"""Atria 1.6.1. Recreate the 20 s demonstration sources and moving-camera experiment.

  python tools/msaa_motion.py --render --out captures/motion
  python tools/msaa_motion.py --analyze --out captures/motion
  python tools/msaa_motion.py

Rendering uses the full package, writes 12.44 GB of raw RGBA, and needs no Python
packages. Analysis of the raw frames needs NumPy. The archived CSV check does not.
"""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import re
import shutil
import subprocess

ROOT=Path(__file__).resolve().parents[1]
WIDTH,HEIGHT,FPS=1920,1080,30
BPF=WIDTH*HEIGHT*4
PLAN=[
    ('night','night',8,128,0,'adaptive'),
    ('cover','night',8,128,15,'adaptive'),
    ('full','night',8,128,0,'full'),
    ('shared','night',8,128,0,'shared'),
    ('glass','duet',6,128,0,'adaptive'),
    ('normals','duet',6,128,11,'adaptive'),
    ('embers','embers',6,30,0,'adaptive')]


def need(test,*parts):
    if not test:
        raise ValueError(' '.join(map(str,parts)))


def read(path):
    with path.open(encoding='utf-8-sig',newline='') as src:
        return list(csv.DictReader(src))


def configure(scene,length,lights):
    data=json.loads((ROOT/'scenes'/(scene+'.json')).read_text(encoding='utf-8-sig'))
    data['lights']=lights
    if scene=='night':
        data['tour']=[
            dict(at=0,eye=[7.44,1.09,-.32],look=[-1.7,2.77,.28],fov=64),
            dict(at=4,eye=[6.16,1.43,-.68],look=[2.21,1.62,-1.18],fov=58),
            dict(at=8,eye=[4.76,1.56,-1.32],look=[3.47,1.35,-1.98],fov=52)]
    else:
        for key in data['tour']:
            key['at']=length*key['at']/data['duration']
    data['duration']=length
    return data


def render(dest,exe):
    need((ROOT/'assets/Sponza/Sponza.gltf').is_file(),'This recording needs Sponza')
    dest.mkdir(parents=True,exist_ok=True)
    names=[dest/name for name,*_ in PLAN]
    need(not any(p.exists() for p in names),'Choose a fresh directory')
    need(shutil.disk_usage(dest).free>sum(t[2] for t in PLAN)*BPF*FPS+1024**3,'Insufficient disk space')
    for name,scene,length,lights,mode,rate in PLAN:
        session=dest/name
        session.mkdir()
        cfg=session/'scene.json'
        cfg.write_text(json.dumps(configure(scene,length,lights),ensure_ascii=False,indent=2),encoding='utf-8')
        print('Rendering',name,length*FPS,'frames',flush=True)
        subprocess.run([str(exe),'--root',str(ROOT),'--out',str(session),'--config',str(cfg),
                        '--width',str(WIDTH),'--height',str(HEIGHT),'--tour-frames','--fps',str(FPS),
                        '--samples','4','--path','deferred','--gbuffer','compact','--msaa-lighting',rate,
                        '--mode',str(mode),'--no-markers'],check=True,creationflags=subprocess.CREATE_NO_WINDOW)
        validate_shot(session,scene,length,lights,mode)
    print('PASS 1500 raw frames in seven synchronized streams',flush=True)


def validate_shot(session,scene,length,lights,mode):
    need((session/'tour.rgba').stat().st_size==length*FPS*BPF,'Wrong byte count',session)
    need('GL errors: 0' in (session/'atria.log').read_text(encoding='utf-8-sig'),'OpenGL error',session)
    need(json.loads((session/'scene.json').read_text(encoding='utf-8'))==configure(scene,length,lights),'Config mismatch')
    rows=read(session/'tour.csv')
    need(len(rows)==length*FPS,'Missing frames',session)
    for i,row in enumerate(rows):
        need(int(row['frame'])==i and abs(float(row['seconds'])-i/FPS)<.0001,'Shot time',session,i)
        need(row['path']=='deferred' and int(row['lights'])==lights and int(row['view'])==mode
             and row['samples']=='4','Shot configuration',session,i)
    return rows


def analyze(dest):
    import numpy as np
    raw={};tracks={}
    with (dest/'streams.csv').open('w',encoding='utf-8',newline='') as handle:
        writer=csv.writer(handle)
        writer.writerow(['stream','source','seconds','lights','mode','rate','frames','bytes','sha256'])
        for name,scene,length,lights,mode,rate in PLAN:
            folder=dest/name
            tracks[name]=validate_shot(folder,scene,length,lights,mode)
            src=folder/'tour.rgba'
            if scene=='night':
                raw[name]=np.memmap(src,mode='r',dtype=np.uint8,shape=(length*FPS,HEIGHT,WIDTH,4))
            digest=hashlib.sha256()
            with src.open('rb') as frames:
                for block in iter(lambda:frames.read(4*1024*1024),b''):
                    digest.update(block)
            writer.writerow([name,scene,length,lights,mode,rate,FPS*length,src.stat().st_size,digest.hexdigest()])
    need(tracks['night']==tracks['full']==tracks['shared'],'Lighting paths used different frame metadata')
    previous={}
    with (dest/'motion.csv').open('w',encoding='utf-8',newline='') as handle:
        writer=csv.writer(handle)
        writer.writerow(['frame','seconds','rate','guarded','changed_pixels','mean_rgb','p99','peak','over4','frame_delta_mae'])
        for i in range(8*FPS):
            mask=raw['cover'][i]
            protected=int(((mask[:,:,0]<100)&(mask[:,:,1]>180)).sum())
            ref=raw['full'][i,:,:,:3].astype(np.int16)
            for stream,rate in (('shared','shared'),('night','adaptive')):
                # Signed color error in sRGB code values. The last field is the
                # frame-to-frame change of this error at fixed screen coordinates.
                err=raw[stream][i,:,:,:3]-ref
                diff=np.abs(err)
                hist=np.bincount(diff.max(axis=2).ravel(),minlength=256)
                p99=int(np.searchsorted(hist.cumsum(),math.ceil(.99*WIDTH*HEIGHT)))
                temporal='' if not i else float(np.abs(err-previous[stream]).mean())
                writer.writerow([i,i/FPS,rate,protected,WIDTH*HEIGHT-int(hist[0]),float(diff.mean()),p99,
                                 int(diff.max()),int(hist[5:].sum()),temporal])
                previous[stream]=err
            if i%30==29:print('Compared',i+1,'frames',flush=True)
    verify(dest)


def verify(dest):
    track=read(dest/'streams.csv')
    need(len(track)==len(PLAN),'Missing streams')
    for row,shot in zip(track,PLAN):
        need([row[k] for k in ('stream','source','seconds','lights','mode','rate')]==list(map(str,shot)),'Frame plan')
        need(int(row['frames'])==shot[2]*FPS and int(row['bytes'])==shot[2]*FPS*BPF,'Frame sizes')
        need(re.fullmatch('[0-9a-f]{64}',row['sha256']),'Frame digest')
    rows=read(dest/'motion.csv')
    need(len(rows)==16*FPS,'Incorrect motion row count')
    for j,r in enumerate(rows):
        need(int(r['frame'])==j//2 and abs(float(r['seconds'])-(j//2)/FPS)<1e-6,'Frame mismatch',j)
        need(r['rate']==('shared','adaptive')[j%2],'Mode mismatch',j)
        need(0<=int(r['guarded'])<=WIDTH*HEIGHT and r['guarded']==rows[j^1]['guarded'],'Classification',j)
        need(0<=int(r['over4'])<=int(r['changed_pixels'])<=WIDTH*HEIGHT,'Error count',j)
        need(0<=int(r['p99'])<=int(r['peak'])<=255 and 0<=float(r['mean_rgb'])<=int(r['peak']),'Color errors',j)
        need(r['frame_delta_mae']=='' if j<2 else 0<=float(r['frame_delta_mae'])<=510,'Temporal residual',j)
    for rate in ('shared','adaptive'):
        group=[r for r in rows if r['rate']==rate]
        over=sum(int(r['over4']) for r in group)
        temporal=sum(float(r['frame_delta_mae']) for r in group[1:])/(len(group)-1)
        mean=sum(float(r['mean_rgb']) for r in group)/len(group)
        print(rate,len(group),'frames | pixels over 4',over,'| mean',round(mean,6),'| frame residual',round(temporal,6))
    print('PASS 7 streams, 240 synchronized frames per lighting policy')


def main():
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--exe',type=Path,default=ROOT/'bin/Atria.exe')
    cli.add_argument('--out',type=Path)
    cli.add_argument('--render',action='store_true')
    cli.add_argument('--analyze',action='store_true')
    args=cli.parse_args()
    if not (args.render or args.analyze):
        return verify((args.out or ROOT/'docs/msaa').resolve())
    dest=(args.out or ROOT/'captures/motion').resolve()
    if args.render:
        render(dest,args.exe.resolve())
    if args.analyze:
        analyze(dest)


if __name__=='__main__':
    main()
