"""Regenerate the deterministic city stress fixture using only Python's standard library."""
from pathlib import Path
import json, random
rng = random.Random(67108)
models = []
colors = [[.48,.76,1.25],[.26,.65,1.22],[1.4,.65,.35],[1.65,.87,.34],[.38,.61,1.16],[.24,.56,.78]]
for row in range(30):
    for col in range(36):
        x,z = (col-17.5)*2.06,(row-14.5)*2.12
        if abs(x)<2 or abs(z+1.05)<1 or abs(z-9.54)<1:
            continue
        height = rng.uniform(1.8,9.8)
        if abs(x)>11: height*=1.55
        if abs(x)<5.8 and z>4: height*=.46
        if abs(x)<9 and z>10: height*=.62
        if rng.random()<.06 and z<4: height+=5
        tint = [round(x*rng.uniform(.74,1.25),3) for x in rng.choice(colors)]
        models.append(dict(name=f'Tower {row:02d}-{col:02d}',path='builtin:building',
            position=[round(x,3),0,round(z,3)],rotation=[0,rng.choice((0,90,180,270)),0],
            scale=[round(rng.uniform(1.18,1.86),3),round(height,3),round(rng.uniform(1.12,1.86),3)],tint=tint))
models.append(dict(name='Avenue',path='builtin:avenue'))
s = dict(name='Harbor',label='临港夜航',eye=[1.0,4.6,20.66],look=[-.78,3.05,-4.6],fov=57,
   near=.08,far=108,sun=[-.74,.35,-.69],sunColor=[3.7,1.8,.89],ambient=.28,exposure=-.52,
   bloom=.105,fog=.058,lights=0,markers=False,speed=5.6,panorama=True,aoRadius=.42,
   sky=dict(type='studio',horizon=[1.26,.34,.21],zenith=[.008,.022,.084]),environment='studio_small_08_1k.hdr',
   shadowExtent=46,shadowCenter=[0,5,0],shadowDistance=76,shadowBudget=0,models=models,duration=8,
   tour=[dict(at=0,eye=[-1.1,3.2,23.1],look=[1.2,4.1,-3],fov=52),
         dict(at=4,eye=[.24,5.82,15.5],look=[-1,4.8,-8],fov=58),
         dict(at=8,eye=[1.25,9.85,7.46],look=[-2,4.1,-11],fov=57)])
text=json.dumps(s,ensure_ascii=False,separators=(',',':')).replace('},{"name":','},\n{"name":')
(Path(__file__).resolve().parents[1]/'scenes'/'harbor.json').write_text(text+'\n',encoding='utf-8')
print(len(models),'Harbor instances')
