import sys,unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from voice_bridge import resolve_serial_port
class SerialSelection(unittest.TestCase):
 def port(self,name,vid=0x303A,pid=0x1001):return SimpleNamespace(device=name,vid=vid,pid=pid)
 def test_disappeared_port_follows_one_native_s3(self):
  with patch('voice_bridge.Path.exists',return_value=False):self.assertEqual(resolve_serial_port('/dev/cu.usbmodem1101',[self.port('/dev/cu.usbmodem3101')]),'/dev/cu.usbmodem3101')
 def test_existing_port_is_kept_and_multiple_boards_are_not_guessed(self):
  with patch('voice_bridge.Path.exists',return_value=True):self.assertEqual(resolve_serial_port('/dev/old',[self.port('/dev/other')]),'/dev/old')
  with patch('voice_bridge.Path.exists',return_value=False):
   self.assertEqual(resolve_serial_port('/dev/old',[self.port('/dev/one'),self.port('/dev/two')]),'/dev/old')
   self.assertEqual(resolve_serial_port('/dev/old',[self.port('/dev/not-s3',vid=1)]),'/dev/old')
