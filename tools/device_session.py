"""Create a portable on-device test session. No upload, external services or Python packages."""
import argparse
import csv
import datetime
from pathlib import Path
import subprocess
import sys
from zipfile import ZipFile, ZIP_DEFLATED

sys.dont_write_bytecode=True
ROOT=Path(__file__).resolve().parents[1]
TOOLS=ROOT/'tools'
TESTS=ROOT/'tests'
SIZES=((1280,720),(1920,1080))
MATRIX=[('ownership',['--owner-check']),('quick',['--deferred-check']),('msaa/checks',['--msaa-check'])]
MATRIX += [('layers',['--layer-bench','--width','1280','--height','720','--first-slice','1','--repeats','60'])]
for name,flag,count in [('deferred','--deferred-bench',20),('combined','--combined-bench',12),('msaa','--msaa-bench',21)]:
    for w,h in SIZES:
        MATRIX.append((name+'/'+str(h), [flag,'--width',str(w),'--height',str(h),'--repeats',str(count)]))


def run(*args):
    cmd=[str(v) for v in args]
    print('Running',Path(cmd[0]).name,' '.join(cmd[1:]),flush=True)
    flags=getattr(subprocess,'CREATE_NO_WINDOW',0) if Path(cmd[0]).name.lower()=='atria.exe' else 0
    subprocess.run(cmd,check=True,creationflags=flags)


def py(file,*args):
    run(sys.executable,'-B','-X','utf8',file,*args)


def read(path):
    with path.open(encoding='utf-8-sig',newline='') as src:
        return list(csv.DictReader(src))


def need(ok,message):
    if not ok:
        raise ValueError(message)


