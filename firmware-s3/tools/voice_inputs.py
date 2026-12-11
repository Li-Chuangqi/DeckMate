"""Read actual input sources and IME shortcut/recording metadata, never input text."""
import asyncio,json
from pathlib import Path
from doubao_input import settings,private_json
from system_dictation import command,DictationError,HELPER
ROOT=Path(__file__).resolve().parent
CATALOG_FILE=ROOT/'voice-inputs.json'
CATALOG=json.loads(CATALOG_FILE.read_text())
INPUTS=ROOT.parent/'build/host-tools/agent-input-methods'
CONFIG=Path.home()/'.config/hachimodock-s3/voice-input.json'
MASK=(1<<17)|(1<<18)|(1<<19)|(1<<20)|(1<<23)
FUNCTIONS={122,120,99,118,96,97,98,100,101,109,103,111,105,107,113,106,64,79,80,90}
def shortcut(value):
 code=value.get('asrLongPressShortcutKeyCode');flags=value.get('asrLongPressShortcutModifierFlags')
 if type(code)is not int or not 0<=code<=127 or type(flags)is not int:raise DictationError('voice_shortcut_unavailable')
 flags &= 0xffff0000
 if flags & ~MASK or not(flags or code in FUNCTIONS):raise DictationError('voice_shortcut_unsupported')
 return {'keyCode':code,'flags':flags,'display':str(value.get('asrLongPressShortcutKeyDisplay')or '已读取快捷键')[:60],'mode':'hold','source':'应用实际设置'}
def load():
 try:
  value=json.loads(CONFIG.read_text());provider=value.get('provider','doubao')
  if provider not in {a['id']for a in CATALOG}:raise ValueError('unknown_provider')
  return {'provider':provider}
 except FileNotFoundError:return {'provider':'doubao'}
async def inspect():
 data=json.loads(await command(INPUTS,'inspect',CATALOG_FILE))
 clients=json.loads(await command(HELPER,'input-clients'))
 for item in data['providers']:
  item['recording']=any(c.get('bundle')in item['bundles']for c in clients)
  item['microphoneMatches']=any(c.get('bundle')in item['bundles']and'BlackHole2ch_UID'in c.get('inputUIDs',[])for c in clients)
  item['shortcut']=None;item['voiceEnabled']=None;item['adapterReady']=item['id']=='doubao'
  if item['installed']and item['id']=='doubao':
   try:
    value=await settings();item['shortcut']=shortcut(value)
    item['voiceEnabled']=bool(value.get('isGloableASRShortcutEnable'))and bool(value.get('isStartASRShortcutEnable'))
    item['microphoneSelected']=value.get('selectedMicrophoneId')=='BlackHole2ch_UID'
   except DictationError as error:item['inspectionError']=str(error)
  if item['installed']and not item['adapterReady']:item['inspectionError']='voice_adapter_needs_local_verification'
 data['selectedProvider']=load()['provider'];return data
async def prepare(provider):
 if provider not in {a['id']for a in CATALOG}:raise DictationError('unknown_voice_provider')
 if provider!='doubao':raise DictationError('voice_adapter_needs_local_verification')
 return json.loads(await command(INPUTS,'prepare',CATALOG_FILE,provider))
async def select(provider):
 if provider not in {a['id']for a in CATALOG}:raise DictationError('unknown_voice_provider')
 data=await inspect();item=next(a for a in data['providers']if a['id']==provider)
 if not item['installed']:raise DictationError('speech_provider_not_installed')
 if not item['adapterReady']:raise DictationError('voice_adapter_needs_local_verification')
 private_json(CONFIG,{'provider':provider});return {'ok':True,'provider':provider}
