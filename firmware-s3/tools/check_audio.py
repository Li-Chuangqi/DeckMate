#!/usr/bin/env python3
"""Play a locally synthesized test clip and inspect full-duplex device counters.
Microphone audio is read only to count frames; it is neither saved nor uploaded.
"""
import argparse
import audioop
import base64
import json
import queue
import threading
import time
from pathlib import Path

def main():
    import serial
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port',required=True)
    parser.add_argument('--pcm24k',required=True,type=Path)
    parser.add_argument('--output',required=True,type=Path)
    parser.add_argument('--with-ble',action='store_true')
    args=parser.parse_args()
    port=serial.Serial(port=None,baudrate=115200,timeout=.1,write_timeout=2)
    port.dtr=False;port.rts=False;port.port=args.port;port.open()
    events=queue.Queue();quit_read=threading.Event()
    counters={'mic_frames_received':0,'mic_nonzero_frames':0,'max_clean_peak':0,'device_errors':[]}
    def read():
        while not quit_read.is_set():
            try:raw=port.read_until(b'\n',32769)
            except serial.SerialException:break
            try:row=json.loads(raw)
            except (ValueError,UnicodeError):continue
            if row.get('topic')=='audio/chunk':
                pcm=base64.b64decode(row['payload']['data'])
                counters['mic_frames_received']+=1
                peak=audioop.max(pcm,2)
                if peak:counters['mic_nonzero_frames']+=1
                counters['max_clean_peak']=max(counters['max_clean_peak'],peak)
            else:
                if row.get('topic')=='audio/error':counters['device_errors'].append(row.get('payload',{}).get('reason'))
                events.put(row)
    worker=threading.Thread(target=read,daemon=True);worker.start()
    def send(topic,payload):port.write((json.dumps({'topic':topic,'payload':payload})+'\n').encode())
    def wait(topic,request=None,timeout=10):
        end=time.monotonic()+timeout
        while time.monotonic()<end:
            try:row=events.get(timeout=.2)
            except queue.Empty:continue
            p=row.get('payload',{})
            if row.get('topic')==topic and (request is None or p.get('requestId')==request):return p
        raise RuntimeError('Timed out: '+topic)
    def command(topic,payload,name):
        send(topic,{**payload,'requestId':name})
        result=wait('protocol/ack',name)
        if result.get('ok') is not True:raise RuntimeError('Device rejected '+topic+': '+str(result.get('code')))
    report={};restore_bluetooth=False
    try:
        hello=wait('hello');assert hello['runtime']=='esp-s3'
        report['firmware']=hello['fw']
        send('audio/status',{})
        initial=wait('audio/status');report['initial']=initial
        deadline=time.monotonic()+15
        while not initial.get('ready') and time.monotonic()<deadline:
            time.sleep(.3);send('audio/status',{});initial=wait('audio/status');report['initial']=initial
        if not initial.get('ready'):raise RuntimeError('Audio did not initialize')
        if args.with_ble:
            send('bluetooth/status',{});before=wait('bluetooth/status')
            restore_bluetooth=not before.get('enabled',False)
            send('bluetooth/config',{'enabled':True});report['bluetooth']=wait('bluetooth/status')
            if not report['bluetooth'].get('ok'):raise RuntimeError('Bluetooth did not initialize')
            time.sleep(.5)
        command('audio/start',{},'start-test')
        command('audio/play_begin',{'epoch':1},'begin-test')
        pcm,_=audioop.ratecv(args.pcm24k.read_bytes(),2,1,24000,16000,None)
        deadline=time.monotonic();keepalive=0;sent=0
        for offset in range(0,len(pcm),640):
            delay=deadline-time.monotonic()
            if delay>0:time.sleep(delay)
            if time.monotonic()>=keepalive:
                send('audio/keepalive',{});keepalive=time.monotonic()+.5
            block=pcm[offset:offset+640].ljust(640,b'\0')
            send('audio/play_chunk',{'epoch':1,'data':base64.b64encode(block).decode()})
            sent+=1;deadline+=.02
        send('audio/play_end',{'epoch':1});time.sleep(.5)
        send('audio/status',{});report['final']=wait('audio/status')
        report.update(counters);report['frames_sent']=sent
        report['played_frames_delta']=report['final']['playedFrames']-initial['playedFrames']
        report['audible_speaker_quality']='pending human confirmation'
        report['result']='passed' if (counters['mic_frames_received']>20 and counters['mic_nonzero_frames']>20 and not counters['device_errors'] and report['played_frames_delta']==sent and report['final']['codecErrors']==initial['codecErrors']) else 'failed'
    except Exception as error:
        report['result']='failed';report['exception_type']=type(error).__name__;report['error']=str(error)
    finally:
        try:
            send('audio/stop',{})
            if restore_bluetooth:send('bluetooth/config',{'enabled':False})
        finally:
            quit_read.set();worker.join(timeout=1);port.close()
        args.output.write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(report))
    raise SystemExit(0 if report['result']=='passed' else 1)

if __name__=='__main__':main()
