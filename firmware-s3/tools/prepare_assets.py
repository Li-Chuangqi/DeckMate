#!/usr/bin/env python3
"""Convert the original HachimoDock terrier clips to bounded S3 RGB565 loops.
Run from any directory. Requires FFmpeg; no Python imaging dependency needed.
"""
import hashlib
import json
import subprocess
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SOURCES = {
    'idle': 'idle.daydreaming', 'working': 'working.typing',
    'waiting_user': 'waiting_user', 'done': 'done', 'error': 'error',
}

def main():
    out = ROOT / 'assets'
    out.mkdir(exist_ok=True)
    manifest = {'width': 200, 'height': 200, 'fps': 6,
                'format': 'rgb565le', 'background': 'black', 'clips': {}}
    for state, name in SOURCES.items():
        source = ROOT.parent / 'pc/public/terrier-clips' / (name + '.mp4')
        target = out / (state + '.rgb')
        subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y',
            '-i', str(source), '-t', '3', '-vf',
            'fps=6,scale=200:200:force_original_aspect_ratio=decrease,'
            'pad=200:200:(ow-iw)/2:(oh-ih)/2:color=black',
            '-frames:v', '18', '-pix_fmt', 'rgb565le', '-f', 'rawvideo', str(target)], check=True)
        size = target.stat().st_size
        if not size or size % 80000:
            raise SystemExit(f'Invalid frame data: {target}')
        manifest['clips'][state] = {
            'frames': size // 80000,
            'source': str(source.relative_to(ROOT.parent)),
            'source_sha256': hashlib.sha256(source.read_bytes()).hexdigest(),
            'sha256': hashlib.sha256(target.read_bytes()).hexdigest(),
        }
        print(state, size // 80000, 'frames')
    if sum((out / (s + '.rgb')).stat().st_size for s in SOURCES) > 9 * 1024 * 1024:
        raise SystemExit('Asset budget exceeded')
    (out / 'manifest.json').write_text(json.dumps(manifest, indent=2) + '\n')
    prepare_components(out)

def prepare_components(out):
    catalog=[]
    for source in sorted((ROOT.parent/'pc/builtin-clawpkgs').glob('*/runtime/app.wasm')):
        metadata=json.loads(source.with_name('widget.json').read_text())
        digest=hashlib.sha256(source.read_bytes()).hexdigest()
        if digest!=metadata.get('hachiWasm'):raise ValueError('Built-in WASM checksum mismatch')
        identifier=source.parent.parent.name
        target='w-'+identifier+'.wasm'
        if len(target)>32:raise ValueError('SPIFFS filename limit')
        shutil.copyfile(source,out/target)
        catalog.append({'id':identifier,'title':metadata['dashboard']['title'],'file':target,'sha256':digest})
    (out/'components.json').write_text(json.dumps(catalog,ensure_ascii=False,indent=2)+'\n')
    print('Prepared',len(catalog),'original WASM components')

if __name__ == '__main__':
    main()
