"""Copy a matching glTF Sponza folder from a local source after checking every hash."""
from pathlib import Path
import argparse
import csv
import hashlib
import shutil


def digest(path):
    h=hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda:f.read(1024*1024),b''):
            h.update(block)
    return h.hexdigest().upper()


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory',type=Path,help='Folder containing Sponza.gltf and its bin/textures')
    parser.add_argument('--check',action='store_true',help='Only check input files and potential conflicts')
    args=parser.parse_args()
    source=args.directory.resolve(strict=True)
    tools=Path(__file__).resolve().parent
    dest=tools.parent/'assets'/'Sponza'
    with (tools/'assets.csv').open(encoding='utf-8-sig',newline='') as stream:
        expected={Path(r['path']).relative_to('assets/Sponza'):r['sha256'] for r in csv.DictReader(stream)
                  if r['path'].startswith('assets/Sponza/')}
    if Path('Sponza.gltf') not in expected:
        raise ValueError('Missing asset manifest')
    errors=[]
    for name,sha in expected.items():
        path=source/name
        target=dest/name
        if '..' in name.parts or name.is_absolute() or not target.resolve().is_relative_to(tools.parent/'assets'):
            raise ValueError('Invalid asset path')
        if not path.is_file() or digest(path)!=sha:
            errors.append(f'Missing or different input: {name}')
        if target.exists() and (not target.is_file() or digest(target)!=sha):
            errors.append(f'Existing file differs, refusing to overwrite: {target}')
    if errors:
        raise SystemExit('\n'.join(errors[:10])+f'\n{len(errors)} mismatches. No files copied.')
    if args.check:
        print('PASS local source',len(expected),'files, no writes')
        return
    # Write the entry point last. A partial import still starts the studio gallery.
    for name in sorted(expected,key=lambda item:item.name=='Sponza.gltf'):
        path=dest/name
        if not path.exists():
            path.parent.mkdir(parents=True,exist_ok=True)
            with (source/name).open('rb') as src,path.open('xb') as out:
                shutil.copyfileobj(src,out)
        if digest(path)!=expected[name]:
            raise ValueError('Copy validation failed: '+str(name))
    print('PASS Sponza',len(expected),'files. Run build.cmd for the full regression suite.')


if __name__=='__main__':
    main()