def inspect(folder,quick):
    sections=MATRIX[:3] if quick else MATRIX
    devices=set()
    for name,_ in sections:
        log=(folder/name/'atria.log').read_text(encoding='utf-8-sig').splitlines()
        need(log and log[0].startswith('Atria 2.0.0 | '),'Expected an Atria 2.0.0 run: '+name)
        need('GL errors: 0' in log and any(s.startswith('PASS ') for s in log),'Incomplete or failed: '+name)
        devices.add(log[1])
    need(len(devices)==1,'Do not merge different devices or drivers')
    hardware=devices.pop()
    need(' / ' in hardware,'Missing OpenGL renderer')
    fixture=read(folder/'ownership/ownership.csv')
    need(len(fixture)==14 and all(r['invalid']==r['bad_samples']=='0' for r in fixture),'Ownership fixture')
    py(TESTS/'check_deferred.py',folder/'quick','--quick')
    py(TESTS/'check_msaa.py',folder/'msaa/checks','--quick')
    if quick:
        print('PASS quick device checks on',hardware)
        return
    py(TESTS/'check_layers.py',folder/'layers','--repeats','60')
    py(TOOLS/'layer_report.py',folder/'layers')
    for w,h in SIZES:
        for name,count in [('deferred',40),('combined',24),('msaa',42)]:
            path=folder/name/str(h)
            rows=read(path/'path-timings.csv')
            need(all((int(r['width']),int(r['height']),int(r['frames']))==(w,h,count) for r in rows),
                 'Inconsistent size or sample count: '+str(path))
            if name=='combined':
                py(TESTS/'check_combined.py',path)
    # The comparison tool checks both deferred runs and their images before writing.
    output=folder/'compare.csv'
    py(TOOLS/'compare_devices.py',folder/'deferred','--out',output)
    ms_output=folder/'compare-4x.csv'
    py(TOOLS/'compare_devices.py',folder/'msaa','--msaa','--out',ms_output)
    ms=read(ms_output)
    need(len(ms)==140 and all(r['tested_device']==hardware for r in ms),'Incomplete MSAA comparison')
    comparisons=read(output)
    need(len(comparisons)==120 and all(r['tested_device']==hardware for r in comparisons),'Incomplete comparison')
    baseline=comparisons[0]['ref_device']
    note='检测到相同的渲染器与驱动标识。这次结果不能作为另一款 GPU 的证据。' if baseline==hardware else '渲染器或驱动标识不同。请核对实际使用的 GPU 型号，驱动更新也会改变这行标识。'
    text=['# Atria 2.0.0 设备复测','', '随包参考为 '+baseline+'。','', '本次设备为 '+hardware+'。'+note,'',
          '单采样与 FXAA，时间 1.25 秒，固定机位，关闭灯光标记。GPU 时间不含交换、截图与界面。表内为毫秒。相对变化按本次中位数除以随包中位数再减一，负数代表省时。','',
          '## 默认机位，1,024 灯','',
          '| 高度 | 路径 | 参考中位 | 本次中位 | 变化 | 本次 P95 |',
          '|---|---|---:|---:|---:|---:|']
    labels=dict(forward='逐灯前向',tile16='分块前向 16',clustered='分簇前向',quality='延迟 32 B',compact='延迟 16 B')
    for x in comparisons:
        if x['view']=='default' and x['lights']=='1024':
            text.append('| {}p | {} | {:.2f} | {:.2f} | {:+.2f}% | {:.2f} |'.format(
                x['resolution'],labels[x['mode']],float(x['ref_gpu_ms']),float(x['tested_gpu_ms']),
                float(x['change_pct_gpu_ms']),float(x['tested_gpu_p95_ms'])))
    text.extend(['','[全部 120 组](compare.csv) · [分层记录](layers/layers.csv) · [单采样和多采样边缘](ownership/ownership.csv)','',
        '## 在同一台设备上单独切换紧凑分簇','',
        '固定默认机位和 16 B 延迟布局。下表来自独立的交错采集，每项 24 帧。','',
        '| 高度 | 灯 | 常规分簇 | 紧凑分簇 | 变化 |','|---|---:|---:|---:|---:|'])
    for w,h in SIZES:
        rows=read(folder/'combined'/str(h)/'path-timings.csv')
        for n in (128,1024):
            times={r['mode']:float(r['gpu_ms']) for r in rows if r['view']=='default' and int(r['lights'])==n}
            a,b=times['packed_box'],times['packed_fine']
            text.append(f'| {h}p | {n:,} | {a:.2f} | {b:.2f} | {100*(b/a-1):+.2f}% |')
    text.extend(['','## 四采样与单采样分开计时','',
        '同样的默认机位与 1,024 灯。分簇前向和两种延迟布局均使用 4× MSAA，关闭 FXAA。每种配置分两轮记录 42 帧。','',
        '| 高度 | 配置 | 参考中位 | 本次中位 | 变化 | 本次 P95 |',
        '|---|---|---:|---:|---:|---:|'])
    for x in ms:
        if x['view']=='default' and x['lights']=='1024':
            text.append('| {}p | {} | {:.2f} | {:.2f} | {:+.2f}% | {:.2f} |'.format(
                x['resolution'],x['mode'],float(x['ref_gpu_ms']),float(x['tested_gpu_ms']),
                float(x['change_pct_gpu_ms']),float(x['tested_gpu_p95_ms'])))
    text.extend(['','[四采样全部 140 组](compare-4x.csv) · [逐采样检查](msaa/checks/msaa.csv)'])
    text.extend(['','本机原目录的 layers/report.html 可查看分层效果。压缩包仅包含本说明、原始表格和日志，可离线核对。不会自动上传。'])
    (folder/'summary.md').write_text('\n'.join(text)+'\n',encoding='utf-8')
    # Only measurements and logs from the specified sessions, no scene assets or captures.
    included=[folder/'summary.md',output,ms_output]
    for name,_ in sections:
        included.extend(sorted((folder/name).glob('*.csv')))
        included.append(folder/name/'atria.log')
    archive=folder/'measurements.zip'
    with ZipFile(archive, 'x', compression=ZIP_DEFLATED) as z:
        for path in included:
            z.write(path,path.relative_to(folder).as_posix())
    with ZipFile(archive) as z:
        need(z.testzip() is None and len(z.namelist())==len(included),'Invalid measurement archive')
    print('PASS',hardware,'| 2,880 layer, 4,800 path, 1,152 paired and 5,880 MSAA frames')
    print('Summary:',folder/'summary.md')
    print('Local archive:',archive)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out',type=Path,help='New directory. Defaults to captures/device-<date-time>')
    parser.add_argument('--quick',action='store_true',help='Only run the three rendering checks')
    parser.add_argument('--review',type=Path,help='Validate a complete folder before creating its first report')
    args=parser.parse_args()
    if args.review and args.out:
        parser.error('Use either --review or --out')
    if args.review:
        target=args.review.resolve()
        if not args.quick:
            for name in ('compare.csv','compare-4x.csv','summary.md','measurements.zip'):
                need(not (target/name).exists(), 'A report already exists: '+str(target/name))
    else:
        program=ROOT/'bin'/'Atria.exe'
        need(program.is_file(),'Run build.cmd first')
        need((ROOT/'assets/Sponza/Sponza.gltf').is_file(),'This suite requires the Sponza scene')
        stamp=datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
        target=(args.out or ROOT/'captures'/('device-'+stamp)).resolve()
        target.mkdir(parents=True,exist_ok=False)
        print('Device session:',target,flush=True)
        for name,flags in (MATRIX[:3] if args.quick else MATRIX):
            run(program,'--root',ROOT,'--out',target/name,*flags)
    inspect(target,args.quick)


if __name__=='__main__':
    try:
        main()
    except subprocess.CalledProcessError as error:
        if '--out' in error.cmd:
            folder=Path(error.cmd[error.cmd.index('--out')+1])
            if folder.is_dir():
                print('See:',folder/'atria.log',file=sys.stderr)
        raise SystemExit('Device session stopped. Exit code '+str(error.returncode))
    except (ValueError,OSError) as error:
        raise SystemExit('Device session stopped. '+str(error))
