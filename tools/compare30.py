"""Build a self-contained image comparator from benchmark30.py capture folders.

Only the Python standard library is needed. All embedded images are original
PNG output from Atria or AtriaVk, with no recompression or color processing.
"""
import argparse,base64,csv,hashlib,json,statistics,struct
from pathlib import Path

SCENE={'Orbit':'环廊旋结','Sundial':'日晷','Aurora':'镜面展厅','Harbor':'临港夜航','Aurelia':'中庭'}
FILTERS=['raw','spatial','temporal','guided','neural']
LABEL=['原始单采样','空间滤波','时间累积','时空双边','神经降噪']
PRESETS={'raster':'光栅','shadows':'神经日影','balanced':'均衡','quality':'质量','linear2x':'双线性 2×','neural2x':'双网络 2×'}
def rows(file):
    with file.open(encoding='utf-8-sig',newline='') as f:return list(csv.DictReader(f))
def fmt(v,digits=2):
    return f'{float(v):.{digits}f}' if v!='' else '—'
def num(v):return f'{int(v):,}'
def size(row,prefix=''):
    w,h=int(row[prefix+'width']),int(row[prefix+'height'])
    return f'{w} × {h}' if w else '—'
def avg(items,col):
    return statistics.mean(float(r[col]) for r in items if r[col]!='')
