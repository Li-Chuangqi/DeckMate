"""Probe a free USB stream before taking over an existing BLE connection."""
import json,time

def probe_usb(port_name,expected_id,serial_factory=None,timeout=2.3):
    if serial_factory is None:
        from usb_transport import USBSerial
        serial_factory=USBSerial
    port=None
    try:
        port=serial_factory(port=None,baudrate=115200,timeout=.08,write_timeout=.5,exclusive=True)
        port.dtr=False;port.rts=False;port.port=port_name;port.open()
        until=time.monotonic()+timeout
        while time.monotonic()<until:
            try:row=json.loads(port.readline())
            except (ValueError,UnicodeError):continue
            p=row.get('payload',{})
            if row.get('topic')!='hello' or p.get('boardDeviceId')!=expected_id or p.get('runtime')!='esp-s3':continue
            request='usb-priority-probe'
            port.write((json.dumps({'topic':'bind','payload':{'desktopDeviceId':'hachimodock-s3-local-bridge','transport':'USB','requestId':request}})+'\n').encode())
            until=time.monotonic()+.7
            while time.monotonic()<until:
                try:reply=json.loads(port.readline())
                except (ValueError,UnicodeError):continue
                data=reply.get('payload',{})
                if reply.get('topic')=='protocol/ack' and data.get('requestId')==request and data.get('ok') is True:return True
            return False
        return False
    except (OSError,ValueError):return False
    finally:
        if port is not None:port.close()
