#!/usr/bin/env python3
"""Download pinned official DSP components and verify each file checksum.
Uses the already-installed ESP-IDF Component Manager client for registry access.
"""
import concurrent.futures
import hashlib
import io
import json
import shutil
import zipfile
from pathlib import Path
import requests
from idf_component_tools.registry.storage_client import StorageClient

ROOT=Path(__file__).resolve().parents[1]
PINNED={'esp-sr':'2.5.3','esp-dsp':'1.8.0','esp-dl':'3.3.15','dl_fft':'0.8.0'}

def fetch(item):
    name,version=item
    target=ROOT/'components'/('espressif__'+name)
    if target.exists():
        if (target/'source-download.json').exists():return name+' already prepared'
        raise RuntimeError('Refusing to overwrite '+str(target))
    client=StorageClient('https://components-file.espressif.com')
    meta=client.component('espressif/'+name,'=='+version)
    response=requests.get(meta['download_url'],timeout=120);response.raise_for_status()
    checks=requests.get(meta['checksums_url'],timeout=30);checks.raise_for_status()
    staging=target.with_name(target.name+'.download')
    if staging.exists():raise RuntimeError('Previous staging directory exists: '+str(staging))
    staging.mkdir(parents=True)
    try:
        with zipfile.ZipFile(io.BytesIO(response.content)) as archive:
            for entry in archive.infolist():
                output=(staging/entry.filename).resolve()
                if not output.is_relative_to(staging.resolve()):raise RuntimeError('Invalid archive path')
            archive.extractall(staging)
        manifest=checks.json()
        # Registry packages also include CHECKSUMS.json; the external copy
        # supplies the integrity data independently of the downloaded ZIP.
        files=manifest['files']
        for entry in files:
            file=staging/entry['path']
            digest=hashlib.sha256(file.read_bytes()).hexdigest()
            if digest!=entry['hash']:raise RuntimeError('Checksum mismatch: '+entry['path'])
        (staging/'source-download.json').write_text(json.dumps({
            'name':'espressif/'+name,'version':version,'component_hash':meta['component_hash'],
            'archive_sha256':hashlib.sha256(response.content).hexdigest(),
            'download_url':meta['download_url'],'files_verified':len(files)},indent=2)+'\n')
        if name=='esp-sr':
            cmake=staging/'CMakeLists.txt'
            cmake.write_text(cmake.read_text().replace('        cjson\n','        espressif__cjson\n'))
        staging.rename(target)
    except Exception:
        shutil.rmtree(staging)
        raise
    return name+' '+version+' verified'

def main():
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        for result in pool.map(fetch,PINNED.items()):print(result,flush=True)

if __name__=='__main__':main()