def make(root,output,studio):
    db={'images':[],'groups':[],'tracks':[],'frames':[]}
    gl=(root/'frames'/'Orbit'/'atria.log').read_text(encoding='utf-8-sig',errors='replace').splitlines()
    vk=dict(r.split('=',1) for r in (root/'vk'/'720'/'device.txt').read_text(encoding='utf-8-sig').splitlines() if '=' in r)
    db['glDevice']=gl[1] if len(gl)>1 else '请查看运行日志'
    db['vkDevice']=vk.get('device','请查看 device.txt')
    cache={}
    def group(tab,title,tag,intro,figure,fact,measure,note,folder,files,start,head,body,focus=(50,50)):
        items=[];shapes=set()
        for name,stem,j in files:
            data=(folder/(stem+'.png')).read_bytes()
            if data[:8]!=b'\x89PNG\r\n\x1a\n':raise ValueError(stem)
            shapes.add(struct.unpack('>II',data[16:24]))
            key=hashlib.sha256(data).hexdigest()
            if key not in cache:
                cache[key]=len(cache)
                db['images'].append('data:image/png;base64,'+base64.b64encode(data).decode('ascii'))
            items.append([name,cache[key],j])
        if len(shapes)!=1:raise ValueError('Mismatched image sizes in '+tab)
        w,h=next(iter(shapes))
        db['groups'].append(dict(tab=tab,title=title,tag=tag,intro=intro,value=figure,fact=fact,measure=measure,note=note,
                                 items=items,start=start,head=head,rows=body,focus=focus,ratio=f'{w} / {h}',resolution=f'{w} × {h}　·　PNG'))

    p=root/'mirrors'/'Orbit'
    data=rows(p/'mirrors.csv')
    names=['关闭反射','屏幕空间','屏幕与探针','光追 · 步幅 4','光追 · 步幅 2','光追 · 步幅 1']
    files=[(names[i],r['method'],i) for i,r in enumerate(data)]+[('命中分布','bvh-1-hits',5)]
    stat=data[-1]
    group('反射','画面之外，镜子里还能看到什么？','BVH   /   ORBIT',
          '先观察展台侧面和底座。把右图改成“命中分布”，橙色是交点投影落在屏幕外的像素，青色在屏内。深色区域没有有效命中。',
          num(stat['offscreen_hits']),'条镜面射线命中了屏幕之外的几何体，按逐像素档位统计。',
          '反射路径和射线预算','单独测试反射，关闭抗锯齿和光追日影。步幅同时作用于两个轴。GPU 列为完整一帧的时间戳中位数和 P95，步幅不同的命中总数不能直接横比。',
          p,files,[0,5,1],['反射路径','射线网格','命中总数','屏幕外命中','GPU P50 (ms)','GPU P95 (ms)'],
          [[names[i],size(r,'ray_'),num(r['hit_rays']) if i>=3 else '—',num(r['offscreen_hits']) if i>=3 else '—',fmt(r['gpu_ms']),fmt(r['p95_ms'])] for i,r in enumerate(data)],(49,64))

    p=root/'checks'/'Orbit'
    r=rows(p/'offscreen.csv')[0]
    group('离屏验证','移走雕塑，哪种反射会变？','CONTROL   /   MIRROR',
          '镜头只拍地板，雕塑始终在视野外，且不投影。先比较两条反射路径，再从下拉框选择空场景。主视图的三角形归属经过逐像素检查。',
          num(r['outside_pixels']),'个地板像素找到了雕塑。主视图里直接可见的雕塑像素为 0。',
          '加入雕塑前后的变化','RGB 变化是同一方法在加入雕塑前后的全图 8 位平均绝对差，值大说明画面确实变化。这里检查功能是否生效，不能据此排名画质。',
          p,[('屏幕空间','mirror-ssr',0),('三角形光追','mirror-ray',1),('反射命中图','mirror-hits',1),
             ('屏幕空间 · 空场','mirror-empty',0),('光追 · 空场','mirror-ray-empty',1)],[0,1,1],
          ['方法','直接可见像素','雕塑反射命中','屏外命中','RGB 变化'],
          [['屏幕空间','0','—','—',fmt(r['ssr_change'],5)],['三角形光追','0',num(r['reflected_pixels']),num(r['outside_pixels']),fmt(r['ray_change'],5)]],(52,71))

    p=root/'rt'/'Orbit'
    data=rows(p/'ray.csv')
    d={r['filter']:r for r in data}
    diff=float(d['neural']['psnr_db'])-float(d['guided']['psnr_db'])
    group('日光降噪','用一条射线重建半影','VISIBILITY   /   1 SPP',
          '左右为同一采样序列的末帧，白色受光，黑色被遮挡。选择 128 次参考采样检查软阴影边缘。这里显示可见度，后续才会计算材质光照。',
          f'{diff:+.2f} dB','神经降噪相对时空双边的可见度 PSNR 变化。两者共享时间累积结果。',
          '静止镜头的五种估计','太阳角半径 7°。画质只计射线网格的有效接收面，参考值大于 0 且小于 1 的点计入半影。计时包含 1280 × 720 最终着色，滤波单项是其中的一段。',
          p,[(LABEL[i],k,i) for i,k in enumerate(FILTERS)]+[('128 次参考采样','reference',-1)],[0,4,1],
          ['方法','首帧 (dB)','末帧 (dB)','可见度 MAE','半影 MAE','滤波 (ms)','整帧 GPU (ms)'],
          [[LABEL[i],fmt(d[k]['first_psnr_db']),fmt(d[k]['psnr_db']),fmt(d[k]['mae'],5),fmt(d[k]['penumbra_mae'],5),fmt(d[k]['filter_ms'],3),fmt(d[k]['gpu_ms'])] for i,k in enumerate(FILTERS)],(51,63))

    p=root/'motion'/'Harbor'
    data=rows(p/'motion-track.csv')
    methods=['legacy','adaptive','fxaa']
    names=['2.0 合成','3.0 自适应','FXAA']
    def frame(k):return next(r for r in data if r['method']==k and int(r['frame'])==7)
    def metric(k,c,track=None):
        return avg([r for r in data if r['method']==k and (not track or r['track']==track)],c)
    old=metric('legacy','temporal_residual')
    new=metric('adaptive','temporal_residual')
    group('运动抗锯齿','横移时的桥梁与窗格','TEMPORAL AA   /   HARBOR',
          '这是横移即将反向前的第 8 帧。留意细杆和桥梁斜线。可以换成 FXAA 或 16 次参考采样。局部放大采用最近邻，保留原始像素。',
          f'{100*(new/old-1):+.1f}%','自适应与旧合成相比，24 帧的平均帧间残差变化。',
          '相机横移、反向与停稳','取紧凑延迟图。每段 8 帧，先预热 16 帧。每帧 MAE 基于完整 1280 × 720 RGB，按 8 位码值计。停稳时，场景和相机都保持静止。',
          p,[(names[i],'turn-'+k,i) for i,k in enumerate(methods)]+[('16 次参考采样','turn-reference',-1)],[0,1,2],
          ['方法','第 8 帧 MAE','横移 MAE','反向 MAE','停稳 MAE','平均帧间残差'],
          [[names[i],fmt(frame(k)['mae'],3),*[fmt(metric(k,'mae',t),3) for t in ('pan','reverse','hold')],fmt(metric(k,'temporal_residual'),3)] for i,k in enumerate(methods)],(49,50))

    p=root/'sr'/'Harbor'
    data=rows(p/'sr.csv')
    names=['原生单采样','双线性','Catmull–Rom','神经超分']
    gain=float(data[-1]['psnr_db'])-float(data[1]['psnr_db'])
    group('神经超分','从半宽半高恢复细节','SUPER RESOLUTION   /   2×',
          '三种 2× 方法使用相同的 640 × 360 输入。网络预测四个高分辨率子像素的亮度，色度来自双线性插值。观察细灯带与楼体轮廓。',
          f'{gain:+.2f} dB','临港夜航中，神经超分相对双线性的整图 RGB PSNR 变化。',
          '超分画质与总开销','参考图由 16 次独立子像素投影平均。SSIM 为 8 × 8 不重叠亮度块的平均。关闭 TAA，采用相同时间和相机。简单场景下，模型推理可能比直接渲染更耗时。',
          p,[(names[i],r['method'],i) for i,r in enumerate(data)]+[('16 次参考采样','reference',-1)],[1,3,2],
          ['方法','着色尺寸','RGB PSNR (dB)','RGB MAE','块 SSIM','GPU P50 (ms)','GPU P95 (ms)'],
          [[names[i],'640 × 360' if i else '1280 × 720',fmt(r['psnr_db']),fmt(r['mae'],3),fmt(r['ssim_blocks'],4),fmt(r['gpu_ms']),fmt(r['p95_ms'])] for i,r in enumerate(data)],(41,49))

    p=root/'frames'/'Orbit'
    data=[r for r in rows(p/'frames.csv') if r['track']=='moving']
    names=[PRESETS[r['method']] for r in data]
    cost=float(data[-1]['gpu_ms'])-float(data[-2]['gpu_ms'])
    group('双网络','让两个网络在同一帧工作','NEURAL PIPELINE   /   ORBIT',
          '光照阶段先重建阴影，色调映射后再做超分。选择双线性与双网络比较同一着色分辨率，也可切到原生质量档查看损失的细节。',
          f'{cost:+.2f} ms','双网络相对双线性 2× 的整帧 GPU 中位数变化，射线网格和着色尺寸不变。',
          '相同输出尺寸的移动镜头','这里比较的是组合预设。均衡和双网络都有 640 × 360 的光追网格，但着色分辨率不同。质量档追踪的网格点为均衡档的四倍。慢帧参考 P95。',
          p,[(names[i],'moving-'+r['method'],i) for i,r in enumerate(data)],[4,5,2],
          ['预设','着色尺寸','射线网格','后处理 (ms)','GPU P50 (ms)','GPU P95 (ms)'],
          [[names[i],size(r,'input_'),size(r,'ray_'),fmt(r['post_ms']),fmt(r['gpu_ms']),fmt(r['p95_ms'])] for i,r in enumerate(data)],(52,53))

    p=root/'vk'/'720'
    data=rows(p/'subpasses.csv')
    files=[];body=[]
    for i,r in enumerate(data):
        m=r['mode'];color=r['layout']
        name=('8 位' if color=='rgba8' else '16F')+' · '+('分离' if m=='split' else '子通道')
        files.append((name,color+'-'+m,i))
        body.append([name,fmt(r['gpu_median_ms'],3),fmt(r['gpu_p95_ms'],3),num(r['logical_store_reload_bytes']),
                     r['lazy_g_buffers'],r['max_rgb_difference']])
    delta=max(int(r['max_rgb_difference']) for r in data)
    lazy=max(int(r['lazy_g_buffers']) for r in data)
    allocation=f'子通道路径最多使用了 {lazy} 张延迟分配的临时附件。' if lazy else '本次没有使用延迟分配的临时附件。'
    group('Vulkan','两种附件布局能否得到相同画面？','VULKAN   /   SUBPASSES',
          '同一组 77,232 个三角形、材质和光照。一条路径先保存再加载 G-buffer，另一条在同一渲染通道里读取临时输入附件。两张图接近重合是预期结果。',
          f'{delta} / 255','两种路径在相同附件格式下的最大颜色通道差异。'+allocation,
          '离屏绘制与中间附件','每种格式轮换先后顺序测量 96 对。逻辑字节数只计算两张中间图的显式写入和读取。实际 DRAM 流量、手机性能与功耗未测。此实验的静态光照和主渲染器独立。',
          p,files,[0,1,1],['G-buffer · 路径','GPU P50 (ms)','GPU P95 (ms)','显式保存与重载 (B)','延迟分配附件','最大 RGB 差'],body)
    for name in ('Orbit','Aurora'):
        data=rows(root/'track'/name/'ray-track.csv')
        series=[];mean=[]
        for k in FILTERS:
            part=[r for r in data if r['filter']==k]
            if [int(r['frame']) for r in part]!=list(range(48)):raise ValueError('Incomplete track')
            series.append([float(v['psnr_db']) for v in part])
            mean.append([avg(part,c) for c in ('psnr_db','mae','temporal_residual')])
        db['tracks'].append(dict(name=SCENE[name],series=series,mean=mean))
    for name in (['Orbit','Aurora'] if studio else ['Orbit','Aurora','Aurelia']):
        data=rows(root/'frames'/name/'frames.csv')
        frame={'name':SCENE[name]}
        for t in ('moving','static'):
            frame[t]=[[PRESETS[r['method']],size(r,'input_'),size(r,'ray_'),
                       *[float(r[k]) for k in ('gpu_ms','p95_ms','cpu_submit_ms','host_wait_inclusive_ms')]]
                       for r in data if r['track']==t]
        db['frames'].append(frame)
    source=Path(__file__).with_name('compare30-template.html').read_text(encoding='utf-8-sig')
    blob=json.dumps(db,ensure_ascii=False,separators=(',',':'),allow_nan=False).replace('<','\\u003c')
    output.parent.mkdir(exist_ok=True,parents=True)
    output.write_text(source.replace('@@DATA@@',blob),encoding='utf-8')
    print('Wrote',output,len(db['groups']),'comparisons,',len(cache),'distinct native frames')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('captures',type=Path)
    p.add_argument('output',type=Path)
    p.add_argument('--studio',action='store_true')
    args=p.parse_args()
    make(args.captures,args.output,args.studio or not (args.captures/'frames/Aurelia/frames.csv').exists())
