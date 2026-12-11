import hashlib,hmac,struct,sys,unittest
from pathlib import Path
from unittest.mock import patch
from cryptography.exceptions import InvalidTag
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
from lan_transport import LanPort,proof,nonce

KEY=bytes(range(32))
class Peer:
    def __init__(self,bad_proof=False):self.pending=bytearray();self.phase=0;self.bad_proof=bad_proof;self.received=[];self.closed=False
    def setsockopt(self,*_):pass
    def settimeout(self,*_):pass
    def close(self):self.closed=True
    def shutdown(self,*_):pass
    def recv(self,count):
        if not self.pending:
            import socket
            raise socket.timeout()
        count=min(count,7);result=bytes(self.pending[:count]);del self.pending[:count];return result
    def sendall(self,data):
        if self.phase==0:
            assert data[:7]==b'HS3LAN1'
            self.context=data[7:]+bytes(range(16))+b'boot1234'
            signature=hmac.new(KEY,b'server'+self.context,hashlib.sha256).digest()
            if self.bad_proof:signature=bytes(32)
            self.pending.extend(self.context[16:]+signature)
            self.cipher=AESGCM(proof(KEY,b'session',self.context));self.phase=1
        elif self.phase==1:
            assert hmac.compare_digest(data,proof(KEY,b'client',self.context));self.phase=2
        else:
            header=data[:8];sequence,length=struct.unpack('>II',header)
            plaintext=self.cipher.decrypt(nonce(1,sequence),data[8:],header)
            assert len(plaintext)==length
            self.received.append(plaintext)
    def record(self,data,sequence=0,tamper=False):
        header=struct.pack('>II',sequence,len(data));encrypted=self.cipher.encrypt(nonce(2,sequence),data,header)
        if tamper:encrypted=encrypted[:-1]+bytes([encrypted[-1]^1])
        self.pending.extend(header+encrypted)

class Transport(unittest.TestCase):
    def connect(self,peer):
        with patch('lan_transport.socket.create_connection',return_value=peer):return LanPort('test',KEY)
    def receive(self,port):
        for _ in range(100):
            data=port.read(4096)
            if data:return data
        self.fail('record not delivered')
    def test_fragmented_handshake_and_records(self):
        peer=Peer();port=self.connect(peer)
        port.write(b'{"topic":"bind"}\n');self.assertEqual(peer.received,[b'{"topic":"bind"}\n'])
        peer.record(b'hello\n');self.assertEqual(self.receive(port),b'hello\n')
        peer.record(b'next\n',1);self.assertEqual(self.receive(port),b'next\n');port.close();self.assertTrue(peer.closed)
    def test_wrong_server_proof_is_rejected(self):
        peer=Peer(True)
        with self.assertRaises(ValueError):self.connect(peer)
        self.assertTrue(peer.closed)
    def test_replay_is_rejected(self):
        peer=Peer();port=self.connect(peer);peer.record(b'one');self.receive(port);peer.record(b'replay')
        with self.assertRaises(ValueError):self.receive(port)
    def test_modified_record_is_rejected(self):
        peer=Peer();port=self.connect(peer);peer.record(b'changed',tamper=True)
        with self.assertRaises(InvalidTag):self.receive(port)
if __name__=='__main__':unittest.main()
