"""USB/Bluetooth-scoped ESP32 microphone selection and observed IME shortcut.

The PCM path stays local and ready while the ESP32 is linked, like an external mic.
The input source is prepared on key press; Doubao's current shortcut controls recognition/insertion. No text is read,
pasted or submitted, and macOS default input/output devices are not changed.
"""
import asyncio,contextlib,json,os,time
from pathlib import Path
from system_dictation import SystemDictation,DictationError,command,HELPER

ROOT=Path(__file__).resolve().parent
SETTINGS=ROOT.parent/'build/host-tools/agent-doubao-settings'
KEY=ROOT.parent/'build/host-tools/agent-voice-key'
STATE=Path.home()/'.config/hachimodock-s3'
JOURNAL=STATE/'doubao-usb-microphone.json'
START_TIMEOUT=3
COLD_SETTLE=.8
COLD_FIRST_TIMEOUT=1.2
FN={'asrLongPressShortcutKeyCode':63,'asrLongPressShortcutModifierFlags':8388608,
    'asrLongPressShortcutKeyDisplay':'Fn','isGloableASRShortcutEnable':True,
    'isStartASRShortcutEnable':True}

def private_json(path,value):
    path.parent.mkdir(parents=True,exist_ok=True,mode=0o700)
    tmp=path.with_suffix('.tmp');fd=os.open(tmp,os.O_WRONLY|os.O_CREAT|os.O_TRUNC,0o600)
    os.fchmod(fd,0o600)
    with os.fdopen(fd,'w') as f:json.dump(value,f,ensure_ascii=False);f.write('\n')
    tmp.replace(path)

async def settings(patch=None,expect=None):
    if patch is None:return json.loads(await command(SETTINGS,'inspect'))['settings']
    p=await asyncio.create_subprocess_exec(str(SETTINGS),'patch',stdin=asyncio.subprocess.PIPE,stdout=asyncio.subprocess.PIPE,stderr=asyncio.subprocess.PIPE)
    try:out,err=await asyncio.wait_for(p.communicate(json.dumps({'patch':patch,'expect':expect or {}}).encode()),8)
    except BaseException:
        if p.returncode is None:p.kill();await p.wait()
        raise
    if p.returncode:raise DictationError('doubao_settings_update_failed')
    return json.loads(out)['settings']

