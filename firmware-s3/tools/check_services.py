#!/usr/bin/env python3
"""On-device bounded WASM, installer, network and BLE status smoke test.
No cloud connection, microphone start or keyboard shortcut is requested.
"""
import argparse,base64,hashlib,json,time
from pathlib import Path
import serial

def main():
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('--port',required=True);parser.add_argument('--output',type=Path,required=True);args=parser.parse_args()
    port=serial.Serial(port=None,baudrate=115200,timeout=.1,write_timeout=2,exclusive=True)
    port.dtr=False;port.rts=False;port.port=args.port;port.open()
    def wait(topic,request=None,timeout=12):
        end=time.monotonic()+timeout
        while time.monotonic()<end:
            try:row=json.loads(port.readline())
            except (ValueError,UnicodeError):continue
            payload=row.get('payload',{})
            if row.get('topic')==topic and (request is None or payload.get('requestId')==request):return payload
        raise TimeoutError(topic)
    def command(topic,payload=None):
        request='smoke-'+str(time.monotonic_ns());payload={**(payload or {}),'requestId':request}
        port.write((json.dumps({'topic':topic,'payload':payload},ensure_ascii=False)+'\n').encode())
        response_topic='components/status' if topic.startswith('components/') else topic.split('/')[0]+'/status'
        return wait(response_topic,request)
    result={}
    try:
        result['identity']=wait('hello');assert result['identity'].get('runtime')=='esp-s3'
        deadline=time.monotonic()+15
        while True:
            result['audio_before']=command('audio/status')
            if result['audio_before']['ready'] or time.monotonic()>deadline:break
            time.sleep(.3)
        assert result['audio_before']['ready'] and not result['audio_before']['active']
        result['network']=command('network/status');assert result['network']['ready']
        result['bluetooth']=command('bluetooth/status')
        inventory=command('components/status');assert inventory['ready'] and len(inventory['items'])>=6
        result['components']=[]
        for item in inventory['items']:
            launched=command('components/launch',{'id':item['id']});assert launched['ok'] and launched['running'],launched
            time.sleep(.6);status=command('components/status');assert status['running'] and status['frames']>=2,status
            result['components'].append({k:status[k] for k in ('activeId','frames','frameHash','failures')})
            assert command('components/close')['ok']
        wasm=(Path(__file__).resolve().parents[2]/'pc/builtin-clawpkgs/wasm-piano/runtime/app.wasm').read_bytes()
        meta={'id':'s3-smoke-piano','title':'安装验证','size':len(wasm),'sha256':hashlib.sha256(wasm).hexdigest()}
        assert command('components/install_begin',meta)['ok']
        assert not command('components/install_chunk',{'offset':5,'data':base64.b64encode(wasm[:100]).decode()})['ok']
        for offset in range(0,len(wasm),3072):assert command('components/install_chunk',{'offset':offset,'data':base64.b64encode(wasm[offset:offset+3072]).decode()})['ok']
        assert command('components/install_commit')['ok']
        assert command('components/launch',{'id':meta['id']})['running']
        assert command('components/delete',{'id':meta['id']})['ok']
        assert len(command('components/status')['items'])==len(inventory['items'])
        result['installer']='checksummed upload, launch and deletion passed; wrong offset rejected'
        result['audio_after']=command('audio/status');assert not result['audio_after']['active']
        result['result']='passed'
    finally:
        args.output.write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n');port.close()
    print(json.dumps({'result':result['result'],'components':len(result['components']),'installer':result['installer']},ensure_ascii=False))
if __name__=='__main__':main()
