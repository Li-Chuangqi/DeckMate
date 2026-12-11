import sys,unittest,runpy
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import AsyncMock
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from local_control import LocalControl
summarize=runpy.run_path(str(Path(__file__).resolve().parents[1]/'tools/measure-scroll.py'))['summarize']

class DisplayControl(unittest.IsolatedAsyncioTestCase):
 def control(self):
  c=LocalControl();c.transport='USB';c.bridge=SimpleNamespace(device_ready=True,running=False,voice_requested=False,request=AsyncMock(return_value={'ok':True}));return c
 async def test_benchmark_is_bounded_usb_only_and_cannot_start_during_voice(self):
  c=self.control();valid={'topic':'display/benchmark','payload':{'page':4,'durationMs':12000}}
  for payload in [{'page':4,'durationMs':True},{'page':4.5,'durationMs':12000},{'page':4,'durationMs':60000},{'page':2,'durationMs':12000}]:
   with self.assertRaises(ValueError):await c.action('/api/command',{**valid,'payload':payload})
  c.transport='Bluetooth LE'
  with self.assertRaisesRegex(ValueError,'usb_diagnostic'):await c.action('/api/command',valid)
  c.transport='USB';c.bridge.running=True
  with self.assertRaisesRegex(ValueError,'voice_busy'):await c.action('/api/command',valid)
  c.bridge.request.assert_not_awaited();c.bridge.running=False
  self.assertTrue((await c.action('/api/command',valid))['ok'])
 def test_frames_are_dma_completions_not_tiles_or_configured_frequency(self):
  raw={'frames':30,'flushes':750,'elapsedUs':12000000,'totalFrameUs':6000000,'maxFrameUs':250000,'frameTimeBins4ms':[0]*49+[29]+[0]*12+[1,0],'errors':0,'bufferLines':12,'refreshMs':20,'internalFree':1,'internalMin':1,'largestDmaBlock':1}
  d=summarize(raw);self.assertEqual(d['fps'],2.5);self.assertEqual(d['flushesPerFrame'],25);self.assertEqual(d['p95FrameMsUpperBound'],200)
