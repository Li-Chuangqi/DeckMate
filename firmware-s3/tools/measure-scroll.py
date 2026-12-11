#!/usr/bin/env python3
"""Measure actual completed display DMA frames during bounded device scrolling."""
import argparse,json,math,time,urllib.parse,urllib.request
from pathlib import Path

def request(topic,payload=None):
    config=json.loads((Path.home()/'.config/hachimodock-s3/controller.json').read_text())
    token=urllib.parse.urlparse(config['url']).fragment
    body={'topic':topic,'payload':payload or {}}
    return api('/api/command',body,token)

def api(endpoint,body=None,token=None):
    if token is None:
        config=json.loads((Path.home()/'.config/hachimodock-s3/controller.json').read_text())
        token=urllib.parse.urlparse(config['url']).fragment
    req=urllib.request.Request('http://127.0.0.1:21347'+endpoint,data=json.dumps(body or {}).encode(),
        headers={'Content-Type':'application/json','X-Hachi-Token':token})
    with urllib.request.urlopen(req,timeout=12) as response:return json.load(response)

def summarize(raw):
    frames=raw['frames'];target=math.ceil(frames*.95);count=0;p95=None
    for index,n in enumerate(raw['frameTimeBins4ms']):
        count+=n
        if frames and count>=target:p95=(index+1)*4 if index<63 else '>252';break
    return {'fps':round(frames*1e6/raw['elapsedUs'],2) if raw['elapsedUs'] else 0,
        'completedFrames':frames,'measuredSeconds':round(raw['elapsedUs']/1e6,3),
        'meanFrameMs':round(raw['totalFrameUs']/frames/1000,2) if frames else None,
        'p95FrameMsUpperBound':p95,'maxFrameMs':round(raw['maxFrameUs']/1000,2),
        'flushesPerFrame':round(raw['flushes']/frames,2) if frames else None,
        'displayErrors':raw['errors'],'bufferLines':raw['bufferLines'],'refreshMs':raw['refreshMs'],
        'internalFree':raw['internalFree'],'internalMinimum':raw['internalMin'],'largestDmaBlock':raw['largestDmaBlock']}

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--duration',type=int,default=12000)
    parser.add_argument('--runs',type=int,default=2)
    parser.add_argument('--pages',type=int,nargs='+',default=[4,5])
    parser.add_argument('--output',type=Path,required=True);args=parser.parse_args()
    if not 3000<=args.duration<=30000 or not 1<=args.runs<=5 or any(p not in (4,5,6) for p in args.pages):parser.error('out of bounds')
    status=api('/api/status')
    if not status['connected'] or status.get('voice') or status.get('dictationState')=='preparing_input':raise SystemExit('device disconnected or voice busy')
    original=request('input/status')['page'];results=[]
    try:
        for page in args.pages:
            for run in range(args.runs):
                before=api('/api/status');baseline_touch=request('input/status')
                if before.get('voice'):raise RuntimeError('voice started; stop benchmark')
                ack=request('display/benchmark',{'durationMs':args.duration,'page':page})
                if not ack.get('ok'):raise RuntimeError('benchmark rejected')
                end=time.monotonic()+args.duration/1000+10;seen=False
                while time.monotonic()<end:
                    time.sleep(.5);raw=request('display/status')
                    seen=seen or raw['benchmarkActive']
                    if seen and not raw['benchmarkActive']:break
                else:raise RuntimeError('benchmark timeout')
                after=api('/api/status');touch=request('input/status')
                row={'page':page,'run':run+1,'firmware':raw['fw'],**summarize(raw),
                    'transport':after['transport'],'usbMicrophone':after['usbMicrophone'],
                    'micOverrunsDelta':after['metrics']['mic_overruns']-before['metrics']['mic_overruns'],
                    'physicalTouchesDuringRun':touch['downs']-baseline_touch['downs'],'raw':raw}
                results.append(row);print(json.dumps({k:v for k,v in row.items() if k!='raw'},ensure_ascii=False),flush=True)
                if not row['completedFrames'] or row['displayErrors'] or row['micOverrunsDelta']:raise RuntimeError('display/audio verification failed')
    finally:
        request('s3/page',{'page':original})
        args.output.parent.mkdir(parents=True,exist_ok=True)
        args.output.write_text(json.dumps({'method':'hardware-completed DMA frames; native triangle scroll 180 px/s; 1s warmup; live content and microphone remain enabled','results':results},ensure_ascii=False,indent=2)+'\n');args.output.chmod(0o600)

if __name__=='__main__':main()
