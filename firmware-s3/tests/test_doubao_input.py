import asyncio,base64,contextlib,json,sys,tempfile,unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from voice_bridge import VoiceBridge
from doubao_input import DoubaoMicrophone,FN

class Port:
 def __init__(self):self.sent=[]
 def write(self,data):self.sent.append(json.loads(data));return len(data)
class Route:
 def __init__(self):self.key=SimpleNamespace(returncode=None);self.keys=[];self.frames=[];self.closed=False;self.held=False
 async def attach(self):pass
 async def write(self,data):self.frames.append(data)
 async def fn(self,down):self.keys.append(down);self.held=down
 async def detach(self):
  if self.held:await self.fn(False)
  self.closed=True
HELLO={'runtime':'esp-s3','deviceModel':'Waveshare ESP32-S3-Touch-AMOLED-2.16','boardDeviceId':'test-s3'}
class FnBridgeTests(unittest.IsolatedAsyncioTestCase):
 async def asyncSetUp(self):
  self.port=Port();self.b=VoiceBridge(self.port,{})
  self.patch=patch('voice_bridge.DoubaoMicrophone',Route);self.patch.start()
  self.events=asyncio.create_task(self.b.device_events());self.push('hello',HELLO);await asyncio.sleep(.01)
  self.capture=asyncio.create_task(self.b.microphone_link());await asyncio.sleep(.01)
  request=next(x['payload']['requestId'] for x in self.port.sent if x['topic']=='audio/start')
  self.push('protocol/ack',{'ok':True,'requestId':request,'captureEpoch':12});await asyncio.sleep(.02)
  self.route=self.b.microphone
 def push(self,topic,payload):self.b.incoming.put_nowait({'topic':topic,'payload':payload})
 async def asyncTearDown(self):
  self.b.finished.set();self.capture.cancel();self.events.cancel()
  for t in (self.capture,self.events):
   with contextlib.suppress(asyncio.CancelledError):await t
  self.patch.stop()
 async def test_connect_opens_microphone_but_does_not_press_fn(self):
  self.assertEqual(self.b.voice_mode,'doubao_fn');self.assertTrue(self.b.capture_running);self.assertFalse(self.b.running)
  self.assertEqual(self.route.keys,[])
  self.assertIn({'topic':'input/voice-state','payload':{'active':False,'available':True}},self.port.sent)
 async def test_screen_button_toggles_fn_without_closing_usb_mic(self):
  await self.b.toggle();self.assertTrue(self.b.running)
  await self.b.toggle();self.assertFalse(self.b.running);self.assertTrue(self.b.capture_running)
  self.assertEqual(self.route.keys,[True,False])
  self.assertFalse(any(x['topic']=='audio/stop' for x in self.port.sent))
 async def test_physical_press_release_and_duplicate_down(self):
  self.push('input/action',{'action':'voice_key_down'});await asyncio.sleep(.01)
  self.push('input/action',{'action':'voice_key_down'});await asyncio.sleep(.01)
  self.push('input/action',{'action':'voice_key_up'});await asyncio.sleep(.02)
  self.assertEqual(self.route.keys,[True,False]);self.assertFalse(self.b.running)
 async def test_unowned_release_does_not_end_screen_started_voice(self):
  await self.b.toggle()
  self.push('input/action',{'action':'voice_key_up'});await asyncio.sleep(.01)
  self.assertTrue(self.b.running);self.assertEqual(self.route.keys,[True])
 async def test_pcm_epoch_and_updates_are_independent_of_fn(self):
  pcm=base64.b64encode(bytes(640)).decode()
  self.push('audio/chunk',{'captureEpoch':11,'data':pcm});self.push('audio/chunk',{'captureEpoch':12,'data':pcm})
  msg={'topic':'session/current','payload':{'sessions':[]}}
  self.push('bridge/codex',msg);await asyncio.sleep(.03)
  self.assertEqual(self.route.frames,[bytes(640)]);self.assertIn(msg,self.port.sent)
 async def test_disconnect_releases_held_fn_and_closes_route(self):
  await self.b.toggle();self.capture.cancel()
  with contextlib.suppress(asyncio.CancelledError):await self.capture
  self.assertEqual(self.route.keys,[True,False]);self.assertTrue(self.route.closed)
  self.assertFalse(self.b.running);self.assertFalse(self.b.capture_running)
 async def test_bluetooth_40ms_packet_reaches_existing_20ms_audio_sink(self):
  self.push('audio/chunk',{'captureEpoch':12,'codec':'ima-adpcm','predictor':0,'stepIndex':0,'data':base64.b64encode(bytes(320)).decode()})
  await asyncio.sleep(.03)
  self.assertEqual(self.route.frames,[bytes(640),bytes(640)])
  self.assertTrue(self.b.capture_running)
 async def test_key_helper_failure_cleans_up_usb_route(self):
  self.route.key.returncode=1
  pcm=base64.b64encode(bytes(640)).decode();self.push('audio/chunk',{'captureEpoch':12,'data':pcm});await asyncio.sleep(.03)
  self.assertTrue(self.route.closed);self.assertFalse(self.b.capture_running)
 async def test_fn_timeout_releases_key(self):
  await self.b.toggle();self.b.fn_deadline=1
  output=asyncio.create_task(self.b.output_loop());await asyncio.sleep(.02)
  output.cancel()
  with contextlib.suppress(asyncio.CancelledError):await output
  self.assertFalse(self.b.running);self.assertEqual(self.route.keys,[True,False])

class RestoreTests(unittest.IsolatedAsyncioTestCase):
 async def test_disconnect_restores_only_owned_ime_mic(self):
  calls=[]
  async def fake(patch=None,expect=None):
   calls.append((patch,expect))
   return {'selectedMicrophoneId':'BlackHole2ch_UID'}
  r=DoubaoMicrophone();r.selected=True;r.target='BlackHole2ch_UID';r.previous='original'
  with patch('doubao_input.settings',fake),patch('doubao_input.JOURNAL',Path('/private/tmp/missing-doubao-test-journal')):await r.detach()
  self.assertEqual(calls[-1],({'selectedMicrophoneId':'original'},{'selectedMicrophoneId':'BlackHole2ch_UID'}))
 async def test_user_changed_mic_is_preserved(self):
  calls=[]
  async def fake(patch=None,expect=None):calls.append(patch);return {'selectedMicrophoneId':'user-choice'}
  r=DoubaoMicrophone();r.selected=True;r.target='loop';r.previous='original'
  with patch('doubao_input.settings',fake),patch('doubao_input.JOURNAL',Path('/private/tmp/missing-doubao-test-journal')):await r.detach()
  self.assertEqual(calls,[None])
if __name__=='__main__':unittest.main()
