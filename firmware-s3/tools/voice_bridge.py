#!/usr/bin/env python3
"""Agent status, an ESP32 microphone and automatic input-source/voice preparation.

PCM stays local on USB/Bluetooth/CoreAudio. Buttons use the observed shortcut; Doubao IME owns
recognition and insertion. No recording or transcript is saved by this bridge.
Native macOS Dictation and legacy conversation are explicit opt-in modes.
"""
import argparse
import asyncio
import audioop
import base64
import contextlib
import json
import os
import queue
import signal
import subprocess
import threading
import time
from collections import deque
from pathlib import Path
from doubao_duplex import DoubaoDuplex,DEFAULT_CONFIG,audio_delta
from system_dictation import SystemDictation,DictationError
from doubao_input import DoubaoMicrophone
from audio_wire import decode_audio
from ble_transport import BlePort,load_pair,pin_usb_identity
from transport_priority import probe_usb
from usb_transport import USBSerial

def resolve_serial_port(requested,available=None):
    """Follow a re-enumerated native S3 only when the old port disappeared."""
    if not requested.startswith('/dev/') or Path(requested).exists():return requested
    if available is None:
        from serial.tools.list_ports import comports
        available=comports()
    matches=[p.device for p in available if p.vid==0x303A and p.pid==0x1001]
    return matches[0] if len(matches)==1 else requested

