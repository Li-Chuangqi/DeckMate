#!/usr/bin/env python3
"""Start/stop the local bridge idempotently; keep credentials outside the repo."""
import argparse
import contextlib
import json
import os
import signal
import subprocess
import sys
import time
import webbrowser
from pathlib import Path

ROOT=Path(__file__).resolve().parent
STATE=Path.home()/'.config/hachimodock-s3'
PID_FILE=STATE/'bridge-process.json'
def live():
    try:
        record=json.loads(PID_FILE.read_text())
        command=subprocess.check_output(['ps','-p',str(record['pid']),'-o','command='],text=True,stderr=subprocess.DEVNULL)
        return record if str(ROOT/'voice_bridge.py') in command else None
    except (OSError,ValueError,KeyError,subprocess.CalledProcessError):return None
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action',choices=['start','stop','status'])
    parser.add_argument('--port',default='/dev/cu.usbmodem1101')
    parser.add_argument('--transport',choices=['auto','usb','ble'],default='auto')
    parser.add_argument('--open',action='store_true',help='Open the private local control page')
    args=parser.parse_args()
    current=live()
    if args.action=='status':print(json.dumps({'running':bool(current),'pid':current['pid'] if current else None}));return
    if args.action=='stop':
        if current:
            os.kill(current['pid'],signal.SIGTERM)
            for _ in range(40):
                if not live():break
                time.sleep(.1)
        with contextlib.suppress(FileNotFoundError):PID_FILE.unlink()
        print('Bridge stopped.');return
    if current:
        if args.open:
            with contextlib.suppress(OSError,ValueError):webbrowser.open(json.loads((STATE/'controller.json').read_text())['url'])
        print('Bridge is already running.');return
    STATE.mkdir(mode=0o700,parents=True,exist_ok=True)
    log=STATE/'bridge.log'
    fd=os.open(log,os.O_WRONLY|os.O_CREAT|os.O_APPEND,0o600);os.fchmod(fd,0o600)
    with os.fdopen(fd,'ab',buffering=0) as output:
        child=subprocess.Popen([sys.executable,str(ROOT/'voice_bridge.py'),'--port',args.port,'--transport',args.transport,'--service'],
            stdin=subprocess.DEVNULL,stdout=output,stderr=subprocess.STDOUT,start_new_session=True)
    time.sleep(.5)
    if child.poll() is not None:raise SystemExit('Bridge did not start; see local bridge.log')
    PID_FILE.write_text(json.dumps({'pid':child.pid,'port':args.port,'transport':args.transport,'script':str(ROOT/'voice_bridge.py')})+'\n')
    PID_FILE.chmod(0o600)
    if args.open:
        for _ in range(30):
            try:
                value=json.loads((STATE/'controller.json').read_text())
                if value.get('pid')==child.pid:webbrowser.open(value['url']);break
            except (OSError,ValueError):pass
            time.sleep(.1)
    print('Persistent bridge started; reconnects automatically. ESP32 microphone attaches locally over USB/Bluetooth; Fn controls Doubao recognition.')
if __name__=='__main__':main()
