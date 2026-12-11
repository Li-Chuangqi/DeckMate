import asyncio,json,sys,threading,unittest
from pathlib import Path
from unittest.mock import AsyncMock,Mock,patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import client_setup
from voice_bridge import VoiceBridge

class ClientSetup(unittest.IsolatedAsyncioTestCase):
 async def test_permission_and_audio_unknown_never_report_ready(self):
  with patch('client_setup.command',AsyncMock(side_effect=RuntimeError('offline'))):
   result=await client_setup.inspect_setup()
  self.assertIsNone(result['keyboardAccess']);self.assertIsNone(result['audioLoopback'])
 async def test_checks_are_read_only_and_follow_actual_helper_results(self):
  async def read(executable,*args):
   return json.dumps([{'uid':'BlackHole2ch_UID'}] if args==('devices',) else {'eventAccess':False})
  with patch('client_setup.command',read):result=await client_setup.inspect_setup()
  self.assertTrue(result['audioLoopback']);self.assertFalse(result['keyboardAccess'])
 async def test_shutdown_during_collector_restart_cannot_launch_orphan(self):
  bridge=VoiceBridge(Mock(),{})
  waiting=threading.Event();release=threading.Event()
  old=Mock();old.poll.return_value=0
  def wait(timeout=None):waiting.set();release.wait(2)
  old.wait.side_effect=wait;bridge.child=old
  with patch('voice_bridge.subprocess.Popen') as start:
   restart=asyncio.create_task(asyncio.to_thread(bridge.start_codex))
   await asyncio.to_thread(waiting.wait,1);bridge.finished.set()
   stopped=asyncio.create_task(asyncio.to_thread(bridge.stop_collector));release.set()
   await asyncio.gather(restart,stopped)
   start.assert_not_called();self.assertIsNone(bridge.child)

 async def test_presence_failure_remains_unknown_before_device_connection(self):
  with patch('client_setup.command',AsyncMock(side_effect=RuntimeError('unavailable'))):
   self.assertEqual(await client_setup.inspect_agents(),{})
 async def test_application_detection_is_available_without_bridge(self):
  from local_control import LocalControl
  presence={'known':True,'agents':{'codex':True},'installed':{'codex':True}}
  with patch('client_setup.command',AsyncMock(return_value=json.dumps(presence))):
   result=await LocalControl().action('/api/agents',{})
  self.assertTrue(result['presence']['agents']['codex']);self.assertEqual(result['status'],{})
 async def test_task_signal_is_cached_separately_from_application_state(self):
  bridge=VoiceBridge(Mock(),{});bridge.send=Mock()
  tasks=[{'id':'one','agent':'Codex','state':'working','title':'Example'}]
  bridge.apply_agent_update('session/current',{'sessions':tasks})
  self.assertEqual(bridge.sessions,tasks);self.assertEqual(bridge.agent_catalog_status,{})
