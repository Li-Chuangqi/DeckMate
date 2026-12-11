"""Local-only controller sharing the bridge's single device connection.
No cloud key, pairing key, recording or transcript is returned by this HTTP API.
The random browser token is stored in a private local file and URL fragment.
"""
import asyncio
import base64
import contextlib
import hashlib
import hmac
import io
import json
import os
from pathlib import Path,PurePosixPath
import re
import secrets
import zipfile
from agent_events import validate_event,merge_event,CATALOG

STATE=Path.home()/'.config/hachimodock-s3'
PORT=21347
ORIGIN=f'http://127.0.0.1:{PORT}'
def private_json(path,value):
    path.parent.mkdir(mode=0o700,parents=True,exist_ok=True)
    temporary=path.with_suffix('.tmp')
    fd=os.open(temporary,os.O_WRONLY|os.O_CREAT|os.O_TRUNC,0o600);os.fchmod(fd,0o600)
    with os.fdopen(fd,'w') as output:json.dump(value,output);output.write('\n')
    temporary.replace(path)

def wasm_package(raw):
    """Read bounded archive members without extracting any files."""
    if len(raw)>2*1024*1024:raise ValueError('package_too_large')
    with zipfile.ZipFile(io.BytesIO(raw)) as archive:
        infos=archive.infolist()
        if len(infos)>256 or sum(info.file_size for info in infos)>8*1024*1024:raise ValueError('package_budget')
        names=set()
        for info in infos:
            path=PurePosixPath(info.filename)
            if path.is_absolute() or '..' in path.parts or '\\' in info.filename or info.filename in names:raise ValueError('unsafe_package_path')
            names.add(info.filename)
            if (info.external_attr>>16)&0o170000==0o120000:raise ValueError('package_symlink')
        required={'hachiapp.json':4096,'runtime/widget.json':16384,'runtime/app.wasm':192*1024}
        files={}
        for name,limit in required.items():
            info=archive.getinfo(name)
            if not 0<info.file_size<=limit:raise ValueError('member_budget')
            files[name]=archive.read(info)
    app=json.loads(files['hachiapp.json']);widget=json.loads(files['runtime/widget.json']);wasm=files['runtime/app.wasm']
    identifier=app.get('id','');title=widget.get('dashboard',{}).get('title','')
    if not re.fullmatch('[a-z0-9_-]{1,24}',identifier) or not isinstance(title,str) or not 0<len(title.encode())<=96:raise ValueError('invalid_component_metadata')
    digest=hashlib.sha256(wasm).hexdigest()
    if widget.get('hachiWasm')!=digest:raise ValueError('wasm_checksum_mismatch')
    if not wasm.startswith(b'\0asm\x01\0\0\0'):raise ValueError('invalid_wasm')
    if any(k in widget for k in ('network','hachiNetwork','graphics')):raise ValueError('component_requires_unsupported_services')
    return {'id':identifier,'title':title,'size':len(wasm),'sha256':digest},wasm

