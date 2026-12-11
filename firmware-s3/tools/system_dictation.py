"""ESP32 PCM -> dedicated CoreAudio loopback -> macOS system Dictation.

Input audio stays in bounded memory. The OS inserts text in the focused editor;
this bridge never reads draft text, pastes clipboard contents, or presses Return.
"""
import asyncio,audioop,contextlib,json,sys
from pathlib import Path

ROOT=Path(__file__).resolve().parent
HELPER=ROOT.parent/'build/host-tools/agent-audio-pipe'
SCRIPT=ROOT/'macos/dictation.applescript'
DOMAIN='com.apple.speech.recognition.AppleSpeechRecognition.prefs'
MIC_KEY='DictationIMMicrophoneIdentifier'

class DictationError(RuntimeError):pass

async def command(*args,timeout=8):
    proc=await asyncio.create_subprocess_exec(*map(str,args),stdout=asyncio.subprocess.PIPE,stderr=asyncio.subprocess.PIPE)
    try:
        out,err=await asyncio.wait_for(proc.communicate(),timeout)
    except BaseException:
        if proc.returncode is None:
            proc.kill();await proc.wait()
        raise
    if proc.returncode:
        # Known error code only; never copy arbitrary app/process output to logs.
        code='command_failed'
        for marker in ('dictation_menu_missing','focus_agent_input_first','dictation_already_active','speech_provider_not_installed','speech_provider_launch_failed','input_source_enable_failed','input_source_selection_failed','input_source_unavailable','input_source_inspection_failed'):
            if marker.encode() in err:code=marker
        raise DictationError(code)
    return out.decode().strip()

class SystemDictation:
    def __init__(self):
        self.process=None;self.pid=None;self.target=None;self.previous_input=None
        self.previous_mic=None;self.pref_changed=False;self.input_changed=False
        self.resampler=None;self.started=False;self.was_active=False
    async def menu(self,operation):
        args=['/usr/bin/osascript',SCRIPT,operation]
        if self.pid is not None:args.append(self.pid)
        return await command(*args)
    async def prepare(self):
        if sys.platform!='darwin':raise DictationError('macos_required')
        if not HELPER.is_file():raise DictationError('audio_helper_missing')
        rows=json.loads(await command(HELPER,'devices'))
        target=next((x for x in rows if x['name']=='BlackHole 2ch' and x['inputs']==2 and x['outputs']==2),None)
        if not target:raise DictationError('install_blackhole_2ch')
        self.target=target['uid']
        self.previous_input=next((x['uid'] for x in rows if x['defaultInput']),None)
        if await self.active():raise DictationError('dictation_already_active')
        state,bundle,pid,role=(await self.menu('probe')).split('\t')
        self.bundle=bundle
        if state=='unavailable':raise DictationError('dictation_menu_missing')
        if state=='active':raise DictationError('dictation_already_active')
        self.pid=int(pid)
        # Do not grab focus. The user selects the intended agent's input first.
        self.bundle=bundle
        try:self.previous_mic=await command('/usr/bin/defaults','read',DOMAIN,MIC_KEY)
        except DictationError:self.previous_mic=None
    async def open_audio(self):
        # Dictation has its own microphone preference, as well as the default input.
        self.pref_changed=True
        await command('/usr/bin/defaults','write',DOMAIN,MIC_KEY,'-string',self.target)
        self.input_changed=True
        await command(HELPER,'select-input',self.target)
        self.process=await asyncio.create_subprocess_exec(str(HELPER),'stream',self.target,stdin=asyncio.subprocess.PIPE,stdout=asyncio.subprocess.PIPE,stderr=asyncio.subprocess.DEVNULL)
        ready=await asyncio.wait_for(self.process.stdout.readline(),5)
        if not ready or not json.loads(ready).get('ready'):raise DictationError('audio_loopback_failed')
    async def start(self):
        self.started=True
        await self.menu('start')
    async def write(self,pcm):
        if len(pcm)!=640:raise DictationError('invalid_pcm_frame')
        if not self.process or self.process.returncode is not None:raise DictationError('audio_loopback_stopped')
        up,self.resampler=audioop.ratecv(pcm,2,1,16000,48000,self.resampler)
        self.process.stdin.write(audioop.tostereo(up,2,1,1))
        await asyncio.wait_for(self.process.stdin.drain(),1)
    async def active(self):
        if self.process and self.process.returncode is not None:raise DictationError('audio_loopback_stopped')
        clients=json.loads(await command(HELPER,'input-clients'))
        native=[x for x in clients if x.get('bundle')=='com.apple.inputmethod.ironwood']
        if native and not any(self.target in x.get('inputUIDs',[]) for x in native):
            raise DictationError('wrong_dictation_microphone')
        active=bool(native)
        self.was_active=self.was_active or active
        return active
    async def close(self):
        if self.started:
            with contextlib.suppress(Exception):
                if await self.active():
                    result=await self.menu('stop')
                    if result=='already_stopped':await self.menu('finish')
            self.started=False
            await asyncio.sleep(.25)  # allow final text to commit before removing input
        if self.process:
            if self.process.stdin:self.process.stdin.close()
            try:await asyncio.wait_for(self.process.wait(),2)
            except asyncio.TimeoutError:
                self.process.kill();await self.process.wait()
            self.process=None
        # Restore only settings still owned by this session; preserve user changes.
        if self.input_changed and self.previous_input:
            with contextlib.suppress(Exception):
                rows=json.loads(await command(HELPER,'devices'))
                current=next((x['uid'] for x in rows if x['defaultInput']),None)
                if current==self.target and any(x['uid']==self.previous_input for x in rows):await command(HELPER,'select-input',self.previous_input)
        if self.pref_changed:
            with contextlib.suppress(Exception):
                current=await command('/usr/bin/defaults','read',DOMAIN,MIC_KEY)
                if current==self.target:
                    if self.previous_mic is None:await command('/usr/bin/defaults','delete',DOMAIN,MIC_KEY)
                    else:await command('/usr/bin/defaults','write',DOMAIN,MIC_KEY,'-string',self.previous_mic)
        self.input_changed=False;self.pref_changed=False
