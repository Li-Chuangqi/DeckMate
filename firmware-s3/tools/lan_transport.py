"""Authenticated, ordered AES-GCM transport for the S3's paired local network.
The object implements the read/write/close subset used by the USB bridge.
Pairing data is obtained via USB and never included in firmware packages.
"""
import hashlib
import hmac
import os
import socket
import struct
import threading
from cryptography.hazmat.primitives.ciphers.aead import AESGCM

MAGIC=b'HS3LAN1'
MAX_RECORD=32768
def proof(key,label,context):return hmac.new(key,label+context,hashlib.sha256).digest()
def nonce(direction,sequence):return struct.pack('>IQ',direction,sequence)

class LanPort:
    def __init__(self,address,key,port=21345):
        if len(key)!=32:raise ValueError('Invalid pair key')
        self.socket=socket.create_connection((address,port),timeout=3)
        self.socket.setsockopt(socket.IPPROTO_TCP,socket.TCP_NODELAY,1)
        client=os.urandom(16)
        try:
            self.socket.sendall(MAGIC+client)
            response=self._exact(56)
            context=client+response[:16]+response[16:24]
            if not hmac.compare_digest(response[24:],proof(key,b'server',context)):
                raise ValueError('LAN server identity mismatch')
            self.socket.sendall(proof(key,b'client',context))
            session=proof(key,b'session',context)
            self.cipher=AESGCM(session)
            self.tx_sequence=0;self.rx_sequence=0
            self.wire=bytearray();self.plain=bytearray()
            self.write_lock=threading.Lock();self.closed=False
            self.socket.settimeout(.05)
        except BaseException:
            self.socket.close();raise
    def _exact(self,count):
        result=bytearray()
        while len(result)<count:
            data=self.socket.recv(count-len(result))
            if not data:raise ConnectionError('LAN handshake closed')
            result.extend(data)
        return bytes(result)
    def write(self,data):
        if not 0<len(data)<=MAX_RECORD:raise ValueError('Invalid LAN record size')
        with self.write_lock:
            if self.closed or self.tx_sequence>=0xffffffff:raise ConnectionError('LAN session closed')
            sequence=self.tx_sequence;self.tx_sequence+=1
            header=struct.pack('>II',sequence,len(data))
            encrypted=self.cipher.encrypt(nonce(1,sequence),data,header)
            self.socket.sendall(header+encrypted)
        return len(data)
    def read(self,count=4096):
        if self.closed:return b''
        if not self.plain:
            try:chunk=self.socket.recv(8192)
            except socket.timeout:return b''
            if not chunk:raise ConnectionError('LAN connection closed')
            self.wire.extend(chunk)
            while len(self.wire)>=8:
                header=bytes(self.wire[:8]);sequence,length=struct.unpack('>II',header)
                if sequence!=self.rx_sequence or not 0<length<=MAX_RECORD:
                    raise ValueError('Out-of-order or invalid LAN record')
                if len(self.wire)<8+length+16:break
                encrypted=bytes(self.wire[8:8+length+16]);del self.wire[:8+length+16]
                self.plain.extend(self.cipher.decrypt(nonce(2,sequence),encrypted,header))
                self.rx_sequence+=1
        result=bytes(self.plain[:count]);del self.plain[:count]
        return result
    def close(self):
        if not self.closed:
            self.closed=True
            try:self.socket.shutdown(socket.SHUT_RDWR)
            except OSError:pass
            self.socket.close()