class VoiceBridge:
    def __init__(self,port,config,expected_id=None,transport_kind='USB',usb_port=None,auto_transport=True):
        self.port=port;self.config=config;self.transport_kind=transport_kind
        self.usb_port=usb_port;self.auto_transport=auto_transport;self.identity_pinned=False
        self.voice_mode=config.get('voiceMode','doubao_fn')
        self.dictation=None;self.dictation_status='idle'
        self.capture_running=False;self.microphone=None;self.microphone_task=None
        self.hardware_fn_held=False;self.fn_deadline=0
        self.input_action_task=None;self.voice_requested=False
        self.incoming=queue.Queue(maxsize=128)
        self.finished=threading.Event()
        self.voice=None;self.voice_task=None
        self.mic=asyncio.Queue(maxsize=10)
        self.playback=deque(maxlen=1500)
        self.epoch=1;self.resampler=None;self.remainder=b''
        self.cloud_speaking=False;self.cancel_pending=False
        self.device_ready=False;self.running=False
        self.capture_epoch=None;self.start_ack=None;self.start_request=None
        self.requests={};self.identity={};self.started=time.monotonic()
        self.expected_id=expected_id;self.last_voice_error=None
        self.last_device_activity=self.started
        self.cloud_event_counts={}
        self.local_test_active=False;self.last_device_audio_error=None
        self.metrics={'mic_frames':0,'play_frames':0,'mic_overruns':0,'cancellations':0,'sessions':0,'monitor_restarts':0,'agent_updates':0}
        self.child=None;self.collector_process_lock=threading.Lock()
        self.agent_lock=threading.Lock();self.pending_agents={};self.last_agent_dashboard=time.monotonic()
        self.dashboard={};self.sessions=[]
        self.agent_catalog_status={}
        self.transcript=''
        self.toggle_lock=asyncio.Lock()
    def reader(self):
        buffered=bytearray();discard=False
        while not self.finished.is_set():
            try:chunk=self.port.read(4096)
            except Exception:
                self.finished.set();break
            for byte in chunk:
                if byte==10:
                    if buffered and not discard:
                        try:row=json.loads(buffered)
                        except (ValueError,UnicodeError):
                            diagnostic=buffered.decode('utf-8',errors='replace').strip()
                            if diagnostic.startswith(('assert failed:','Guru Meditation Error:','Backtrace:')):
                                print('Device diagnostic:',diagnostic[:1000],flush=True)
                            row=None
                        if isinstance(row,dict):
                            try:self.incoming.put_nowait(row)
                            except queue.Full:self.finished.set()
                    buffered.clear();discard=False
                elif not discard:
                    if len(buffered)>=32768:buffered.clear();discard=True
                    else:buffered.append(byte)
    def send(self,topic,payload):
        data=(json.dumps({'topic':topic,'payload':payload},ensure_ascii=False,separators=(',',':'))+'\n').encode()
        if len(data)>32768:raise ValueError('Oversized device command')
        self.port.write(data)
    async def request(self,topic,payload=None):
        if not self.device_ready or self.finished.is_set():raise ConnectionError('device_offline')
        request='local-'+str(time.monotonic_ns())
        future=asyncio.get_running_loop().create_future();self.requests[request]=future
        try:
            self.send(topic,{**(payload or {}),'requestId':request})
            return await asyncio.wait_for(future,8)
        finally:self.requests.pop(request,None)
    async def flush(self,notify_cloud=False):
        self.epoch+=1;self.playback.clear();self.remainder=b'';self.resampler=None
        self.send('audio/play_flush',{'epoch':self.epoch})
        if notify_cloud and self.voice:
            await self.voice.cancel();self.metrics['cancellations']+=1
    async def stop_voice(self):
        self.running=False
        with contextlib.suppress(Exception):self.send('audio/stop',{})
        self.capture_epoch=None
        self.playback.clear();self.remainder=b'';self.resampler=None
        while not self.mic.empty():self.mic.get_nowait()
        client=self.voice;self.voice=None
        if client:
            with contextlib.suppress(Exception):
                await asyncio.wait_for(client.close(),4)
        with contextlib.suppress(Exception):
            self.send('state/voice',{'state':'idle','statusText':'听写已结束，点击语音输入再开始'})
    async def upload(self,client):
        due=time.monotonic()
        while self.running and self.voice is client:
            pcm=await asyncio.wait_for(self.mic.get(),3)
            delay=due-time.monotonic()
            if delay>0:await asyncio.sleep(delay)
            await client.send_audio(pcm)
            self.metrics['mic_frames']+=1
            due=max(due+.02,time.monotonic()-.02)
    async def cloud_events(self,client):
        text=''
        while self.running and self.voice is client:
            event=await client.receive();kind=event.get('type','')
            if isinstance(kind,str) and len(kind)<96 and len(self.cloud_event_counts)<32:
                self.cloud_event_counts[kind]=self.cloud_event_counts.get(kind,0)+1
            if kind=='error':raise RuntimeError('speech_service_error')
            if kind=='conversation.item.input_audio_transcription.started':
                if self.cloud_speaking:
                    self.cancel_pending=True
                    await self.flush(notify_cloud=True)
                else:await self.flush()
                text=''
                self.send('state/voice',{'state':'working','statusText':'正在听你说话'})
            elif kind=='conversation.item.input_audio_transcription.delta':
                delta=event.get('delta','')
                if isinstance(delta,str):
                    text=(text+delta)[-150:];self.transcript=text;self.send('speech/text',{'text':'你：'+text})
            elif kind=='response.output_text.delta':
                delta=event.get('delta','')
                if isinstance(delta,str):text=(text+delta)[-150:];self.send('speech/text',{'text':text})
            elif kind=='response.output_audio.started':
                if self.cancel_pending:continue
                self.cloud_speaking=True
                await self.flush();text=''
                self.send('audio/play_begin',{'epoch':self.epoch})
                self.send('state/voice',{'state':'working','statusText':'小狗正在回复'})
            elif kind=='response.output_audio.delta':
                if self.cancel_pending:continue
                raw=audio_delta(event)
                converted,self.resampler=audioop.ratecv(raw,2,1,24000,16000,self.resampler)
                data=self.remainder+converted
                while len(data)>=640:
                    if len(self.playback)==self.playback.maxlen:raise RuntimeError('speech_playback_budget')
                    self.playback.append((self.epoch,data[:640]));data=data[640:]
                self.remainder=data
            elif kind=='response.output_audio.done':
                self.cloud_speaking=False
                if self.cancel_pending:continue
                if self.remainder:
                    if len(self.playback)==self.playback.maxlen:raise RuntimeError('speech_playback_budget')
                    self.playback.append((self.epoch,self.remainder.ljust(640,b'\0')));self.remainder=b''
            elif kind=='response.canceled':
                self.cancel_pending=False;self.cloud_speaking=False
                await self.flush()
            elif kind=='session.closed':return
    async def conversation(self):
        tasks=[]
        self.last_voice_error=None
        try:
            client=DoubaoDuplex(self.config)
            self.voice=client
            await client.connect()
            while True:
                event=await asyncio.wait_for(client.receive(),15)
                if event.get('type')=='session.created':break
                if event.get('type')=='error':raise RuntimeError('speech_session_rejected')
            self.start_request='voice-start-'+str(time.monotonic_ns())
            self.start_ack=asyncio.get_running_loop().create_future()
            self.send('audio/start',{'requestId':self.start_request})
            ack=await asyncio.wait_for(self.start_ack,4)
            if not ack.get('ok'):raise RuntimeError('device_audio_start_rejected')
            self.capture_epoch=ack.get('captureEpoch')
            self.running=True;self.metrics['sessions']+=1
            self.send('audio/play_begin',{'epoch':self.epoch})
            self.send('state/voice',{'state':'working','statusText':'语音已接通，长按 KEY3 结束'})
            await client.send({'type':'speech_text_buffer.commit','text':'你好，我是你的桌面小狗。你想聊什么？'})
            tasks=[asyncio.create_task(self.upload(client)),asyncio.create_task(self.cloud_events(client))]
            done,_=await asyncio.wait(tasks,timeout=15*60,return_when=asyncio.FIRST_COMPLETED)
            for task in done:task.result()
        except asyncio.CancelledError:raise
        except Exception as error:
            # Exception details may contain external headers or service text.
            # Only a type is emitted, never a raw request or credential.
            print('Voice session stopped:',type(error).__name__,flush=True)
            self.last_voice_error=type(error).__name__
        finally:
            self.start_ack=None;self.start_request=None
            self.running=False
            if self.input_action_task:tasks.append(self.input_action_task)
            for task in tasks:task.cancel()
            for task in tasks:
                with contextlib.suppress(BaseException):await task
            await self.stop_voice()
            if self.last_voice_error:
                with contextlib.suppress(Exception):self.send('state/voice',{'state':'error','statusText':'语音未能连接，请检查电脑控制台'})
    async def dictate(self):
        sink=SystemDictation();self.dictation=sink;self.last_voice_error=None
        upload=None
        try:
            self.dictation_status='preparing'
            await sink.prepare()
            await sink.open_audio()
            # Correlate the firmware ACK before accepting PCM from this session.
            self.start_request='dictation-start-'+str(time.monotonic_ns())
            self.start_ack=asyncio.get_running_loop().create_future()
            self.send('audio/start',{'requestId':self.start_request})
            ack=await asyncio.wait_for(self.start_ack,4)
            if not ack.get('ok'):raise DictationError('device_audio_start_rejected')
            self.capture_epoch=ack.get('captureEpoch');self.running=True
            self.metrics['sessions']+=1
            async def pump():
                while self.running:
                    pcm=await asyncio.wait_for(self.mic.get(),3)
                    await sink.write(pcm);self.metrics['mic_frames']+=1
            upload=asyncio.create_task(pump())
            self.send('state/voice',{'state':'working','statusText':'系统听写：向当前输入框输入'})
            await sink.start();self.dictation_status='listening'
            # macOS ends Dictation on silence too. Track its standard menu state,
            # then release the ESP32 mic rather than leave an idle recording open.
            seen_active=False;start=time.monotonic()
            while time.monotonic()-start<180:
                await asyncio.sleep(.8)
                if upload.done():upload.result();break
                active=await sink.active();seen_active=seen_active or active
                if seen_active and not active:break
                if not seen_active and time.monotonic()-start>8:raise DictationError('dictation_not_started')
        except asyncio.CancelledError:raise
        except Exception as error:
            self.last_voice_error=str(error) if isinstance(error,DictationError) else type(error).__name__
            print('System dictation stopped:',self.last_voice_error,'target:',getattr(sink,'bundle','unknown'),flush=True)
        finally:
            self.running=False;self.start_ack=None;self.start_request=None
            with contextlib.suppress(Exception):self.send('audio/stop',{})
            if upload:
                upload.cancel()
                with contextlib.suppress(BaseException):await upload
            with contextlib.suppress(Exception):await sink.close()
            self.dictation=None
            await self.stop_voice()
            self.dictation_status='error' if self.last_voice_error else 'idle'
            messages={'install_blackhole_2ch':'请在电脑安装麦克风桥接驱动',
                      'audio_helper_missing':'请在电脑编译音频桥接',
                      'dictation_menu_missing':'请先选中 Agent 输入框',
                      'focus_agent_input_first':'请先选中 Agent 输入框',
                      'dictation_already_active':'系统听写已在使用中'}
            status=messages.get(self.last_voice_error,'听写失败，请查看电脑控制台') if self.last_voice_error else '听写已结束，文字已输入'
            with contextlib.suppress(Exception):self.send('state/voice',{'state':'error' if self.last_voice_error else 'idle','statusText':status})
            if self.last_voice_error:
                with contextlib.suppress(Exception):self.send('dashboard/update',{**self.dashboard,'epoch':int(time.time()),'noticeId':'dictation-'+str(time.monotonic_ns()),'notice':status})
    def input_state(self):
        self.send('input/voice-state',{'active':self.running,'available':self.capture_running})
    async def microphone_link(self):
        last_error=None
        while not self.finished.is_set():
            while not self.device_ready and not self.finished.is_set():await asyncio.sleep(.05)
            if self.finished.is_set():return
            route=DoubaoMicrophone()
            try:
                from voice_inputs import load
                if load()['provider']!='doubao':raise DictationError('voice_adapter_needs_local_verification')
                self.dictation_status='connecting_microphone'
                await route.attach()
                ack=await self.request('audio/start',{'codec':'ima-adpcm' if self.transport_kind=='Bluetooth LE' else 'pcm_s16le'})
                if not ack.get('ok'):raise DictationError('device_audio_start_rejected')
                self.capture_epoch=ack.get('captureEpoch');self.microphone=route
                self.capture_running=True;self.last_voice_error=None
                self.dictation_status='ready';last_error=None;self.input_state()
                while not self.finished.is_set():
                    pcm=await asyncio.wait_for(self.mic.get(),3)
                    if pcm is None:raise DictationError(self.last_voice_error or 'device_audio_error')
                    if route.key.returncode is not None:raise DictationError('fn_bridge_stopped')
                    await route.write(pcm);self.metrics['mic_frames']+=1
            except asyncio.CancelledError:raise
            except Exception as error:
                self.last_voice_error=str(error) if isinstance(error,DictationError) else type(error).__name__
                self.dictation_status='error'
                if last_error!=self.last_voice_error:
                    print('Doubao ESP32 microphone:',self.last_voice_error,flush=True)
                    last_error=self.last_voice_error
            finally:
                self.running=False;self.capture_running=False;self.microphone=None;self.hardware_fn_held=False;self.voice_requested=False
                with contextlib.suppress(Exception):self.input_state()
                with contextlib.suppress(Exception):await route.detach()
                with contextlib.suppress(Exception):self.send('audio/stop',{})
                self.capture_epoch=None
                while not self.mic.empty():self.mic.get_nowait()
            if not self.finished.is_set():await asyncio.sleep(2)
    async def set_fn(self,down):
        async with self.toggle_lock:
            if not self.microphone or not self.capture_running:
                self.last_voice_error='usb_microphone_not_ready';return False
            if down:self.dictation_status='preparing_input'
            try:await self.microphone.fn(down)
            except asyncio.CancelledError:
                with contextlib.suppress(Exception):await self.microphone.fn(False)
                self.running=False;self.fn_deadline=0;self.input_state();raise
            except Exception as error:
                self.last_voice_error=str(error) if isinstance(error,DictationError) else 'fn_bridge_failed'
                self.voice_requested=False;self.dictation_status='error'
                self.running=False;self.fn_deadline=0;self.input_state();return False
            self.last_voice_error=None
            self.voice_requested=down;self.running=down;self.fn_deadline=time.monotonic()+180 if down else 0
            self.dictation_status='listening' if down else 'ready'
            self.input_state()
            self.send('state/voice',{'state':'working' if down else 'idle','statusText':'豆包语音输入' if down else '豆包语音已结束'})
            return True
    def dispatch_key(self,down):
        # Preparation may launch/switch an IME. Never block the audio/event reader.
        previous=self.input_action_task;self.voice_requested=down
        if previous and not previous.done():previous.cancel()
        async def apply():
            if previous:
                with contextlib.suppress(asyncio.CancelledError,Exception):await previous
            if not self.finished.is_set():return await self.set_fn(down)
            return False
        self.input_action_task=asyncio.create_task(apply())
        return self.input_action_task
    async def toggle(self):
        if self.local_test_active:return
        if self.voice_mode=='doubao_fn':
            self.hardware_fn_held=False
            task=self.dispatch_key(not(self.running or self.voice_requested))
            try:return await task
            except asyncio.CancelledError:
                if self.finished.is_set():raise
                return False
        async with self.toggle_lock:
            if self.voice_task and not self.voice_task.done():
                self.voice_task.cancel()
                with contextlib.suppress(asyncio.CancelledError):await self.voice_task
                self.voice_task=None
            else:
                work=self.conversation() if self.voice_mode=='legacy_cloud' else self.dictate()
                self.voice_task=asyncio.create_task(work)
    async def device_events(self):
        while not self.finished.is_set():
            # Keep the newest snapshot separately from microphone/control events.
            # A busy audio queue must not discard the only quota update.
            if self.device_ready:
                with self.agent_lock:
                    updates=self.pending_agents;self.pending_agents={}
                for topic,payload in updates.items():self.apply_agent_update(topic,payload)
            try:row=self.incoming.get_nowait()
            except queue.Empty:await asyncio.sleep(.005);continue
            topic=row.get('topic');payload=row.get('payload',{})
            if not isinstance(payload,dict):continue
            if topic!='bridge/codex':self.last_device_activity=time.monotonic()
            if topic=='hello':
                # Older S3 firmware also emits an identity-free hello after
                # bind. It is a heartbeat, not a new device identity.
                if not any(k in payload for k in ('runtime','deviceModel','boardDeviceId')):continue
                if payload.get('runtime')!='esp-s3' or payload.get('deviceModel')!='Waveshare ESP32-S3-Touch-AMOLED-2.16':
                    raise RuntimeError('Unexpected device identity')
                if self.expected_id and payload.get('boardDeviceId')!=self.expected_id:raise RuntimeError('Unexpected paired device')
                features=payload.get('capabilities',{}).get('features',{})
                ready=features.get('audioFullDuplex',True) is True
                if self.device_ready and not ready:raise ConnectionError('device_restarted')
                self.device_ready=ready
                self.identity={k:payload.get(k) for k in ('runtime','deviceModel','boardDeviceId','fw')}
                if self.transport_kind=='USB' and not self.identity_pinned and self.usb_port:
                    pin_usb_identity(payload['boardDeviceId']);self.identity_pinned=True
            if not self.device_ready:continue
            request=payload.get('requestId')
            if isinstance(request,str) and request in self.requests:
                future=self.requests[request]
                if not future.done():future.set_result(payload)
            if topic=='protocol/ack' and self.start_ack and payload.get('requestId')==self.start_request:
                if not self.start_ack.done():self.start_ack.set_result(payload)
            elif topic=='input/action':
                action=payload.get('action')
                if action in ('realtime_chat','system_dictation'):
                    if self.voice_mode=='doubao_fn':
                        self.hardware_fn_held=False;self.dispatch_key(not(self.running or self.voice_requested))
                    else:await self.toggle()
                elif self.voice_mode=='doubao_fn' and action=='voice_key_down':
                    if not self.hardware_fn_held and not self.running and not self.voice_requested:
                        self.hardware_fn_held=True;self.dispatch_key(True)
                elif self.voice_mode=='doubao_fn' and action=='voice_key_up':
                    held=self.hardware_fn_held;self.hardware_fn_held=False
                    if held:self.dispatch_key(False)
            elif topic=='audio/chunk' and (self.running or self.capture_running):
                if payload.get('captureEpoch')!=self.capture_epoch:continue
                pcm=decode_audio(payload)
                for offset in range(0,len(pcm),640):
                    frame=pcm[offset:offset+640]
                    try:self.mic.put_nowait(frame)
                    except asyncio.QueueFull:
                        self.metrics['mic_overruns']+=1
                        self.mic.get_nowait();self.mic.put_nowait(frame)
                        if self.metrics['mic_overruns']>10:raise RuntimeError('Microphone transport stalled')
            elif topic=='audio/error':
                reason=payload.get('reason','unknown')
                allowed={'host_timeout','aec_prepare','aec_processing','microphone_read','speaker_write','capture_transport_stalled','dsp_input_overflow'}
                reason=reason if reason in allowed else 'unknown'
                self.last_device_audio_error=reason
                if self.capture_running:
                    self.last_voice_error='device_'+reason
                    with contextlib.suppress(asyncio.QueueFull):self.mic.put_nowait(None)
                    continue
                if not self.running:continue
                self.last_voice_error='device_'+reason
                print('Device audio stopped:',reason,flush=True)
                if self.voice_task and not self.voice_task.done():
                    self.voice_task.cancel()
                    with contextlib.suppress(asyncio.CancelledError):await self.voice_task
                    self.voice_task=None
            elif topic=='bridge/codex':
                message=payload
                self.apply_agent_update(message['topic'],message['payload'])
    async def output_loop(self):
        due=time.monotonic();keepalive=0;bind=0
        while not self.finished.is_set():
            now=time.monotonic()
            if not self.device_ready and now-self.started>10:raise TimeoutError('device_identity_timeout')
            if self.device_ready and now-self.last_device_activity>10:raise TimeoutError('device_heartbeat_timeout')
            if self.device_ready and now>=bind:
                self.send('bind',{'desktopDeviceId':'hachimodock-s3-local-bridge','transport':self.transport_kind});bind=now+1
            if (self.running or self.capture_running) and now>=keepalive:
                self.send('audio/keepalive',{});keepalive=now+.4
            if self.voice_mode=='doubao_fn' and self.running and self.fn_deadline and now>=self.fn_deadline:
                self.hardware_fn_held=False;await self.set_fn(False)
            if self.running and self.playback and now>=due:
                epoch,pcm=self.playback.popleft()
                if epoch==self.epoch:
                    self.send('audio/play_chunk',{'epoch':epoch,'data':base64.b64encode(pcm).decode()})
                    self.metrics['play_frames']+=1
                due=max(due+.02,now-.02)
            elif not self.playback:due=now
            await asyncio.sleep(.002)
    def apply_agent_update(self,topic,payload):
        if topic=='agents/status':self.agent_catalog_status=payload;return
        if topic=='session/current':self.sessions=payload.get('sessions',[])
        if topic=='dashboard/update':self.dashboard=payload
        self.send(topic,payload);self.metrics['agent_updates']+=1
    def accept_agent_update(self,message):
        topic=message.get('topic');payload=message.get('payload')
        if topic not in ('state/codex','session/current','dashboard/update','agents/status') or not isinstance(payload,dict):return
        with self.agent_lock:
            self.pending_agents[topic]=payload
            if topic=='dashboard/update':self.last_agent_dashboard=time.monotonic()
    def start_codex(self):
        with self.collector_process_lock:
            self._stop_collector()
            if self.finished.is_set():return
            self.child=subprocess.Popen(['node',str(Path(__file__).with_name('agent-monitor.cjs'))],
                                        stdout=subprocess.PIPE,text=True,bufsize=1)
            child=self.child;self.last_agent_dashboard=time.monotonic()
        def read():
            try:
                for line in child.stdout:
                    try:message=json.loads(line)
                    except ValueError:continue
                    if self.child is child:self.accept_agent_update(message)
            finally:child.stdout.close()
        threading.Thread(target=read,daemon=True).start()
    def _stop_collector(self):
        if self.child:
            self.child.terminate()
            with contextlib.suppress(subprocess.TimeoutExpired):self.child.wait(timeout=3)
            if self.child.poll() is None:self.child.kill();self.child.wait()
            self.child=None
    def stop_collector(self):
        with self.collector_process_lock:self._stop_collector()
    def monitor_needs_restart(self,now=None):
        now=time.monotonic() if now is None else now
        return not self.child or self.child.poll() is not None or now-self.last_agent_dashboard>20
    async def monitor_loop(self):
        while not self.finished.is_set():
            await asyncio.sleep(1)
            if self.monitor_needs_restart():
                self.metrics['monitor_restarts']+=1
                try:await asyncio.to_thread(self.start_codex)
                except OSError:
                    print('Agent collector unavailable; retrying without restarting USB.',flush=True)
                    await asyncio.sleep(5)
    async def watch_usb(self):
        while not self.finished.is_set():
            await asyncio.sleep(1)
            port=resolve_serial_port(self.usb_port)
            if Path(port).exists() and await asyncio.to_thread(probe_usb,port,self.identity.get('boardDeviceId')):
                print('USB handshake verified; releasing Bluetooth.',flush=True)
                self.finished.set();return
    async def run(self,duration=None):
        threading.Thread(target=self.reader,daemon=True).start()
        self.start_codex()
        tasks=[asyncio.create_task(self.device_events()),asyncio.create_task(self.output_loop()),asyncio.create_task(self.monitor_loop())]
        if self.voice_mode=='doubao_fn' and self.transport_kind in ('USB','Bluetooth LE'):
            self.microphone_task=asyncio.create_task(self.microphone_link());tasks.append(self.microphone_task)
        if self.transport_kind=='Bluetooth LE' and self.auto_transport and self.usb_port:
            tasks.append(asyncio.create_task(self.watch_usb()))
        try:
            print('Agent Desk bridge ready. ESP32 mic over '+self.transport_kind+' + Doubao Fn voice input; Ctrl+C stops.',flush=True)
            done,_=await asyncio.wait(tasks,timeout=duration,return_when=asyncio.FIRST_COMPLETED)
            for task in done:task.result()
        finally:
            self.finished.set()
            self.device_ready=False
            for future in self.requests.values():
                if not future.done():future.set_exception(ConnectionError('device_disconnected'))
            if self.voice_task:
                self.voice_task.cancel()
                with contextlib.suppress(BaseException):await self.voice_task
            if self.input_action_task:tasks.append(self.input_action_task)
            for task in tasks:task.cancel()
            for task in tasks:
                with contextlib.suppress(BaseException):await task
            await asyncio.to_thread(self.stop_collector)
            self.port.close()
            print('Bridge stopped. Counts:',json.dumps(self.metrics),flush=True)

