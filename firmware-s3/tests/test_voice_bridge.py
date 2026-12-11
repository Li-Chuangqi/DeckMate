import asyncio,base64,contextlib,json,sys,unittest
from pathlib import Path
from unittest.mock import patch,Mock
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from voice_bridge import VoiceBridge

HELLO={'runtime':'esp-s3','deviceModel':'Waveshare ESP32-S3-Touch-AMOLED-2.16','boardDeviceId':'test-s3'}
class Port:
    def __init__(self):self.sent=[]
    def write(self,data):self.sent.append(json.loads(data));return len(data)
class Cloud:
    def __init__(self,_):self.events=asyncio.Queue();self.closed=False;self.sent=[]
    async def connect(self):await self.events.put({'type':'session.created'})
    async def receive(self):return await self.events.get()
    async def send(self,event):self.sent.append(event)
    async def send_audio(self,data):self.sent.append({'audio':data})
    async def cancel(self):self.sent.append({'type':'response.cancel'})
    async def close(self):self.closed=True

class Bridge(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.port=Port();self.bridge=VoiceBridge(self.port,{'voiceMode':'legacy_cloud'})
        self.task=asyncio.create_task(self.bridge.device_events())
        self.push('hello',HELLO);await asyncio.sleep(.02)
    def push(self,topic,payload):self.bridge.incoming.put_nowait({'topic':topic,'payload':payload})
    async def asyncTearDown(self):
        if self.bridge.voice_task and not self.bridge.voice_task.done():await self.bridge.toggle()
        self.bridge.finished.set();self.task.cancel()
        with contextlib.suppress(asyncio.CancelledError):await self.task
    async def test_empty_bind_hello_does_not_invalidate_identity(self):
        self.push('hello',{});await asyncio.sleep(.02)
        self.assertTrue(self.bridge.device_ready);self.assertFalse(self.task.done())
    async def test_agent_updates_continue_during_voice(self):
        self.bridge.voice_task=asyncio.create_task(asyncio.sleep(10))
        message={'topic':'session/current','payload':{'sessions':[{'id':'active','title':'任务','state':'working'}]}}
        self.push('bridge/codex',message);await asyncio.sleep(.02)
        self.assertIn(message,self.port.sent)
    async def test_latest_dashboard_cannot_be_lost_in_full_microphone_queue(self):
        self.task.cancel()
        with contextlib.suppress(asyncio.CancelledError):await self.task
        for _ in range(128):self.push('unhandled',{})
        for remaining in (42,39,37):
            self.bridge.accept_agent_update({'topic':'dashboard/update','payload':{'providers':[{'name':'Grok','windows':[{'remaining':remaining}]}]}})
        self.assertEqual(self.bridge.incoming.qsize(),128)
        self.task=asyncio.create_task(self.bridge.device_events());await asyncio.sleep(.02)
        values=[p['payload'] for p in self.port.sent if p['topic']=='dashboard/update']
        self.assertEqual(len(values),1);self.assertEqual(values[0]['providers'][0]['windows'][0]['remaining'],37)
        self.assertEqual(self.bridge.dashboard,values[0]);self.assertTrue(self.bridge.device_ready)
    async def test_monitor_watchdog_recovers_only_collector_without_usb_reset(self):
        self.bridge.child=Mock();self.bridge.child.poll.return_value=None;self.bridge.last_agent_dashboard=100
        self.assertFalse(self.bridge.monitor_needs_restart(119));self.assertTrue(self.bridge.monitor_needs_restart(121))
        self.bridge.child.poll.return_value=1;self.assertTrue(self.bridge.monitor_needs_restart(101))
        with patch.object(self.bridge,'start_codex') as restart:
            task=asyncio.create_task(self.bridge.monitor_loop());await asyncio.sleep(1.05);task.cancel()
            with contextlib.suppress(asyncio.CancelledError):await task
            restart.assert_called_once()
        self.assertTrue(self.bridge.device_ready);self.assertEqual(self.bridge.metrics['monitor_restarts'],1)
    async def test_request_correlation(self):
        task=asyncio.create_task(self.bridge.request('components/status'));await asyncio.sleep(.01)
        request=self.port.sent[-1]['payload']['requestId']
        self.push('components/status',{'ok':True,'requestId':request})
        self.assertTrue((await task)['ok'])
    async def test_explicit_start_ack_capture_epoch_and_close(self):
        with patch('voice_bridge.DoubaoDuplex',Cloud):
            await self.bridge.toggle();await asyncio.sleep(.02)
            self.assertFalse(self.bridge.running)
            request=next(row['payload']['requestId'] for row in self.port.sent if row['topic']=='audio/start')
            self.push('protocol/ack',{'ok':True,'requestId':request,'captureEpoch':7});await asyncio.sleep(.02)
            self.assertTrue(self.bridge.running);cloud=self.bridge.voice
            pcm=base64.b64encode(bytes(640)).decode()
            self.push('audio/chunk',{'captureEpoch':6,'data':pcm});await asyncio.sleep(.02)
            self.assertEqual(self.bridge.metrics['mic_frames'],0)
            self.push('audio/chunk',{'captureEpoch':7,'data':pcm});await asyncio.sleep(.03)
            self.assertEqual(self.bridge.metrics['mic_frames'],1)
            await cloud.events.put({'type':'response.output_audio.started'});await asyncio.sleep(.01)
            await cloud.events.put({'type':'conversation.item.input_audio_transcription.started'});await asyncio.sleep(.01)
            self.assertIn({'type':'response.cancel'},cloud.sent)
            self.assertEqual(len(self.bridge.playback),0)
            await self.bridge.toggle();self.assertTrue(cloud.closed);self.assertFalse(self.bridge.running)
            self.assertTrue(any(row['topic']=='audio/stop' for row in self.port.sent))
    async def test_different_board_is_rejected(self):
        self.bridge.expected_id='paired-board'
        self.push('hello',HELLO);await asyncio.sleep(.02)
        self.assertTrue(self.task.done())
        with self.assertRaises(RuntimeError):await self.task
        self.task=asyncio.create_task(asyncio.sleep(10))
    async def test_device_audio_error_preserves_connection_and_reason(self):
        with patch('voice_bridge.DoubaoDuplex',Cloud):
            await self.bridge.toggle();await asyncio.sleep(.02)
            request=next(row['payload']['requestId'] for row in self.port.sent if row['topic']=='audio/start')
            self.push('protocol/ack',{'ok':True,'requestId':request,'captureEpoch':7});await asyncio.sleep(.02)
            cloud=self.bridge.voice
            self.push('audio/error',{'reason':'host_timeout'});await asyncio.sleep(.03)
            self.assertTrue(self.bridge.device_ready);self.assertFalse(self.task.done())
            self.assertFalse(self.bridge.running);self.assertTrue(cloud.closed)
            self.assertEqual(self.bridge.last_voice_error,'device_host_timeout')
            self.assertEqual(self.bridge.metrics['sessions'],1)
if __name__=='__main__':unittest.main()