class DoubaoMicrophone(SystemDictation):
    def __init__(self):
        super().__init__();self.key=None;self.attached=False;self.held=False
        self.previous=None;self.selected=False;self.key_lock=asyncio.Lock()
        self.shortcut=None;self.recording_confirmed=False;self.preparation=None
    async def attach(self):
        if self.attached:return
        if not SETTINGS.is_file() or not KEY.is_file():raise DictationError('doubao_helper_missing')
        rows=json.loads(await command(HELPER,'devices'))
        target=next((x for x in rows if x['name']=='BlackHole 2ch' and x['inputs']==2 and x['outputs']==2),None)
        if not target:raise DictationError('install_blackhole_2ch')
        if not json.loads(await command(KEY,'status')).get('eventAccess'):raise DictationError('accessibility_required')
        self.target=target['uid'];old=await settings();self.previous=old['selectedMicrophoneId']
        try:
            saved=json.loads(JOURNAL.read_text())
            if saved.get('target')==self.target and self.previous==self.target:self.previous=saved['previous']
        except (OSError,ValueError,KeyError):pass
        backup=STATE/'doubao-before-fn.json'
        if not backup.exists():private_json(backup,old)
        private_json(JOURNAL,{'target':self.target,'previous':self.previous,'attachedAt':int(time.time())})
        self.selected=True
        await settings({'selectedMicrophoneId':self.target},{'selectedMicrophoneId':old['selectedMicrophoneId']})
        self.process=await asyncio.create_subprocess_exec(str(HELPER),'stream',self.target,stdin=asyncio.subprocess.PIPE,stdout=asyncio.subprocess.PIPE,stderr=asyncio.subprocess.DEVNULL)
        if not json.loads(await asyncio.wait_for(self.process.stdout.readline(),5)).get('ready'):raise DictationError('audio_loopback_failed')
        self.key=await asyncio.create_subprocess_exec(str(KEY),'serve',stdin=asyncio.subprocess.PIPE,stdout=asyncio.subprocess.PIPE,stderr=asyncio.subprocess.DEVNULL)
        if not json.loads(await asyncio.wait_for(self.key.stdout.readline(),5)).get('ready'):raise DictationError('fn_bridge_failed')
        self.attached=True
    async def key_event(self,down):
        if not self.key or self.key.returncode is not None:raise DictationError('fn_bridge_stopped')
        self.key.stdin.write(b'down\n' if down else b'up\n');await self.key.stdin.drain()
        ack=json.loads(await asyncio.wait_for(self.key.stdout.readline(),2))
        if ack.get('held')!=down:raise DictationError('fn_bridge_failed')
        self.held=down
    async def recording(self):
        clients=json.loads(await command(HELPER,'input-clients'))
        owned=[c for c in clients if c.get('bundle')=='com.bytedance.inputmethod.doubaoime']
        if owned and not any(self.target in c.get('inputUIDs',[]) for c in owned):raise DictationError('wrong_voice_microphone')
        return bool(owned)
    async def prepare_voice(self):
        from voice_inputs import prepare,shortcut
        self.preparation=await prepare('doubao')
        old=await settings();patch={}
        for name in ('isGloableASRShortcutEnable','isStartASRShortcutEnable'):
            if old.get(name) is not True:patch[name]=True
        if old['selectedMicrophoneId']!=self.target:
            self.previous=old['selectedMicrophoneId']
            private_json(JOURNAL,{'target':self.target,'previous':self.previous,'attachedAt':int(time.time())})
            patch['selectedMicrophoneId']=self.target
        if patch:
            backup=STATE/'doubao-before-auto-voice.json'
            if not backup.exists():private_json(backup,old)
            old=await settings(patch,{name:old[name] for name in patch})
        binding=shortcut(old)
        self.key.stdin.write((json.dumps({'op':'configure','keyCode':binding['keyCode'],'flags':binding['flags']})+'\n').encode());await self.key.stdin.drain()
        ack=json.loads(await asyncio.wait_for(self.key.stdout.readline(),2))
        if not ack.get('configured'):raise DictationError('voice_shortcut_unsupported')
        self.shortcut=binding
    async def fn(self,down):
        async with self.key_lock:
            if not self.key or self.key.returncode is not None:raise DictationError('fn_bridge_stopped')
            if down==self.held:return
            if not down:
                await asyncio.sleep(.08);await self.key_event(False);self.recording_confirmed=False;return
            try:
                await self.prepare_voice()
                if await self.recording():raise DictationError('voice_already_active')
                cold=bool(self.preparation and self.preparation.get('launched'))
                if cold:await asyncio.sleep(COLD_SETTLE)
                for attempt in range(2 if cold else 1):
                    await self.key_event(True)
                    end=time.monotonic()+(COLD_FIRST_TIMEOUT if cold and attempt==0 else START_TIMEOUT)
                    while time.monotonic()<end:
                        if await self.recording():self.recording_confirmed=True;return
                        await asyncio.sleep(.1)
                    await self.key_event(False)
                    if cold and attempt==0:await asyncio.sleep(.25)
                raise DictationError('voice_not_started')
            except BaseException:
                if self.held:
                    with contextlib.suppress(Exception):await self.key_event(False)
                self.recording_confirmed=False;raise
    async def detach(self):
        # Release the synthetic modifier before closing its audio input.
        if self.key:
            with contextlib.suppress(Exception):await self.fn(False)
            self.key.stdin.close()
            try:await asyncio.wait_for(self.key.wait(),2)
            except asyncio.TimeoutError:self.key.terminate();await self.key.wait()
            self.key=None
        if self.process:
            if self.process.stdin:self.process.stdin.close()
            try:await asyncio.wait_for(self.process.wait(),2)
            except asyncio.TimeoutError:self.process.kill();await self.process.wait()
            self.process=None
        if self.selected:
            try:
                current=await settings()
                if current['selectedMicrophoneId']==self.target:
                    await settings({'selectedMicrophoneId':self.previous},{'selectedMicrophoneId':self.target})
                with contextlib.suppress(FileNotFoundError):JOURNAL.unlink()
            except Exception:
                # Keep recovery data if restoration could not be confirmed.
                raise DictationError('doubao_microphone_restore_pending')
        self.attached=False;self.selected=False;self.held=False
