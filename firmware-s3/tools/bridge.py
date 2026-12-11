#!/usr/bin/env python3
"""Follow Codex on S3 using the upstream monitor, without rebuilding Tauri.
Requires pyserial (bundled in the local ESP-IDF Python environment) and Node.
Only connects to an esp-s3 hello from the specified Waveshare board model.
"""
import argparse
import json
import queue
import subprocess
import threading
import time
from pathlib import Path

def main():
    import serial
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', required=True)
    parser.add_argument('--duration', type=float, help='optional bounded connection test in seconds')
    args=parser.parse_args()
    if args.duration is not None and args.duration<=0:parser.error('--duration must be positive')
    port=serial.Serial(port=None, baudrate=115200, timeout=0.2, write_timeout=2)
    port.dtr=False; port.rts=False; port.port=args.port
    port.open()
    child=None
    try:
        deadline=time.monotonic()+10
        verified=False
        while time.monotonic()<deadline:
            raw=port.read_until(b'\n',32769)
            try: message=json.loads(raw)
            except (ValueError,UnicodeError): continue
            p=message.get('payload',{})
            if message.get('topic')!='hello': continue
            if p.get('runtime')!='esp-s3' or p.get('deviceModel')!='Waveshare ESP32-S3-Touch-AMOLED-2.16':
                raise SystemExit('Wrong device identity; nothing was forwarded')
            verified=True; break
        if not verified: raise SystemExit('No verified S3 hello in 10 seconds')
        child=subprocess.Popen(['node',str(Path(__file__).with_name('codex-monitor.cjs'))],
                               stdout=subprocess.PIPE,text=True,bufsize=1)
        pending=queue.Queue(maxsize=32)
        def pump():
            for line in child.stdout:
                try: message=json.loads(line)
                except ValueError: continue
                if message.get('topic') not in ('state/codex','session/current'): continue
                try: pending.put_nowait(message)
                except queue.Full: pass
        threading.Thread(target=pump,daemon=True).start()
        next_bind=0
        started=time.monotonic()
        forwarded=0
        print('Following Codex. Press Ctrl+C to stop. No tool permissions are approved by this bridge.')
        while child.poll() is None:
            if args.duration is not None and time.monotonic()-started>=args.duration:
                print(f'Bounded bridge test complete; forwarded {forwarded} state/session messages.')
                return
            if time.monotonic()>=next_bind:
                payload={'topic':'bind','payload':{'desktopDeviceId':'hachimodock-s3-local-bridge'}}
                port.write((json.dumps(payload)+'\n').encode()); next_bind=time.monotonic()+5
            try:
                message=pending.get(timeout=0.1)
                wire=(json.dumps(message,ensure_ascii=False,separators=(',',':'))+'\n').encode()
                if len(wire)<=32768:
                    port.write(wire); forwarded+=1
            except queue.Empty: pass
            port.read(port.in_waiting or 1) # drain periodic hello/acks; do not echo
        raise SystemExit(f'Codex monitor exited with status {child.returncode}')
    except KeyboardInterrupt:
        pass
    finally:
        if child is not None:
            child.terminate()
            try: child.wait(timeout=3)
            except subprocess.TimeoutExpired: child.kill(); child.wait()
        port.close()

if __name__=='__main__': main()
