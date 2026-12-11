import audioop,base64,json,queue,struct,sys,threading,unittest
from pathlib import Path
from unittest.mock import patch
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from audio_wire import decode_audio
from ble_transport import BlePort
from transport_priority import probe_usb
class CodecTests(unittest.TestCase):
 def test_pcm_unchanged(self):
  pcm=bytes(640);self.assertEqual(decode_audio({'data':base64.b64encode(pcm).decode()}),pcm)
 def test_adpcm_frame_after_packet_loss_is_independent(self):
  pcm=struct.pack('<320h',*[(i%100)*200-10000 for i in range(320)])
  _,previous=audioop.lin2adpcm(pcm,2,(0,0))
  raw,_=audioop.lin2adpcm(pcm,2,previous)
  payload={'codec':'ima-adpcm','predictor':previous[0],'stepIndex':previous[1],'data':base64.b64encode(raw).decode()}
  expected,_=audioop.adpcm2lin(raw,2,previous)
  self.assertEqual(decode_audio(payload),expected);self.assertEqual(decode_audio(payload),expected)
 def test_invalid_codec_state_is_rejected(self):
  base={'codec':'ima-adpcm','predictor':0,'stepIndex':0,'data':base64.b64encode(bytes(160)).decode()}
  for change in [{'predictor':True},{'predictor':32768},{'stepIndex':89},{'stepIndex':-1},{'data':'bad!'},{'data':base64.b64encode(bytes(159)).decode()},{'codec':'unknown'}]:
   with self.subTest(change=change),self.assertRaises((ValueError,TypeError)):decode_audio({**base,**change})
 def test_40ms_packet_preserves_both_frames(self):
  pcm=struct.pack('<640h',*[(i%80)*240-9000 for i in range(640)])
  raw,_=audioop.lin2adpcm(pcm,2,(0,0));expected,_=audioop.adpcm2lin(raw,2,(0,0))
  decoded=decode_audio({'codec':'ima-adpcm','predictor':0,'stepIndex':0,'data':base64.b64encode(raw).decode()})
  self.assertEqual(decoded,expected);self.assertEqual(len(decoded),1280)
class FakeUSB:
 def __init__(self,rows):self.rows=list(rows);self.sent=[];self.closed=False
 def open(self):pass
 def close(self):self.closed=True
 def readline(self):return (json.dumps(self.rows.pop(0) if self.rows else {})+'\n').encode()
 def write(self,data):self.sent.append(json.loads(data));return len(data)
class PriorityTests(unittest.TestCase):
 def probe(self,rows):
  p=FakeUSB(rows);counter=[0]
  def clock():counter[0]+=.1;return counter[0]
  with patch('transport_priority.time.monotonic',clock):result=probe_usb('/dev/test','s3-test',lambda **kw:p,timeout=1)
  self.assertTrue(p.closed);self.assertFalse(p.dtr);self.assertFalse(p.rts)
  return result,p
 def test_usb_takes_over_only_after_identity_and_ack(self):
  good,p=self.probe([{'topic':'hello','payload':{'boardDeviceId':'s3-test','runtime':'esp-s3'}},{'topic':'protocol/ack','payload':{'requestId':'usb-priority-probe','ok':True}}])
  self.assertTrue(good);self.assertEqual(p.sent[0]['payload']['transport'],'USB')
 def test_other_board_cannot_interrupt_bluetooth(self):
  good,p=self.probe([{'topic':'hello','payload':{'boardDeviceId':'different','runtime':'esp-s3'}}]);self.assertFalse(good);self.assertEqual(p.sent,[])
 def test_unresponsive_or_rejected_usb_cannot_take_over(self):
  good,p=self.probe([{'topic':'hello','payload':{'boardDeviceId':'s3-test','runtime':'esp-s3'}},{'topic':'protocol/ack','payload':{'requestId':'usb-priority-probe','ok':False}}]);self.assertFalse(good)
class StreamTests(unittest.TestCase):
 def port(self):
  p=BlePort.__new__(BlePort);p.pending=bytearray();p.chunks=queue.Queue();p.failed=None;p.closed=False;return p
 def test_chunk_boundaries_do_not_change_stream(self):
  p=self.port();p.chunks.put(b'one\ntwo\n');self.assertEqual(p.read(3),b'one');self.assertEqual(p.read(5),b'\ntwo\n')
 def test_connection_failure_is_not_silent_eof(self):
  p=self.port();p.failed='disconnected'
  with self.assertRaises(ConnectionError):p.read()
if __name__=='__main__':unittest.main()
