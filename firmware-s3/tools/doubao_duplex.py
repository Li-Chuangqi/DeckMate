#!/usr/bin/env python3
"""Seeduplex's JSON Realtime protocol. Credentials stay on the host.

Official protocol:
https://docs.volcengine.com/docs/doubao-voice/end-to-end-real-time-voice-full-duplex-version?lang=zh
Input: 16 kHz signed int16 mono PCM, paced in 20 ms frames.
Output: 24 kHz signed int16 mono PCM (resample at the host/device boundary).
"""
import argparse
import asyncio
import base64
import inspect
import json
from pathlib import Path

DEFAULT_CONFIG = Path.home()/'.config/hachimodock-s3/doubao.json'
DEFAULT_ENDPOINT = 'wss://openspeech.bytedance.com/api/v3/duplex/realtime/dialogue'

def session_request(config):
    return {
        'type': 'session.create',
        'session': {
            'model': config.get('model', '1.2.6.1'),
            'instructions': '你是一只友好、简洁的西高地桌面小伙伴。用自然中文陪伴用户。',
            'audio': {
                'input': {'format': {'type': 'pcm', 'rate': 16000}},
                'output': {'format': {'type': 'pcm_s16le', 'rate': 24000},
                           'voice': config.get('voice', 'zh_female_vv_jupiter_bigtts')},
            },
        },
    }

def audio_delta(event):
    if event.get('type') != 'response.output_audio.delta':
        return None
    encoded=event.get('delta', '')
    if not isinstance(encoded, str) or len(encoded)>1024*1024:
        raise ValueError('Invalid bounded audio delta')
    decoded=base64.b64decode(encoded, validate=True)
    if len(decoded)%2:
        raise ValueError('Unaligned signed-int16 audio')
    return decoded

class DoubaoDuplex:
    def __init__(self, config):
        self.config=config
        self.socket=None
    async def connect(self):
        import websockets
        endpoint=self.config.get('endpoint',DEFAULT_ENDPOINT)
        if endpoint != DEFAULT_ENDPOINT:
            raise ValueError('Unexpected speech endpoint; refusing credential forwarding')
        header='additional_headers' if 'additional_headers' in inspect.signature(websockets.connect).parameters else 'extra_headers'
        self.socket=await websockets.connect(endpoint,
            **{header:{'X-Api-Key':self.config['api_key']}},
            open_timeout=20,max_size=4*1024*1024)
        await self.send(session_request(self.config))
    async def send(self,event):
        await self.socket.send(json.dumps(event,ensure_ascii=False,separators=(',',':')))
    async def receive(self):
        event=json.loads(await self.socket.recv())
        if not isinstance(event,dict):raise ValueError('Invalid service event')
        return event
    async def send_audio(self,pcm):
        if len(pcm)!=640:raise ValueError('Expected 20 ms of 16 kHz mono PCM')
        await self.send({'type':'input_audio_buffer.append','audio':base64.b64encode(pcm).decode()})
    async def mute(self,enabled):
        await self.send({'type':'input_audio_mute.commit' if enabled else 'input_audio_unmute.commit'})
    async def cancel(self):
        await self.send({'type':'response.cancel'})
    async def close(self):
        if self.socket is not None:
            try:await self.send({'type':'session.close'})
            finally:await self.socket.close();self.socket=None

async def probe(config_path,output):
    cfg=json.loads(config_path.read_text())
    client=DoubaoDuplex(cfg)
    result={'endpoint':'doubao-seeduplex','events':[],'created':False}
    try:
        await client.connect()
        for _ in range(10):
            event=await asyncio.wait_for(client.receive(),15)
            kind=event.get('type','unknown');result['events'].append(kind)
            if kind=='error':
                result['error_code']=event.get('error',{}).get('code',event.get('code'))
                break
            if kind=='session.created':
                result['created']=True
                await client.mute(True)
                break
    except Exception as error:
        result['exception_type']=type(error).__name__
        status=getattr(getattr(error,'response',None),'status_code',None)
        if status:result['http_status']=status
    finally:
        try:await client.close()
        except Exception:pass
    if output:output.write_text(json.dumps(result,indent=2)+'\n')
    print(json.dumps(result))
    return result['created']

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--probe',action='store_true',required=True)
    parser.add_argument('--config',type=Path,default=DEFAULT_CONFIG)
    parser.add_argument('--output',type=Path)
    args=parser.parse_args()
    raise SystemExit(0 if asyncio.run(probe(args.config,args.output)) else 1)

if __name__=='__main__':main()
