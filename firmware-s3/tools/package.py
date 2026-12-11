#!/usr/bin/env python3
"""Package the verified S3 build, licenses, port sources and desktop patch."""
import hashlib
import json
import shutil
import subprocess
import zipfile
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
REPO=ROOT.parent
def main():
    build=ROOT/'build'
    args=json.loads((build/'flasher_args.json').read_text())
    assert args['extra_esptool_args']['chip']=='esp32s3'
    description=json.loads((build/'project_description.json').read_text())
    version=description['project_version']
    application_sha=hashlib.sha256((build/'hachimodock_s3.bin').read_bytes()).hexdigest()
    for report in ('services-validation.json','audio-validation-services.json','audio-long-validation.json'):
        validation=json.loads((ROOT/report).read_text())
        if validation.get('result')!='passed' and validation.get('passed') is not True:
            raise SystemExit('Required device validation has not passed: '+report)
        observed_version=validation.get('firmware',validation.get('identity',{}).get('fw'))
        if observed_version!=version or validation.get('application_sha256')!=application_sha:
            raise SystemExit('Validation does not match this build: '+report)
    target=ROOT/('dist/HachimoDock-S3-AMOLED-2.16-'+version)
    target.mkdir(parents=True,exist_ok=False)
    for rel in args['flash_files'].values():
        dest=target/rel;dest.parent.mkdir(parents=True,exist_ok=True)
        shutil.copy2(build/rel,dest)
    for rel in ['flasher_args.json','flash_args']:
        shutil.copy2(build/rel,target/rel)
    for rel in ['README.md','MIGRATION.md','services-validation.json','audio-validation-services.json','audio-long-validation.json','bluetooth-validation.json','doubao-probe.json']:
        if (ROOT/rel).exists():shutil.copy2(ROOT/rel,target/rel)
    for rel in ['LICENSE','THIRD_PARTY_NOTICES.md']:
        shutil.copy2(REPO/rel,target/rel)
    shutil.copytree(REPO/'licenses',target/'licenses',dirs_exist_ok=True)
    for rel in ['main','tools','ports','tests']:
        shutil.copytree(ROOT/rel,target/'source/firmware-s3'/rel,dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns('__pycache__','*.pyc'))
    for rel in ['CMakeLists.txt','sdkconfig.defaults','partitions.csv','build.sh','start-codex-bridge.command','stop-codex-bridge.command']:
        shutil.copy2(ROOT/rel,target/'source/firmware-s3'/rel)
    provenance=json.loads((ROOT/'components/source-provenance.json').read_text())
    info={'upstream_tag':'v0.1.282','upstream_commit':subprocess.check_output(['git','rev-parse','HEAD'],cwd=REPO,text=True).strip(),
        'board':'Waveshare ESP32-S3-Touch-AMOLED-2.16','sdk':'ESP-IDF v6.0.1-dirty (existing local SDK)',
        'application_bytes':(build/'hachimodock_s3.bin').stat().st_size,
        'application_sha256':hashlib.sha256((build/'hachimodock_s3.bin').read_bytes()).hexdigest(),
        'version':version,
        'flash_offsets':args['flash_files'],'dependencies':provenance,
        'full_flash_backup':'Stored separately on owner computer; not included',
        'rust_tauri_build':'not run; use included Python/Node bridge with full local checkout'}
    (target/'build-info.json').write_text(json.dumps(info,indent=2)+'\n')
    diff=subprocess.check_output(['git','diff','--binary'],cwd=REPO)
    (target/'source/desktop-s3.patch').write_bytes(diff)
    shutil.copy2(ROOT/'assets/manifest.json',target/'asset-manifest.json')
    shutil.copy2(ROOT/'assets/components.json',target/'component-manifest.json')
    notices=target/'driver-licenses';notices.mkdir(exist_ok=True)
    for component in (ROOT/'components').iterdir():
        if not component.is_dir():continue
        for file in component.iterdir():
            if file.is_file() and 'license' in file.name.lower():
                shutil.copy2(file,notices/(component.name+'-'+file.name))
    sums=[]
    for file in sorted(p for p in target.rglob('*') if p.is_file() and p.name!='SHA256SUMS'):
        sums.append(hashlib.sha256(file.read_bytes()).hexdigest()+'  '+file.relative_to(target).as_posix())
    (target/'SHA256SUMS').write_text('\n'.join(sums)+'\n')
    archive=Path(str(target)+'.zip')
    with zipfile.ZipFile(archive,'w',compression=zipfile.ZIP_DEFLATED) as z:
        for file in sorted(p for p in target.rglob('*') if p.is_file()):
            z.write(file,file.relative_to(target.parent))
    print(archive)
    print('Archive SHA256:',hashlib.sha256(archive.read_bytes()).hexdigest())

if __name__=='__main__':main()
