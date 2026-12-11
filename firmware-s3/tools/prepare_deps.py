#!/usr/bin/env python3
"""Prepare a local, isolated copy of pinned Espressif/Waveshare components.

The cache is read only. All adaptations are confined to firmware-s3/components.
Original licenses and dependency metadata are preserved.
"""
import argparse
import hashlib
import json
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VERSIONS = {
    'espressif__cjson': '1.7.19~2',
    'lvgl__lvgl': '9.5.0',
    'espressif__cmake_utilities': '0.5.3',
    'espressif__esp_lcd_co5300': '2.2.0',
    'espressif__esp_lcd_touch': '1.2.1',
    'waveshare__esp_lcd_touch_cst9217': '2.0.0',
    'espressif__esp_codec_dev': '1.5.11',
}

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cache', required=True, type=Path,
                        help='managed_components directory from an ESP-IDF checkout')
    args = parser.parse_args()
    records = {}
    for name in VERSIONS:
        src, dst = args.cache / name, ROOT / 'components' / name
        if not src.is_dir():
            raise SystemExit(f'Missing dependency: {src}')
        if dst.exists():
            raise SystemExit(f'{dst} already exists; refusing to overwrite local changes')
        expected = 'version: ' + VERSIONS[name]
        if expected not in (src / 'idf_component.yml').read_text().splitlines():
            raise SystemExit(f'Unexpected component version in {src}; expected {VERSIONS[name]}')
        shutil.copytree(src, dst)
        digest = hashlib.sha256()
        for file in sorted(p for p in src.rglob('*') if p.is_file()):
            digest.update(file.relative_to(src).as_posix().encode() + b'\0')
            digest.update(file.read_bytes())
        records[name] = {'version': VERSIONS[name], 'source_tree_sha256': digest.hexdigest()}
    # These dependencies normally arrive via the IDF component manager. Declare
    # them explicitly for the offline build, without changing driver C sources.
    touch = ROOT / 'components/waveshare__esp_lcd_touch_cst9217/CMakeLists.txt'
    touch.write_text(touch.read_text().replace('REQUIRES "esp_lcd"',
                     'REQUIRES "esp_lcd" espressif__esp_lcd_touch'))
    lcd = ROOT / 'components/espressif__esp_lcd_co5300/CMakeLists.txt'
    lcd.write_text(lcd.read_text().replace('include(package_manager)',
        'idf_component_get_property(cu_dir espressif__cmake_utilities COMPONENT_DIR)\n'
        'include("${cu_dir}/package_manager.cmake")'))
    (ROOT / 'components/source-provenance.json').write_text(
        json.dumps(records, indent=2) + '\n')
    print('Prepared dependencies in', ROOT / 'components')

if __name__ == '__main__':
    main()
