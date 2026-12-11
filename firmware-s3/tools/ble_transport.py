"""A bounded read/write/close stream backed by macOS CoreBluetooth.

GATT requires bonded MITM-protected encryption; first pairing is confirmed by
macOS using the code shown on the physical ESP32. Device identity is pinned
from USB before Bluetooth is attempted.
"""
import json,os,queue,subprocess,threading,time
from pathlib import Path
HELPER=Path(__file__).resolve().parents[1]/'build/host-tools/agent-ble-transport'
STATE=Path.home()/'.config/hachimodock-s3/bluetooth.json'

def load_pair():
    try:
        row=json.loads(STATE.read_text())
        if not isinstance(row.get('boardDeviceId'),str) or not row['boardDeviceId'].startswith('s3-'):return None
        return row
    except (OSError,ValueError):return None

def pin_usb_identity(identity):
    from doubao_input import private_json
    previous=load_pair() or {}
    if previous.get('boardDeviceId') not in (None,identity):raise ValueError('Unexpected USB board')
    private_json(STATE,{**previous,'boardDeviceId':identity})

class BlePort:
    def __init__(self,pair,timeout=92,cancel=None):
        if not HELPER.is_file():raise ConnectionError('ble_helper_missing')
        args=[str(HELPER),'--board',pair['boardDeviceId']]
        if pair.get('peripheral'):args+=['--peripheral',pair['peripheral']]
        self.child=subprocess.Popen(args,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE,bufsize=0)
        self.chunks=queue.Queue(maxsize=128);self.pending=bytearray();self.closed=False
        self.ready=threading.Event();self.failed=None;self.write_lock=threading.Lock();self.pair=pair
        threading.Thread(target=self._data,daemon=True).start();threading.Thread(target=self._events,daemon=True).start()
        until=time.monotonic()+timeout
        while not self.ready.wait(.1):
            if (cancel and cancel.is_set()) or time.monotonic()>=until:
                self.close();raise ConnectionError('ble_connect_cancelled' if cancel and cancel.is_set() else 'ble_connect_timeout')
        if self.failed:
            self.close();raise ConnectionError(self.failed)
    def _data(self):
        try:
            while not self.closed:
                data=os.read(self.child.stdout.fileno(),4096)
                if not data:break
                try:self.chunks.put_nowait(data)
                except queue.Full:self.failed='ble_read_backpressure';break
        except (OSError,ValueError):pass
        if not self.closed:
            self.failed=self.failed or 'ble_disconnected';self.ready.set()
    def _events(self):
        try:
            for line in self.child.stderr:
                try:row=json.loads(line)
                except (ValueError,UnicodeError):continue
                event=row.get('event')
                if event=='ready':
                    if row.get('boardDeviceId')!=self.pair['boardDeviceId']:
                        self.failed='unexpected_ble_board';self.ready.set();return
                    from doubao_input import private_json
                    self.pair={**self.pair,'peripheral':row['peripheral']}
                    private_json(STATE,self.pair);self.ready.set()
                elif event in ('scanning','connecting','authenticating','pairing_required','bluetooth_permission_required'):
                    print('Bluetooth:',event,flush=True)
                elif event in ('connection_timeout','bluetooth_off','bluetooth_unsupported','connect_failed','disconnected','service_missing','characteristics_failed','characteristics_missing','unexpected_board','authentication_failed','read_failed','notification_failed','mtu_too_small','write_backpressure','write_failed'):
                    self.failed='ble_'+event
                    print('Bluetooth:',event,flush=True)
                    self.ready.set()
        except (OSError,ValueError):pass
    def read(self,count=4096):
        if not self.pending:
            if self.failed or self.closed:raise ConnectionError(self.failed or 'ble_closed')
            try:self.pending.extend(self.chunks.get(timeout=.05))
            except queue.Empty:return b''
        data=bytes(self.pending[:count]);del self.pending[:count];return data
    def write(self,data):
        if not 0<len(data)<=32768:raise ValueError('invalid_ble_record')
        with self.write_lock:
            if self.closed or self.failed:raise ConnectionError('ble_closed')
            sent=0
            while sent<len(data):
                count=self.child.stdin.write(data[sent:])
                if not count:raise ConnectionError('ble_write_closed')
                sent+=count
        return sent
    def close(self):
        with self.write_lock:
            if self.closed:return
            self.closed=True
            try:self.child.stdin.close()
            except (OSError,ValueError):pass
        try:self.child.wait(timeout=2)
        except subprocess.TimeoutExpired:self.child.terminate();self.child.wait(timeout=3)
