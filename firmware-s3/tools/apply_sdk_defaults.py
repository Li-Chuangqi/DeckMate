#!/usr/bin/env python3
"""Apply selected new feature defaults to this project's generated sdkconfig."""
import argparse
import re
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--prefix',required=True);args=p.parse_args()
    current=(ROOT/'sdkconfig').read_text().splitlines()
    for line in (ROOT/'sdkconfig.defaults').read_text().splitlines():
        if not line.startswith(args.prefix) or '=' not in line:continue
        key=line.split('=',1)[0]
        current=[old for old in current if not old.startswith(key+'=') and old!='# '+key+' is not set']
        current.append(line)
    (ROOT/'sdkconfig').write_text('\n'.join(current)+'\n')
if __name__=='__main__':main()
