import asyncio,json,sys,tempfile,unittest,subprocess
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import AsyncMock,patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import voice_inputs
from doubao_input import DoubaoMicrophone
from system_dictation import DictationError
from voice_bridge import VoiceBridge
from test_doubao_input import Route,Port,HELLO

class CatalogTests(unittest.IsolatedAsyncioTestCase):
 def test_observed_shortcut_not_a_fixed_fn_guess(self):
  value={'asrLongPressShortcutKeyCode':61,'asrLongPressShortcutModifierFlags':1<<19,'asrLongPressShortcutKeyDisplay':'右 Option'}
  self.assertEqual(voice_inputs.shortcut(value)['keyCode'],61)
  for code,flags in [(True,1<<19),(0,0),(200,1<<19),(63,1<<28)]:
   with self.assertRaises(DictationError):voice_inputs.shortcut({**value,'asrLongPressShortcutKeyCode':code,'asrLongPressShortcutModifierFlags':flags})
 async def test_default_four_targets_do_not_confuse_wechat_chat_or_other_netease_apps(self):
  self.assertEqual([a['id']for a in voice_inputs.CATALOG],['doubao','wechat','bage','typeless'])
  self.assertNotIn('WeChat',voice_inputs.CATALOG[1]['names'])
  self.assertNotIn('com.netease.uuremote',voice_inputs.CATALOG[2]['bundles'])
 async def test_installed_current_enabled_recording_are_independent(self):
  rows={'current':{'id':'abc','name':'ABC'},'providers':[{'id':'doubao','installed':True,'current':False,'bundles':['com.bytedance.inputmethod.doubaoime']},{'id':'typeless','installed':False,'current':False,'bundles':[]}]}
  async def run(*args,**kwargs):return json.dumps(rows if args[0]==voice_inputs.INPUTS else [])
  with patch('voice_inputs.command',run),patch('voice_inputs.load',return_value={'provider':'doubao'}),patch('voice_inputs.settings',AsyncMock(return_value={'asrLongPressShortcutKeyCode':63,'asrLongPressShortcutModifierFlags':1<<23,'isStartASRShortcutEnable':False,'isGloableASRShortcutEnable':False,'selectedMicrophoneId':'other'})):
   result=await voice_inputs.inspect()
  self.assertFalse(result['providers'][0]['current']);self.assertFalse(result['providers'][0]['voiceEnabled']);self.assertFalse(result['providers'][0]['recording']);self.assertIsNone(result['providers'][1]['shortcut'])
 async def test_uninstalled_selection_never_launches_or_saves(self):
  with patch('voice_inputs.inspect',AsyncMock(return_value={'providers':[{'id':'typeless','installed':False,'adapterReady':False}]})),patch('voice_inputs.private_json')as save:
   with self.assertRaisesRegex(DictationError,'not_installed'):await voice_inputs.select('typeless')
   save.assert_not_called()
 async def test_unverified_adapter_never_guesses_a_shortcut(self):
  with self.assertRaisesRegex(DictationError,'local_verification'):await voice_inputs.prepare('typeless')

class Sink:
 def __init__(self):self.written=[]
 def write(self,data):self.written.append(json.loads(data))
 async def drain(self):pass
