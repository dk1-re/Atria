"""Build a completely offline report from local PNGs and native CSV logs."""
import argparse
import base64
import csv
import json
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
DOCS = TOOLS.parent/'docs'


def rows(filename):
    with (DOCS/filename).open(encoding='utf-8-sig',newline='') as f:
        return list(csv.DictReader(f))


def pick(data, **keys):
    [r] = [r for r in data if all(r[k] == str(v) for k,v in keys.items())]
    return r


def ms(row):
    return f"{float(row['gpu_ms']):.2f} ms"


def memory_rows():
    records=rows('submission/residency/summary.csv')
    markup=[]
    for height,level,name in ((540,'lite','轻量'),(720,'balanced','默认'),(720,'high','高画质'),
                              (1080,'balanced','默认'),(1080,'high','高画质')):
        values=[]
        for scene in ('Aurora','Aurelia'):
            row=pick(records,scene=scene,height=height,preset=level)
            if row['valid']!='3':
                raise ValueError('Missing DXGI measurements')
            values.append(f"<td>{int(row['median_bytes'])/2**20:.1f}</td>")
        markup.append(f'<tr><th scope="row">{height}p · {name}</th>' + ''.join(values) + '</tr>')
    return ''.join(markup)


def generate(destination, standalone):
    media = {
        'galleryA':'reflections/720/compact-off.png',
        'galleryB':'reflections/720/compact-hybrid.png',
        'shadowA':'sun/720/fixed.png',
        'shadowB':'sun/720/pcss-contact.png',
        'taaA':'temporal/720/static-none.png',
        'taaB':'temporal/720/static-taa.png',
        'gpuA':'submission/720/Harbor-street-cpu.png',
        'gpuB':'submission/720/Harbor-street-hiz.png',
        'map':'submission/720/map-hiz.png'
    }
    for name, path in media.items():
        if not (DOCS/path).is_file():
            raise FileNotFoundError(DOCS/path)
        if standalone:
            media[name]='data:image/png;base64,'+base64.b64encode((DOCS/path).read_bytes()).decode('ascii')
    pooled=rows('submission/series.csv')
    timing={h:[r for r in pooled if r['height']==str(h)] for h in (720,1080)}
    aa=rows('temporal/720/aa.csv')
    sr=rows('reflections/720/reflections.csv')
    sun=rows('sun/720/sun.csv')
    noAA=pick(aa,track='static',aa='none')
    taa=pick(aa,track='static',aa='taa')
    hybrid=pick(sr,layout='compact',mode='hybrid')
    base=pick(sr,layout='compact',mode='off')
    fixed=pick(sun,track=0,filter='fixed')
    soft=pick(sun,track=0,filter='pcss',contact=1)
    radii=rows('sun/tests/penumbra-test.csv')
    gpu=pick(timing[720],preset='street',track=0,mode='hiz')
    cpu=pick(timing[720],preset='street',track=0,mode='cpu')
    checks=rows('submission/tests/gpu-check.csv')
    motion=pick(rows('temporal/tests/motion.csv'),case='rigid')
    ray=rows('reflections/tests/traversal.csv')[0]
    changed=sum(int(r['changed_pixels']) for r in checks)
    samples=sum(int(r['checked_samples']) for r in checks)
    chapters=[
        dict(title='反射',version='1.8',topic='镜面展厅',kind='REFLECTIONS',caption='看头盔下方的倒影',x=41,y=76,
             a='galleryA',b='galleryB',left='关闭反射',right='混合反射',
             explain='在屏幕上找到交点时，地板会映出展台边缘。光线越出画面时，局部探针补足展厅里的灯带和墙面。',
             facts=[['关闭 · GPU',ms(base)],['混合 · GPU',ms(hybrid)],['命中像素',f"{int(hybrid['hits']):,}"]],
             context='720p · 6 盏点光源 · TAA',
             detail='按 F8 切换反射方案，F3 查看命中和探针分布。屏幕追踪只看到当前视角的首层深度。移动模型或改灯后，可在进阶面板重拍静态探针。'),
        dict(title='抗锯齿',version='1.7',topic='日光中庭',kind='TEMPORAL AA',caption='放大右侧金线与栏杆',x=77,y=56,
             a='taaA',b='taaB',left='关闭抗锯齿',right='TAA',
             explain='相机每帧轻微偏移。利用上一帧的投影和深度，把可信的历史颜色带回当前像素，减少静止时的细线断裂。',
             facts=[['关闭 · RGB 误差',f"{float(noAA['mae']):.3f}"],['TAA · RGB 误差',f"{float(taa['mae']):.3f}"],['TAA · GPU',ms(taa)]],
             context='720p · 128 盏点光源 · 静止',
             detail='误差是相对 16 次子像素参考图的平均绝对差，单位为 8 位 RGB 码值。静止时 TAA 误差较低，横移时仍有拖影风险。按 F7 切换方法，F3 检查运动矢量与历史权重。'),
        dict(title='软阴影',version='1.9',topic='中庭日照',kind='SUN SHADOWS',caption='沿地面的光斑看过去',x=48,y=85,
             a='shadowA',b='shadowB',left='固定阴影',right='PCSS 与接触阴影',
             explain='四级阴影把更多纹素留给近处。PCSS 根据投影物与接收面的间距改变滤波半径，接触阴影补充细小遮挡。',
             facts=[['固定 · GPU',ms(fixed)],['组合 · GPU',ms(soft)],['级联贴图','4 × 1024²']],
             context='720p · 128 盏点光源 · 静止',
             detail='静止时可复用级联贴图。镜头横移时要刷新部分级联，耗时通常更高。按 F9 切换日光阴影，F3 查看级联边界、半影半径与接触阴影。'),
        dict(title='GPU 剔除',version='2.0',topic='临港夜航',kind='GPU SUBMISSION',caption='画面相同，提交更少',x=52,y=50,
             a='gpuA',b='gpuB',left='CPU 逐批',right='GPU 遮挡',map='map',
             explain=f"不透明着色从 {cpu['color_calls']} 次绘制调用降到 {gpu['color_calls']} 次。两张图有 {gpu['changed_pixels']} 个 RGB 像素不同。",
             context=f"720p · {gpu['candidates']} 批次 · {gpu['retained']} 个保留",
             detail=f"同一帧中，视锥剔除 {gpu['frustum']} 个批次，遮挡测试再排除 {gpu['occluded']} 个。两张图都保留了可见建筑。减少 API 调用主要节省 CPU 提交，额外的层级深度构建也会消耗 GPU 时间。按 F4 看俯视图，F10 切换提交方式。")
    ]
    proofs=[
        ['1.7 · 刚体运动',f"{float(motion['max_px']):.4f} px",'CPU 从深度和局部坐标重算上一帧位置。这里给出刚体测试的最大重投影误差。'],
        ['1.8 · 屏幕追踪',f"{int(ray['hits']):,} / {int(ray['reference']):,}",'放宽遍历预算后，层级与逐像素追踪的命中数量相同。默认 72 步仍会漏掉部分交点。'],
        ['1.9 · 接收面半影',f"{1000*float(radii[0]['mean_radius_m']):.2f} → {1000*float(radii[1]['mean_radius_m']):.2f}",'单位为毫米。光源角半径固定为 1.25°，测试圆盘距地面从 0.17 米提高到 1.45 米。'],
        ['2.0 · 可见性',f'{samples:,}',f'逐一核对采样点的深度和图元编号。{len(checks)} 组对照中，最终画面共有 {changed} 个 RGB 像素不同。']
    ]
    methods=rows('submission/interpolation.csv')
    diagnostics=[]
    for method,label,description in [
        ('pixel_center','像素中心','小三角形边缘覆盖了采样点 0，中心在外侧。即使深度和图元编号相同，材质输入仍偶尔变化。'),
        ('centroid','质心插值','在覆盖区域内求值，保留原先的纹理梯度。最终 RGB 已经相同，但逐样本 HDR 仍出现差异。'),
        ('sample','指定采样点','改用第一个被覆盖的硬件采样点。这个实验仍观察到一次 HDR 变化。'),
        ('mesh','按顶点重建','读取胜出三角形的原始顶点，用覆盖样本的平均位置计算透视校正的属性与纹理梯度。完整覆盖的像素继续使用硬件插值。')]:
        group=[r for r in methods if r['method']==method]
        assert len(group)==3
        diagnostics.append({'label':label,'text':description,'frames':sum(int(r['frames']) for r in group),
                            'colors':sum(int(r['different_sample_colors']) for r in group),
                            'rgb':sum(int(r['different_rgb_pixels']) for r in group)})
    payload={'timing':timing,'chapters':chapters,'proofs':proofs,'media':media,'edges':diagnostics}
    source=(TOOLS/'modern-template.html').read_text(encoding='utf-8-sig')
    diagram=(DOCS/'submission'/'pixel.svg').read_text(encoding='utf-8')
    source=source.replace('__PIXEL_SVG__',diagram).replace('__MEMORY_ROWS__',memory_rows())
    for key,path in [('CSS','modern.css'),('JS','modern.js')]:
        source=source.replace('__'+key+'__',(TOOLS/path).read_text(encoding='utf-8-sig'))
    serialized=json.dumps(payload,ensure_ascii=False,separators=(',',':')).replace('<',r'\u003c')
    source=source.replace('__JSON__',serialized)
    destination.write_text(source,encoding='utf-8')
    print(destination.name, destination.stat().st_size, 'bytes; 9 original images, 24 timing rows')


if __name__=='__main__':
    args=argparse.ArgumentParser(description=__doc__)
    args.add_argument('--standalone',type=Path,help='Additional HTML file with embedded images')
    options=args.parse_args()
    generate(DOCS/'modern.html',False)
    if options.standalone:
        generate(options.standalone,True)
