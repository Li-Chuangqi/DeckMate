import asyncio,base64,contextlib,json,sys,unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from voice_bridge import VoiceBridge
from system_dictation import SystemDictation,DictationError

class Port:
 def __init__(self):self.sent=[]
 def write(self,data):self.sent.append(json.loads(data));return len(data)
class Sink:
 instances=[]
 def __init__(self):self.frames=[];self.closed=False;self.started=False;self.__class__.instances.append(self)
 async def prepare(self):pass
 async def open_audio(self):pass
 async def start(self):self.started=True
 async def write(self,pcm):self.frames.append(pcm)
 async def active(self):return True
 async def close(self):self.closed=True
class BadSink(Sink):
 async def prepare(self):raise DictationError('install_blackhole_2ch')
class FailingSink(Sink):
 async def write(self,pcm):raise DictationError('audio_loopback_stopped')
class SlowStartSink(Sink):
 async def start(self):await asyncio.sleep(.6);self.started=True
HELLO={'runtime':'esp-s3','deviceModel':'Waveshare ESP32-S3-Touch-AMOLED-2.16','boardDeviceId':'test-s3'}
class BridgeTests(unittest.IsolatedAsyncioTestCase):
 async def asyncSetUp(self):
  self.port=Port();self.bridge=VoiceBridge(self.port,{'voiceMode':'system_dictation'})
  self.events=asyncio.create_task(self.bridge.device_events());self.push('hello',HELLO);await asyncio.sleep(.01)
 def push(self,topic,payload):self.bridge.incoming.put_nowait({'topic':topic,'payload':payload})
 async def asyncTearDown(self):
  if self.bridge.voice_task and not self.bridge.voice_task.done():await self.bridge.toggle()
  self.bridge.finished.set();self.events.cancel()
  with contextlib.suppress(asyncio.CancelledError):await self.events
 async def acknowledge(self):
  await asyncio.sleep(.01)
  request=next(x['payload']['requestId'] for x in self.port.sent if x['topic']=='audio/start')
  self.push('protocol/ack',{'ok':True,'requestId':request,'captureEpoch':9});await asyncio.sleep(.02)
 async def test_default_and_old_firmware_button_both_use_system_dictation(self):
  with patch('voice_bridge.SystemDictation',Sink),patch('voice_bridge.DoubaoDuplex',side_effect=AssertionError('cloud must not open')):
   self.assertEqual(self.bridge.voice_mode,'system_dictation')
   self.push('input/action',{'action':'realtime_chat'});await self.acknowledge()
   sink=self.bridge.dictation;self.assertTrue(sink.started)
   pcm=base64.b64encode(bytes(640)).decode()
   self.push('audio/chunk',{'captureEpoch':8,'data':pcm});self.push('audio/chunk',{'captureEpoch':9,'data':pcm});await asyncio.sleep(.03)
   self.assertEqual(len(sink.frames),1)
   self.push('input/action',{'action':'system_dictation'});await asyncio.sleep(.03)
   self.assertTrue(sink.closed);self.assertFalse(self.bridge.running)
   self.assertTrue(any(x['topic']=='audio/stop' for x in self.port.sent))
   self.assertFalse(any(x['topic'].startswith('audio/play') for x in self.port.sent))
 async def test_missing_driver_never_opens_microphone(self):
  with patch('voice_bridge.SystemDictation',BadSink):
   await self.bridge.toggle();await self.bridge.voice_task
   self.assertEqual(self.bridge.last_voice_error,'install_blackhole_2ch')
   self.assertFalse(any(x['topic']=='audio/start' for x in self.port.sent))
   self.assertTrue(any(x['topic']=='dashboard/update' for x in self.port.sent))
 async def test_start_ack_timeout_cleans_up_loopback(self):
  with patch('voice_bridge.SystemDictation',Sink):
   await self.bridge.toggle();await asyncio.sleep(.02);sink=self.bridge.dictation
   await self.bridge.toggle();self.assertTrue(sink.closed);self.assertFalse(self.bridge.running)
 async def test_audio_error_stops_system_dictation_without_dropping_usb(self):
  with patch('voice_bridge.SystemDictation',Sink):
   await self.bridge.toggle();await self.acknowledge();sink=self.bridge.dictation
   self.push('audio/error',{'reason':'host_timeout'});await asyncio.sleep(.03)
   self.assertTrue(sink.closed);self.assertFalse(self.bridge.running);self.assertTrue(self.bridge.device_ready)
 async def test_agent_status_keeps_updating_while_dictating(self):
  with patch('voice_bridge.SystemDictation',Sink):
   await self.bridge.toggle();await self.acknowledge()
   msg={'topic':'dashboard/update','payload':{'epoch':42,'providers':[]}}
   self.push('bridge/codex',msg);await asyncio.sleep(.02)
   self.assertIn(msg,self.port.sent)
 async def test_full_catalog_status_stays_on_host_while_dictating(self):
  with patch('voice_bridge.SystemDictation',Sink):
   await self.bridge.toggle();await self.acknowledge()
   payload={'known':True,'agents':[{'id':'copilot','appRunning':None}]}
   msg={'topic':'agents/status','payload':payload}
   self.push('bridge/codex',msg);await asyncio.sleep(.02)
   self.assertEqual(self.bridge.agent_catalog_status,payload)
   self.assertNotIn(msg,self.port.sent)
 async def test_slow_system_menu_does_not_overflow_microphone_queue(self):
  with patch('voice_bridge.SystemDictation',SlowStartSink):
   await self.bridge.toggle();await self.acknowledge()
   pcm=base64.b64encode(bytes(640)).decode()
   for _ in range(25):
    self.push('audio/chunk',{'captureEpoch':9,'data':pcm});await asyncio.sleep(.02)
   self.assertEqual(self.bridge.metrics['mic_frames'],25)
   self.assertEqual(self.bridge.metrics['mic_overruns'],0)
   self.assertFalse(self.events.done())

