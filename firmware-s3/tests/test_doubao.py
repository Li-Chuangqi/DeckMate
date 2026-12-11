import base64
import sys
import unittest
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from doubao_duplex import session_request,audio_delta

class Protocol(unittest.TestCase):
    def test_required_audio_formats_and_no_credentials_in_session(self):
        request=session_request({'api_key':'private-test-fixture'})
        self.assertEqual(request['session']['audio']['input']['format'],{'type':'pcm','rate':16000})
        self.assertEqual(request['session']['audio']['output']['format'],{'type':'pcm_s16le','rate':24000})
        self.assertNotIn('private-test-fixture',str(request))
    def test_audio_delta_is_aligned_and_validated(self):
        self.assertEqual(audio_delta({'type':'response.output_audio.delta','delta':base64.b64encode(b'\x01\x00').decode()}),b'\x01\x00')
        with self.assertRaises(ValueError):audio_delta({'type':'response.output_audio.delta','delta':base64.b64encode(b'x').decode()})
        self.assertIsNone(audio_delta({'type':'response.done'}))

if __name__=='__main__':unittest.main()