class LocalControl:
    def __init__(self,port=PORT):
        if type(port)is not int or not 1024<=port<=65535:raise ValueError('invalid_control_port')
        self.port=port;self.origin=f'http://127.0.0.1:{port}'
        self.bridge=None;self.transport=None;self.token=secrets.token_urlsafe(32)
        self.lock=asyncio.Lock()
    def pairing(self):
        try:
            value=json.loads((STATE/'lan.json').read_text())
            if not isinstance(value.get('address'),str) or value['address'] in ('','0.0.0.0'):return None
            if len(base64.b64decode(value['pairKey'],validate=True))!=32:return None
            return value
        except (OSError,ValueError,KeyError):return None
    async def start(self):
        server=await asyncio.start_server(self.handle,'127.0.0.1',self.port,limit=8192)
        private_json(STATE/'controller.json',{'url':self.origin+'/#'+self.token,'pid':os.getpid()})
        return server
    def remove_state(self):
        with contextlib.suppress(OSError):
            value=json.loads((STATE/'controller.json').read_text())
            if value.get('pid')==os.getpid():(STATE/'controller.json').unlink()
    async def action(self,path,data):
        bridge=self.bridge
        if path=='/api/setup':
            from client_setup import inspect_setup
            return await inspect_setup()
        if path=='/api/agent-event':
            event=validate_event(data)
            async with self.lock:
                try:existing=json.loads((STATE/'agent-events.json').read_text())
                except (OSError,ValueError):existing={}
                private_json(STATE/'agent-events.json',merge_event(existing,event))
            return {'ok':True}
        if path=='/api/voice-inputs':
            from voice_inputs import inspect
            return await inspect()
        if path=='/api/voice-input/select':
            from voice_inputs import select
            if bridge and (bridge.running or (getattr(bridge,'input_action_task',None) and not bridge.input_action_task.done())):raise ValueError('end_voice_before_switch')
            return await select(data.get('provider'))
        if path=='/api/agents':
            from client_setup import inspect_agents
            presence=await inspect_agents()
            return {'agents':CATALOG,'status':getattr(bridge,'agent_catalog_status',{}) if bridge else {},'presence':presence}
        if path=='/api/dashboard':
            return {'connected':bool(bridge and bridge.device_ready),'dashboard':bridge.dashboard if bridge else {},'transcript':bridge.transcript if bridge else '','sessions':getattr(bridge,'sessions',[]) if bridge else []}
        if path=='/api/status':
            return {'connected':bool(bridge and bridge.device_ready),'transport':self.transport,
                    'device':bridge.identity if bridge else {},'voice':bool(bridge and bridge.running),
                    'voiceError':bridge.last_voice_error if bridge else None,
                    'voiceMode':bridge.voice_mode if bridge else 'doubao_fn',
                    'voiceBridgeVersion':'0.6.2-input-source',
                    'hostBridgeVersion':'0.6.6-mac-client',
                    'dictationState':bridge.dictation_status if bridge else 'idle',
                    'usbMicrophone':bool(bridge and bridge.capture_running),
                    'localTest':bool(bridge and bridge.local_test_active),
                    'metrics':dict(bridge.metrics) if bridge else {},
                    'voiceShortcut':getattr(bridge.microphone,'shortcut',None) if bridge else None,
                    'voicePreparation':getattr(bridge.microphone,'preparation',None) if bridge else None,
                    'recordingConfirmed':bool(bridge and getattr(bridge.microphone,'recording_confirmed',False)),
                    'cloudEvents':dict(bridge.cloud_event_counts) if bridge else {}}
        if not bridge or not bridge.device_ready:raise ConnectionError('device_offline')
        if path=='/api/voice':
            if bridge.local_test_active:return {'ok':False,'error':'设备正在自检，请稍后开始语音'}
            result=await bridge.toggle()
            if result is False:return {'ok':False,'error':bridge.last_voice_error or 'voice_prepare_failed'}
            return {'ok':True}
        if path=='/api/audio-check':
            if bridge.capture_running:raise ValueError('USB 麦克风使用中')
            if bridge.voice_task and not bridge.voice_task.done():raise ValueError('end_voice_before_test')
            duration=data.get('duration',20)
            if not isinstance(duration,int) or not 5<=duration<=60:raise ValueError('invalid_test_duration')
            async with self.lock:
                bridge.local_test_active=True;bridge.last_device_audio_error=None
                snapshots=[];epoch=0x70000000
                try:
                    reply=await bridge.request('audio/start')
                    if not reply.get('ok'):raise ValueError('audio_test_start_rejected')
                    bridge.send('audio/play_begin',{'epoch':epoch})
                    frame=base64.b64encode(bytes(640)).decode();due=asyncio.get_running_loop().time()
                    for index in range(duration*50):
                        if index%15==0:bridge.send('audio/keepalive',{})
                        bridge.send('audio/play_chunk',{'epoch':epoch,'data':frame})
                        if index%50==0:snapshots.append(await bridge.request('audio/status'))
                        if bridge.last_device_audio_error:break
                        due+=.02;await asyncio.sleep(max(0,due-asyncio.get_running_loop().time()))
                    snapshots.append(await bridge.request('audio/status'))
                    return {'passed':not bridge.last_device_audio_error,'deviceError':bridge.last_device_audio_error,'snapshots':snapshots,'framesSent':index+1,'cloudUpload':False}
                finally:
                    bridge.send('audio/stop',{});bridge.local_test_active=False
        if path=='/api/speaker-test':
            if bridge.capture_running:raise ValueError('USB 麦克风使用中')
            if bridge.voice_task and not bridge.voice_task.done():raise ValueError('end_voice_before_test')
            async with self.lock:
                reply=await bridge.request('components/launch',{'id':'wasm-piano'})
                if not reply.get('ok'):raise ValueError('speaker_test_unavailable')
                try:
                    for _ in range(3):
                        reply=await bridge.request('components/key',{'key':5})
                        if not reply.get('ok'):raise ValueError('speaker_test_failed')
                        await asyncio.sleep(.45)
                finally:await bridge.request('components/close')
            return {'ok':True}
        if path=='/api/install':
            if bridge.voice_task and not bridge.voice_task.done():raise ValueError('end_voice_before_install')
            meta,wasm=wasm_package(base64.b64decode(data.get('archive',''),validate=True))
            async with self.lock:
                try:
                    reply=await bridge.request('components/install_begin',meta)
                    if not reply.get('ok'):raise ValueError('install_begin_rejected')
                    for offset in range(0,len(wasm),3072):
                        reply=await bridge.request('components/install_chunk',{'offset':offset,'data':base64.b64encode(wasm[offset:offset+3072]).decode()})
                        if not reply.get('ok'):raise ValueError('install_chunk_rejected')
                    reply=await bridge.request('components/install_commit')
                    if not reply.get('ok'):raise ValueError('install_validation_rejected')
                    return reply
                except BaseException:
                    with contextlib.suppress(Exception):await bridge.request('components/install_abort')
                    raise
        if path=='/api/pair':
            if self.transport!='USB':raise ValueError('usb_pairing_required')
            reply=await bridge.request('network/pair')
            if not reply.get('ok') or not reply.get('pairKey'):raise ValueError('pairing_failed')
            private_json(STATE/'lan.json',{'pairKey':reply['pairKey'],'address':reply.get('address'),
                'boardDeviceId':bridge.identity.get('boardDeviceId')})
            reply.pop('pairKey',None);return reply
        allowed={'network/status','network/configure','network/unpair','bluetooth/status','bluetooth/config',
                 'components/status','components/launch','components/close','components/delete','audio/status','input/status','s3/status','display/status','display/benchmark','s3/page'}
        if path!='/api/command' or data.get('topic') not in allowed:raise ValueError('unsupported_command')
        if data['topic'] in ('display/benchmark','s3/page'):
            if self.transport!='USB':raise ValueError('usb_diagnostic_required')
            if bridge.running or bridge.voice_requested:raise ValueError('voice_busy')
            payload=data.get('payload',{})
            if type(payload.get('page')) is not int or payload['page'] not in (4,5,6):raise ValueError('invalid_page')
            if data['topic']=='display/benchmark' and (type(payload.get('durationMs')) is not int or not 3000<=payload['durationMs']<=30000):raise ValueError('invalid_duration')
        reply=await bridge.request(data['topic'],data.get('payload',{}))
        if data['topic']=='network/unpair' and reply.get('ok'):
            with contextlib.suppress(FileNotFoundError):(STATE/'lan.json').unlink()
        if data['topic']=='network/status' and reply.get('online'):
            pair=self.pairing()
            if not pair:
                with contextlib.suppress(OSError,ValueError):pair=json.loads((STATE/'lan.json').read_text())
            if pair and pair.get('boardDeviceId')==bridge.identity.get('boardDeviceId'):
                pair['address']=reply['address'];private_json(STATE/'lan.json',pair)
        return reply
    async def handle(self,reader,writer):
        status=200;content_type='application/json; charset=utf-8'
        try:
            head=await asyncio.wait_for(reader.readuntil(b'\r\n\r\n'),4)
            lines=head.decode('ascii').split('\r\n');method,path,_=lines[0].split(' ')
            headers={}
            for line in lines[1:]:
                if not line:continue
                key,value=line.split(':',1);key=key.lower()
                if key in headers:raise ValueError('duplicate_header')
                headers[key]=value.strip()
            if headers.get('host')!=f'127.0.0.1:{self.port}':raise ValueError('invalid_host')
            if method=='GET' and path=='/':
                body=Path(__file__).with_name('control.html').read_bytes();content_type='text/html; charset=utf-8'
            else:
                if headers.get('origin') not in (None,self.origin) or not hmac.compare_digest(headers.get('x-hachi-token',''),self.token):raise ValueError('local_access_required')
                if method!='POST' or headers.get('content-type','').split(';')[0]!='application/json' or 'transfer-encoding' in headers:raise ValueError('invalid_request')
                length=int(headers.get('content-length','0'))
                if not 2<=length<=3*1024*1024:raise ValueError('request_budget')
                raw=await asyncio.wait_for(reader.readexactly(length),8);data=json.loads(raw)
                if not isinstance(data,dict):raise ValueError('invalid_payload')
                body=json.dumps(await self.action(path,data),ensure_ascii=False).encode()
        except Exception as error:
            status=400
            # Never reflect requests, Wi-Fi passwords, service headers or keys.
            body=json.dumps({'ok':False,'error':type(error).__name__}).encode()
        response=(f'HTTP/1.1 {status} {"OK" if status==200 else "Bad Request"}\r\nContent-Type: {content_type}\r\nContent-Length: {len(body)}\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\nContent-Security-Policy: default-src \'self\'; script-src \'unsafe-inline\'; style-src \'unsafe-inline\'; connect-src \'self\'; frame-ancestors \'none\'\r\nConnection: close\r\n\r\n').encode()
        writer.write(response+body)
        with contextlib.suppress(Exception):await writer.drain()
        writer.close()
        with contextlib.suppress(Exception):await writer.wait_closed()