class USBPreferred(ConnectionError):pass

async def connect_ble(pair,usb_port,prefer_usb,shutdown):
    cancel=threading.Event()
    pending=asyncio.create_task(asyncio.to_thread(BlePort,pair,timeout=20 if pair.get('peripheral') else 92,cancel=cancel))
    try:
        while not pending.done():
            if shutdown.is_set():cancel.set();raise ConnectionError('shutdown')
            port=resolve_serial_port(usb_port)
            if prefer_usb and Path(port).exists() and await asyncio.to_thread(probe_usb,port,pair['boardDeviceId']):
                cancel.set()
                with contextlib.suppress(Exception):
                    candidate=await pending;await asyncio.to_thread(candidate.close)
                raise USBPreferred('usb_ready')
            await asyncio.sleep(.3)
        return await pending
    finally:
        if not pending.done():
            cancel.set()
            with contextlib.suppress(Exception):
                candidate=await pending;await asyncio.to_thread(candidate.close)

async def serve(args):
    from local_control import LocalControl
    from lan_transport import LanPort
    import serial
    shutdown=threading.Event();controller=LocalControl(port=getattr(args,'control_port',21347));bridge=None;usb_retry_after=0
    def stop(*_):
        shutdown.set()
        if bridge:bridge.finished.set()
    signal.signal(signal.SIGTERM,stop);signal.signal(signal.SIGINT,stop)
    server=await controller.start() if args.service else None
    async def follow_parent():
        while not shutdown.is_set():
            await asyncio.sleep(1)
            if os.getppid()!=args.parent_pid:stop();return
    parent_task=asyncio.create_task(follow_parent()) if getattr(args,'parent_pid',None) else None
    try:
        while not shutdown.is_set():
            kind=None;reconnect_delay=2
            try:
                config=json.loads(args.config.read_text()) if args.config.exists() else {}
                port=None;kind=None;expected_id=None;reconnect_delay=2
                paired=load_pair()
                if args.transport!='ble' and time.monotonic()>=usb_retry_after:
                    try:
                        port=USBSerial(port=None,baudrate=115200,timeout=.05,write_timeout=2,exclusive=True)
                        port.dtr=False;port.rts=False;port.port=resolve_serial_port(args.port);port.open();kind='USB'
                        expected_id=paired.get('boardDeviceId') if paired else None
                    except (serial.SerialException,OSError):port=None
                if port is None and args.transport!='usb' and paired:
                    controller.transport='Bluetooth LE'
                    try:
                        port=await connect_ble(paired,args.port,args.transport=='auto',shutdown)
                        kind='Bluetooth LE';expected_id=paired['boardDeviceId']
                    except USBPreferred:raise
                    except (ConnectionError,OSError):
                        if args.transport=='ble':raise
                if port is None and args.transport=='auto':
                    pair=controller.pairing()
                    if pair:
                        port=await asyncio.to_thread(LanPort,pair['address'],base64.b64decode(pair['pairKey'],validate=True));kind='Wi-Fi';expected_id=pair.get('boardDeviceId')
                if port is None:raise ConnectionError('device_unavailable')
                bridge=VoiceBridge(port,config,expected_id,kind,args.port,args.transport=='auto');controller.bridge=bridge;controller.transport=kind
                await bridge.run(args.duration)
                if kind=='Bluetooth LE':reconnect_delay=.1
            except USBPreferred:
                usb_retry_after=0;reconnect_delay=.1
            except Exception as error:
                print('Connection waiting:',type(error).__name__,flush=True)
                if kind=='USB':usb_retry_after=time.monotonic()+5
                if not args.service:raise
            finally:
                controller.bridge=None;bridge=None
            if not args.service:break
            for _ in range(max(1,int(reconnect_delay*10))):
                if shutdown.is_set():break
                await asyncio.sleep(.1)
    finally:
        if parent_task:
            parent_task.cancel()
            with contextlib.suppress(asyncio.CancelledError):await parent_task
        if server:server.close();await server.wait_closed()
        controller.remove_state()

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port',required=True)
    parser.add_argument('--config',type=Path,default=DEFAULT_CONFIG)
    parser.add_argument('--duration',type=float)
    parser.add_argument('--service',action='store_true')
    parser.add_argument('--parent-pid',type=int,help='Exit when the owning menu bar app exits')
    parser.add_argument('--control-port',type=int,default=21347,help=argparse.SUPPRESS)
    parser.add_argument('--transport',choices=['auto','usb','ble'],default='auto')
    args=parser.parse_args()
    try:asyncio.run(serve(args))
    except KeyboardInterrupt:pass

if __name__=='__main__':main()