class RestoreTests(unittest.IsolatedAsyncioTestCase):
 async def test_actual_native_input_is_used_instead_of_menu_label(self):
  async def fake(*args,**kwargs):return json.dumps([{'bundle':'com.apple.inputmethod.ironwood','inputUIDs':['loop']}])
  s=SystemDictation();s.target='loop'
  with patch('system_dictation.command',fake):self.assertTrue(await s.active())
 async def test_other_apps_using_microphones_are_not_dictation(self):
  async def fake(*args,**kwargs):return json.dumps([{'bundle':'other.app','inputUIDs':['loop']}])
  s=SystemDictation();s.target='loop'
  with patch('system_dictation.command',fake):self.assertFalse(await s.active())
 async def test_wrong_dictation_microphone_fails_closed(self):
  async def fake(*args,**kwargs):return json.dumps([{'bundle':'com.apple.inputmethod.ironwood','inputUIDs':['wrong']}])
  s=SystemDictation();s.target='loop'
  with patch('system_dictation.command',fake):
   with self.assertRaises(DictationError):await s.active()
 async def test_restore_input_and_dictation_preference(self):
  calls=[]
  async def fake(*args,**kwargs):
   calls.append(tuple(map(str,args)))
   if str(args[0]).endswith('agent-audio-pipe') and args[1]=='devices':return json.dumps([{'uid':'loop','defaultInput':True},{'uid':'original','defaultInput':False}])
   if args[1]=='read':return 'loop'
   return ''
  s=SystemDictation();s.input_changed=s.pref_changed=True;s.target='loop';s.previous_input='original';s.previous_mic=None
  with patch('system_dictation.command',fake):await s.close()
  self.assertTrue(any(x[1:]==('select-input','original') for x in calls))
  self.assertTrue(any(x[1]=='delete' for x in calls))
 async def test_preserve_microphone_selection_changed_by_user(self):
  calls=[]
  async def fake(*args,**kwargs):
   calls.append(tuple(map(str,args)))
   if args[1]=='devices':return json.dumps([{'uid':'user-mic','defaultInput':True},{'uid':'original','defaultInput':False}])
   return 'user-mic'
  s=SystemDictation();s.input_changed=s.pref_changed=True;s.target='loop';s.previous_input='original';s.previous_mic='old'
  with patch('system_dictation.command',fake):await s.close()
  self.assertFalse(any(x[1] in ('select-input','write','delete') for x in calls))
if __name__=='__main__':unittest.main()
