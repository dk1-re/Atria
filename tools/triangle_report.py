"""Project the recorded 4x discrepancy back onto its source triangle.
Uses the unmodified, single-node Sponza asset in the full Atria distribution.
"""
import csv
import json
import math
from pathlib import Path
import struct

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT/'docs'/'submission'


def rows(path):
    with (BASE/path).open(encoding='utf-8-sig', newline='') as f:
        return list(csv.DictReader(f))


def sub(a,b):
    return tuple(x-y for x,y in zip(a,b))


def cross(a,b):
    return (a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0])


def unit(v):
    length=math.hypot(*v)
    return tuple(x/length for x in v)


def dot(a,b):
    return sum(x*y for x,y in zip(a,b))


def det(a,b,c):
    return (a[0]-c[0])*(b[1]-c[1])-(a[1]-c[1])*(b[0]-c[0])


def triangle(owner):
    asset=ROOT/'assets'/'Sponza'
    doc=json.loads((asset/'Sponza.gltf').read_bytes())
    raw=(asset/'Sponza.bin').read_bytes()
    [node]=doc['nodes']
    if set(node)-{'scale','mesh','name'}:
        raise ValueError('Use the original Sponza glTF for this measurement')
    def record(index,element):
        acc=doc['accessors'][index]
        view=doc['bufferViews'][acc['bufferView']]
        fmt={5123:'<H',5125:'<I',5126:'<3f'}[acc['componentType']]
        off=acc.get('byteOffset',0)+view.get('byteOffset',0)
        return struct.unpack_from(fmt,raw,off+element*view.get('byteStride',struct.calcsize(fmt)))
    index=3*(owner-1)
    for part in doc['meshes'][node['mesh']]['primitives']:
        count=doc['accessors'][part['indices']]['count']
        if index>=count:
            index-=count
            continue
        verts=[]
        for k in range(3):
            [i]=record(part['indices'],index+k)
            xyz=record(part['attributes']['POSITION'],i)
            verts.append(tuple(p*s for p,s in zip(xyz,node['scale'])))
        return verts
    raise ValueError('Triangle not found')


def project(points,x,y,w,h):
    scene=json.loads((ROOT/'scenes'/'day.json').read_bytes())
    eye=scene['eye']
    f=unit(sub(scene['look'],eye))
    r=unit(cross(f,scene.get('up',[0,1,0])))
    up=cross(r,f)
    focal=.5*h/math.tan(math.radians(.5*scene['fov']))
    for p in points:
        q=sub(p,eye)
        a=focal/dot(f,q)
        yield (.5*w+a*dot(r,q)-x,.5*h+a*dot(up,q)-y)


def generate():
    first=rows('interpolation/pixel_center-diff.csv')[0]
    owner,x,y,lane=(int(first[field]) for field in ('owner','x','y','lane'))
    day=next(v for v in rows('tests/edge-runs.csv') if v['case']=='day')
    w,h=int(day['width']),int(day['height'])
    tri=list(project(triangle(owner),x,y,w,h))
    area=abs(det(*tri))*.5
    samples=[(float(v['x']),float(v['y'])) for v in rows('tests/sample-positions.csv') if v['case']=='day']
    def inside(point):
        return all(det(tri[i],tri[(i+1)%3],point)*det(*tri)>=0 for i in range(3))
    if len(samples)!=4 or [i for i,p in enumerate(samples) if inside(p)]!=[lane] or inside((.5,.5)):
        raise ValueError('Sample layout differs from the captured UHD 770 case')
    if (x,y,owner,lane)!=(212,108,131079,0) or not .058<area<.059:
        raise ValueError('This illustration is specific to the archived reproduction')
    with (BASE/'pixel.csv').open('w',encoding='utf-8',newline='') as f:
        out=csv.writer(f)
        out.writerow(['type','index','offset_x','offset_y','covered'])
        for i,(a,b) in enumerate(tri):
            out.writerow(['vertex',i,a,b,''])
        for i,(a,b) in enumerate(samples):
            out.writerow(['sample',i,a,b,int(inside((a,b)))])
        out.writerow(['center',0,.5,.5,int(inside((.5,.5)))])
    def xy(a,b):
        return (72+a*276,316-b*276)
    pts=' '.join('%.3f,%.3f'%xy(*p) for p in tri)
    marks=[]
    for i,p in enumerate(samples):
        a,b=xy(*p)
        color='#73ddc6' if i==lane else '#1c3040'
        plus=f'<circle r="16" stroke="#73ddc6" fill="none"/>' if i==lane else ''
        marks.append(f'<g transform="translate({a:g} {b:g})">{plus}<circle r="11" fill="{color}" stroke="#aec7d6"/><text y="4.4" text-anchor="middle" font-size="13" font-weight="700" fill="{"#092b28" if i==lane else "#e9f2fa"}">{i}</text></g>')
    svg=f'''<svg xmlns="http://www.w3.org/2000/svg" width="420" height="456" viewBox="0 0 420 456" role="img" aria-labelledby="title desc">
<title id="title">四倍多采样下的像素 {x}, {y}</title>
<desc id="desc">青色三角形覆盖零号采样点，像素中心位于三角形外。小圆点位置来自本机 OpenGL 查询。</desc>
<rect width="420" height="456" rx="16" fill="#0b141d"/>
<g font-family="Segoe UI, Microsoft YaHei UI, sans-serif" fill="#b7c9d5" font-size="14">
<path d="M72 0v456M348 0v456M0 40h420M0 316h420" fill="none" stroke="#314959" stroke-dasharray="4 5"/>
<rect x="72" y="40" width="276" height="276" stroke="#708a9a" fill="#152331"/>
<path d="M72 178h276M210 40v276" stroke="#334859" stroke-dasharray="2 6"/>
<text x="72" y="26">1 px</text><text x="348" y="26" text-anchor="end">({x}, {y})</text>
<polygon points="{pts}" fill="#45c9b7" fill-opacity=".28" stroke="#73ddc6" stroke-width="2.4"/>
<path d="M203 171l14 14m0 -14l-14 14" stroke="#f5be68" stroke-width="3"/>
<text x="228" y="182" fill="#f5be68">像素中心</text>
{''.join(marks)}
<path d="M198 366h36" stroke="#73ddc6"/>
<text x="242" y="371" fill="#73ddc6">图元 {owner}</text>
<text x="242" y="394">面积 {area:.4f} px²</text>
<text x="72" y="434" font-size="12">UHD 770   /   4× MSAA</text>
</g></svg>'''
    (BASE/'pixel.svg').write_text(svg+'\n',encoding='utf-8')
    print('PASS projected triangle',owner,'area',area,'only covered sample',lane)


if __name__=='__main__':
    generate()
