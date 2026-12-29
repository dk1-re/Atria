"""Independently recalculate 1.6 histograms, payloads, per-stage and frame timings."""
import sys
sys.dont_write_bytecode = True
from pathlib import Path
import argparse
from itertools import product
from collections import defaultdict
from math import isfinite, ceil
import struct
from check_paths import VIEWS, LIGHTS, unique, check, read, timings
from check_tuning import stages

FORMATS = ('quality','compact')
MODES = ('forward','tile16','clustered') + FORMATS
SIZES = ((1280,720),(1920,1080))


def key(r):
    return r['view'], int(r['lights']), r['mode'], r['pruning']


def verify_png(path, size):
    with path.open('rb') as f:
        header = f.read(24)
    check(header[:8] == b'\x89PNG\r\n\x1a\n' and struct.unpack('>II',header[16:]) == size, 'invalid PNG', path)


def verify(d,quick=False,archived=None):
    required = set(product(VIEWS,LIGHTS,FORMATS,['box']))
    required.update(('glass',30,m,'box') for m in FORMATS)
    if quick:
        for v,n in [('stress',2048),('unlit',0),('sky',128),('alloy',4),('embers',30)]:
            required.update((v,n,m,'box') for m in FORMATS)
        for p in ('frustum','visible','compact'):
            for m in FORMATS:
                required.update([('variant',512,m,p),('lens',30,m,p)])
        required.update(('limited',192,m,'compact') for m in FORMATS)
    results = unique(read(d,'deferred.csv'),key,required)
    hist = defaultdict(dict)
    for r in read(d,'errors.csv'):
        k,i,n = key(r), int(r['peak_srgb']), int(r['pixels'])
        check(k in required and i not in hist[k] and 0<=i<=255 and n>0,'invalid error count', k)
        hist[k][i] = n
    sizes = {(int(r['width']),int(r['height'])) for r in results.values()}
    check(len(sizes)==1, 'varying dimensions')
    size = w,h = sizes.pop()
    check(archived is None or archived==size, 'wrong resolution', size)
    pixels = w*h
    for k,r in results.items():
        view,lights,mode,pruning = k
        check(int(r['samples'])==1,'unexpected sampling',k)
        bpp = 32 if mode=='quality' else 16
        check(int(r['material_bytes_per_pixel'])==bpp and int(r['color_bytes'])==pixels*bpp and
              int(r['depth_bytes'])==pixels*4,'attachment payload',k)
        check(0<=int(r['covered'])<=pixels and (int(r['covered'])==0)==(view=='sky'),'coverage',k)
        ref=results[view,lights,'quality',pruning]
        check(r['covered']==ref['covered'] and r['glass_draws']==ref['glass_draws'],'ownership',k)
        if view in ('glass','lens'):
            check(int(r['glass_draws'])>=2,'missing lenses',k)
        if view=='stress':
            check(int(r['overflow'])>0,'no overflow case',k)
        error=hist[k]
        check(sum(error.values())==pixels,'histogram size',k)
        check(pixels-error.get(0,0)==int(r['changed_pixels']),'changed count',k)
        check(sum(count for i,count in error.items() if i>4)==int(r['pixels_over4']),'tail',k)
        check(max(error)==int(r['max_srgb_delta']),'peak',k)
        for q in (95,99):
            rank,accum=ceil(q*pixels/100),0
            for value in sorted(error):
                accum+=error[value]
                if accum>=rank:
                    check(value==int(r[f'p{q}_srgb']),'percentile',k)
                    break
        mean=float(r['mean_srgb_delta'])
        error_bound=sum(i*n for i,n in error.items())/pixels
        check(error_bound/3-1e-8<=mean<=error_bound+1e-8,'RGB error inconsistent with histogram',k)
        peak=float(r['max_hdr_delta'])
        check(isfinite(peak) and 0<=float(r['hdr_rmse'])<=peak+1e-8,'HDR error',k)
        check(mean <= (.08 if mode=='quality' else .45) and
              int(r['p99_srgb']) <= (2 if mode=='quality' else 4),'cross-path precision',k)
        if view=='sky':
            check(mean==0 and peak==0,'sky changed',k)
        light=int(r['light_srgb_peak'])
        check(0<=light<=1 and 0<=int(r['light_changed'])<=pixels and
              bool(light)==bool(int(r['light_changed'])) and
              0<=float(r['light_srgb_mean'])<=.0001 and 0<=float(r['light_hdr_peak'])<=.005,
              'lighting list differs from all-light resolve',k)
    print(f'PASS {w}x{h}: {len(results)} material pairs, depth coverage, payloads, histograms and all-light comparisons')
    if quick:
        surfaces=unique(read(d,'attributes.csv'),lambda r:r['scene'],{'Alloy','Afterglow','Duet'})
        for name,row in surfaces.items():
            check(0 < int(row['covered']) <= pixels, 'opaque pixels', name)
            if name=='Alloy':
                check(int(row['amplified'])>0 and int(row['floor'])>0, 'missing gain/floor',name)
            for field,limit in zip(('base','normal_deg','geo_deg','metal','rough','ao','fade','emission_rel'),
                                   (.05,.17,1.25,.0026,.0026,.0026,.0026,.035)):
                check(0 <= float(row['max_'+field]) <= limit, 'channel '+field,name)
        print('PASS CPU decode over all visible pixels of three G-buffers')
        return
    summary = timings(d, MODES, 20 if archived else None)
    stages(d, summary, size)
    for k,r in summary.items():
        if k[2] in FORMATS:
            check(float(r['geometry_ms'])>0 and float(r['opaque_ms'])>0,'missing geometry or light pass',k)
    if archived and (d.parent/'csv-only.txt').is_file():
        print('Studio source edition: CSV data only. Check a new benchmark directory to include the images.')
        return
    for view in VIEWS+('glass',):
        verify_png(d/(view+'-clustered.png'),size)
        for mode in FORMATS:
            prefix=view+'-'+mode
            for tag in ('','-error'):
                verify_png(d/(prefix+tag+'.png'),size)
            if view in ('default','glass'):
                for index in range(10,15):
                    verify_png(d/f'{prefix}-{index}.png',size)
    print('PASS 45 full-size PNG headers and dimensions')


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',nargs='?',type=Path)
    parser.add_argument('--quick',action='store_true')
    args=parser.parse_args()
    if args.directory:
        verify(args.directory,args.quick)
    else:
        base=Path(__file__).resolve().parents[1]/'docs'/'deferred'
        verify(base/'checks',True,(389,223))
        if not args.quick:
            for size in SIZES:
                verify(base/str(size[1]),False,size)
