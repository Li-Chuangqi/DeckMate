#!/usr/bin/env python3
"""Prepare the original project's hash-pinned WAMR without touching its SDK."""
import importlib.util
import sys
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
script=ROOT.parent/'firmware/tools/prepare_ci_sdk.py'
sys.path.insert(0,str(script.parent))
spec=importlib.util.spec_from_file_location('hachi_ci',script)
module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
cache=ROOT/'.deps';cache.mkdir(exist_ok=True)
archive=ROOT/'build/source-cache'/f'{module.WAMR_REVISION}.tar.gz'
print(module.prepare_wamr(cache,archive if archive.exists() else None))
