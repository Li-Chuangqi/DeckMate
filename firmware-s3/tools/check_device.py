#!/usr/bin/env python3
"""Exercise S3 JSONL states over USB. This never flashes or erases a device."""
import argparse
import json
import time
from pathlib import Path

def main():
    import serial
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port',required=True)
    parser.add_argument('--output',type=Path)
    args=parser.parse_args()
    port=serial.Serial(port=None,baudrate=115200,timeout=0.2,write_timeout=2)
    port.dtr=False;port.rts=False;port.port=args.port;port.open()
    def write(topic,payload):
        port.write((json.dumps({'topic':topic,'payload':payload},ensure_ascii=False)+'\n').encode())
    def wait(topic,request=None,timeout=10):
        end=time.monotonic()+timeout
        while time.monotonic()<end:
            raw=port.read_until(b'\n',32769)
            try: row=json.loads(raw)
            except (ValueError,UnicodeError):continue
            if not isinstance(row,dict):continue
            p=row.get('payload',{})
            if row.get('topic')==topic and isinstance(p,dict) and (request is None or p.get('requestId')==request):return p
        raise RuntimeError(f'Timeout waiting for {topic}: {request}')
    record={'protocol_states':[], 'visual_display':'pending human observation',
            'touch_and_key':'pending human observation', 'long_run':'not tested'}
    try:
        identity=wait('hello')
        assert identity['runtime']=='esp-s3'
        assert identity['deviceModel']=='Waveshare ESP32-S3-Touch-AMOLED-2.16'
        assert identity['hardware']['flashBytes']==16777216
        assert identity['hardware']['psramBytes']>=7*1024*1024
        assert identity['capabilities']['features']['firmwareOta'] is False
        assert identity['capabilities']['appearance']['builtinReady'] is True
        record['identity']=identity
        for phase in ['idle','working','waiting_user','done','error']:
            request='check-'+phase
            write('state/codex',{'state':phase,'statusText':'S3 适配验证：'+phase,'requestId':request})
            assert wait('protocol/ack',request)['ok'] is True
            write('s3/status',{'requestId':'read-'+phase})
            assert wait('s3/status','read-'+phase)['state']==phase
            record['protocol_states'].append(phase)
        write('session/current',{'agentId':'codex','sessions':[
            {'id':'check-a','title':'会话甲：工作中','state':'working','content':'点击屏幕或按 KEY3 切换会话'},
            {'id':'check-b','title':'会话乙：已完成','state':'done','content':'S3 中文与完成动画验证'}], 'requestId':'sessions'})
        assert wait('protocol/ack','sessions')['ok'] is True
        write('s3/status',{'requestId':'read-sessions'})
        snapshot=wait('s3/status','read-sessions')
        assert snapshot['sessionCount']==2
        record['session_snapshot']=snapshot
        record['result']='protocol checks passed; physical display/input still require observation'
        if args.output:
            args.output.write_text(json.dumps(record,ensure_ascii=False,indent=2)+'\n')
        print(json.dumps({'result':record['result'],'states':record['protocol_states'],'sessions':2},ensure_ascii=False))
    finally:port.close()

if __name__=='__main__':main()