class RouteTests(unittest.IsolatedAsyncioTestCase):
 def route(self):
  r=DoubaoMicrophone();r.target='loop';r.key=SimpleNamespace(returncode=None,stdin=Sink(),stdout=SimpleNamespace(readline=AsyncMock(return_value=b'{"configured":true}\n')));return r
 async def test_prepare_switches_and_enables_voice_but_preserves_user_shortcut(self):
  r=self.route();value={'selectedMicrophoneId':'loop','isStartASRShortcutEnable':False,'isGloableASRShortcutEnable':False,'asrLongPressShortcutKeyCode':61,'asrLongPressShortcutModifierFlags':1<<19,'asrLongPressShortcutKeyDisplay':'右 Option'};calls=[]
  async def settings(patch=None,expect=None):
   if patch:calls.append(patch);value.update(patch)
   return value.copy()
  with patch('voice_inputs.prepare',AsyncMock(return_value={'switched':True})),patch('doubao_input.settings',settings),patch('doubao_input.private_json'),patch('doubao_input.STATE',Path('/private/tmp/no-voice-test')):await r.prepare_voice()
  self.assertEqual(calls,[{'isGloableASRShortcutEnable':True,'isStartASRShortcutEnable':True}]);self.assertEqual(r.key.stdin.written[-1]['keyCode'],61)
 async def test_existing_recording_is_not_started_again(self):
  r=self.route();r.prepare_voice=AsyncMock();r.recording=AsyncMock(return_value=True);r.key_event=AsyncMock()
  with self.assertRaisesRegex(DictationError,'already_active'):await r.fn(True)
  r.key_event.assert_not_called()
 async def test_failed_start_releases_the_owned_key(self):
  r=self.route();r.prepare_voice=AsyncMock();r.recording=AsyncMock(return_value=False);events=[]
  async def key(down):r.held=down;events.append(down)
  r.key_event=key
  with patch('doubao_input.START_TIMEOUT',0):
   with self.assertRaisesRegex(DictationError,'not_started'):await r.fn(True)
  self.assertEqual(events,[True,False]);self.assertFalse(r.held)
 async def test_cancellation_after_down_releases_the_owned_key(self):
  r=self.route();r.prepare_voice=AsyncMock();r.recording=AsyncMock(side_effect=[False,asyncio.CancelledError()]);events=[]
  async def key(down):r.held=down;events.append(down)
  r.key_event=key
  with self.assertRaises(asyncio.CancelledError):await r.fn(True)
  self.assertEqual(events,[True,False])
 async def test_cold_start_retries_only_after_an_unconfirmed_attempt(self):
  r=self.route();r.preparation={'launched':True};r.prepare_voice=AsyncMock();r.recording=AsyncMock(side_effect=[False,True]);events=[]
  async def key(down):r.held=down;events.append(down)
  r.key_event=key
  with patch('doubao_input.COLD_SETTLE',0),patch('doubao_input.COLD_FIRST_TIMEOUT',0):await r.fn(True)
  self.assertEqual(events,[True,False,True]);self.assertTrue(r.recording_confirmed)
  await r.fn(False);self.assertEqual(events[-1],False)
 async def test_other_microphone_clients_do_not_count_as_ime_recording(self):
  r=self.route()
  with patch('doubao_input.command',AsyncMock(return_value=json.dumps([{'bundle':'other','inputUIDs':['loop']}]))):self.assertFalse(await r.recording())
  with patch('doubao_input.command',AsyncMock(return_value=json.dumps([{'bundle':'com.bytedance.inputmethod.doubaoime','inputUIDs':['wrong']}]))):
   with self.assertRaisesRegex(DictationError,'wrong_voice_microphone'):await r.recording()

class AsyncInputTests(unittest.IsolatedAsyncioTestCase):
 async def test_pending_prepare_does_not_stall_audio_and_release_cancels_it(self):
  port=Port();b=VoiceBridge(port,{});r=Route();b.microphone=r;b.capture_running=True;b.capture_epoch=12;b.device_ready=True;started=asyncio.Event();keys=[]
  async def key(down):
   if down:started.set();await asyncio.sleep(10)
   keys.append(down)
  r.fn=key;events=asyncio.create_task(b.device_events())
  try:
   b.incoming.put_nowait({'topic':'input/action','payload':{'action':'voice_key_down'}});await asyncio.wait_for(started.wait(),1)
   import base64
   b.incoming.put_nowait({'topic':'audio/chunk','payload':{'captureEpoch':12,'data':base64.b64encode(bytes(640)).decode()}})
   await asyncio.sleep(.02);self.assertEqual(b.mic.qsize(),1)
   b.incoming.put_nowait({'topic':'input/action','payload':{'action':'voice_key_up'}});await asyncio.sleep(.03)
   self.assertFalse(b.running);self.assertNotIn(True,keys);self.assertFalse(b.voice_requested)
  finally:
   b.finished.set();events.cancel()
   if b.input_action_task:b.input_action_task.cancel()
   for t in [events,b.input_action_task]:
    if t:
     try:await t
     except asyncio.CancelledError:pass
 def test_key_helper_dry_run_validates_and_releases_custom_binding(self):
  helper=Path(__file__).resolve().parents[1]/'build/host-tools/agent-voice-key'
  if not helper.exists():self.skipTest('native helper not built')
  result=subprocess.run([str(helper),'serve','--dry-run'],input='{"op":"configure","keyCode":61,"flags":524288}\ndown\n{"op":"configure","keyCode":63,"flags":8388608}\nup\n',text=True,capture_output=True,timeout=3,check=True)
  rows=[json.loads(r)for r in result.stdout.splitlines()];self.assertTrue(rows[1]['configured']);self.assertTrue(rows[2]['held']);self.assertFalse(rows[3]['configured']);self.assertFalse(rows[4]['held'])
